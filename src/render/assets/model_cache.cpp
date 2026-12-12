// SPDX-License-Identifier: GPL-3.0-or-later
// render/assets/model_cache.cpp - see model_cache.h
#include "render/assets/model_cache.h"

#include "core/log.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "render/backend/vk/vk_device.h"
#include "render/gpu.h"

#include <algorithm>
#include <cstddef>

namespace reborn {

ModelCache::~ModelCache() {
    for (auto& entry : mModels) {
        GpuModel* m = entry.second.get();
        if (!m) continue;
        if (gpu::ActiveApi() == gpu::Api::Vulkan) {   // milestone S.3b: vbo / ibo name the device's buffers
            vk::GetDevice().DeleteBuffer(m->vbo);
            vk::GetDevice().DeleteBuffer(m->ibo);
            continue;
        }
        glDeleteBuffers(1, &m->vbo);
        glDeleteBuffers(1, &m->ibo);
        glDeleteVertexArrays(1, &m->vao);
    }
}

const GpuModel* ModelCache::Get(const std::string& path) {
    const std::string key = Vfs::Normalize(path);
    auto it = mModels.find(key);
    if (it == mModels.end()) it = mModels.emplace(key, Load(key)).first;
    return it->second.get();
}

std::unique_ptr<GpuModel> ModelCache::Load(const std::string& vfsPath) {
    std::vector<uint8_t> bytes;
    MmoModel mmo;
    std::string error;
    if (!GetVfs().Read(vfsPath, bytes) || !mmo.Parse(bytes.data(), bytes.size(), &error)) {
        LogWarn("model not loaded: %s %s", vfsPath.c_str(), error.c_str());
        return nullptr;
    }

    auto model = std::make_unique<GpuModel>();
    std::copy(mmo.boundsMin, mmo.boundsMin + 3, model->boundsMin);
    std::copy(mmo.boundsMax, mmo.boundsMax + 3, model->boundsMax);

    // A building's "inside" can reach far past its own walls: the 2x4 fronts, the 2x2 shops and restaurants carry a
    // copy of the back room 5 - 10 m beyond their back wall, which Reborn would draw on the street in front of them
    // (the original never shows it; the partner has its own interior). Faces outside the floor plate ("ground",
    // which also covers the front steps) are dropped from "inside".
    float plateMin[2] = {0, 0}, plateMax[2] = {0, 0};
    bool hasPlate = false;
    for (const MmoLayer& layer : mmo.layers) {
        if (layer.name != "ground" || layer.vertices.empty()) continue;
        hasPlate = true;
        plateMin[0] = plateMax[0] = layer.vertices.front().pos[0];
        plateMin[1] = plateMax[1] = layer.vertices.front().pos[2];
        for (const MmoVertex& v : layer.vertices) {
            plateMin[0] = std::min(plateMin[0], v.pos[0]);
            plateMax[0] = std::max(plateMax[0], v.pos[0]);
            plateMin[1] = std::min(plateMin[1], v.pos[2]);
            plateMax[1] = std::max(plateMax[1], v.pos[2]);
        }
    }
    constexpr float kPlateMargin = 0.6f;   // signs, door frames and window sills stick out a little
    auto onPlate = [&](const MmoLayer& layer, const MmoFace& f) {
        float x = 0, z = 0;
        for (uint16_t index : f.index) {
            if (index >= layer.vertices.size()) return true;
            x += layer.vertices[index].pos[0] / 3.f;
            z += layer.vertices[index].pos[2] / 3.f;
        }
        return x >= plateMin[0] - kPlateMargin && x <= plateMax[0] + kPlateMargin && z >= plateMin[1] - kPlateMargin &&
               z <= plateMax[1] + kPlateMargin;
    };

    // All layers go into one vertex buffer; within a layer, faces are grouped by material.
    std::vector<MmoVertex> vertices;
    std::vector<uint32_t> indices;
    for (const MmoLayer& layer : mmo.layers) {
        GpuLayer gpuLayer;
        gpuLayer.name = layer.name;
        if (!layer.vertices.empty()) {
            gpuLayer.minY = gpuLayer.maxY = layer.vertices.front().pos[1];
            for (const MmoVertex& v : layer.vertices) {
                gpuLayer.minY = std::min(gpuLayer.minY, v.pos[1]);
                gpuLayer.maxY = std::max(gpuLayer.maxY, v.pos[1]);
            }
        }
        const uint32_t baseVertex = (uint32_t)vertices.size();
        vertices.insert(vertices.end(), layer.vertices.begin(), layer.vertices.end());

        std::vector<const MmoFace*> faces;
        faces.reserve(layer.faces.size());
        const bool clip = hasPlate && layer.name == "inside";
        for (const MmoFace& f : layer.faces)
            if (!clip || onPlate(layer, f)) faces.push_back(&f);
        std::stable_sort(faces.begin(), faces.end(),
                         [](const MmoFace* a, const MmoFace* b) { return a->material < b->material; });

        for (size_t i = 0; i < faces.size();) {
            const uint32_t material = faces[i]->material;
            DrawBatch batch;
            batch.firstIndex = (uint32_t)indices.size();
            for (; i < faces.size() && faces[i]->material == material; ++i)
                for (uint16_t index : faces[i]->index) indices.push_back(baseVertex + index);
            batch.indexCount = (uint32_t)indices.size() - batch.firstIndex;

            if (material < mmo.materials.size()) {
                const MmoMaterial& m = mmo.materials[material];
                batch.texture = mTextures.Get(m.texture);
                std::copy(m.diffuse, m.diffuse + 3, batch.color);
                if (m.unknown[4] > 0.01f && m.unknown[4] < 1.f && !m.texture.empty()) batch.opacity = 1.f - m.unknown[4];
            } else {
                batch.texture = mTextures.White();
            }
            gpuLayer.batches.push_back(batch);
        }
        model->layers.push_back(std::move(gpuLayer));
    }

    if (gpu::ActiveApi() == gpu::Api::Vulkan) {   // the vertex layout goes with the pipeline (MmoVertex: 0, 1, 2)
        model->vbo = vk::GetDevice().CreateBuffer(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices.data(),
                                                  vertices.size() * sizeof(MmoVertex));
        model->ibo = vk::GetDevice().CreateBuffer(VK_BUFFER_USAGE_INDEX_BUFFER_BIT, indices.data(),
                                                  indices.size() * sizeof(uint32_t));
        return model;
    }
    glGenVertexArrays(1, &model->vao);
    glBindVertexArray(model->vao);
    glGenBuffers(1, &model->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, model->vbo);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(MmoVertex), vertices.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &model->ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, model->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MmoVertex), (const void*)offsetof(MmoVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MmoVertex), (const void*)offsetof(MmoVertex, normal));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(MmoVertex), (const void*)offsetof(MmoVertex, uv));
    glBindVertexArray(0);
    return model;
}

}  // namespace reborn

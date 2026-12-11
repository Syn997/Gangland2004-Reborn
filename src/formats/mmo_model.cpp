// SPDX-License-Identifier: GPL-3.0-or-later
// formats/mmo_model.cpp - see mmo_model.h and docs/formats.md ("MMO model")
#include "formats/mmo_model.h"

#include "formats/binary_reader.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace reborn {

bool IsHelperLayer(const std::string& name) {
    static const char* kHelperWords[] = {
        "collision", "path", "shadow", "physics", "height", "workzone", "helper", "editor",
        "fow" /* fog of war */, "door", "entrance", "pickup", "walk", "seek", "window pos"};
    for (const char* word : kHelperWords)
        if (name.find(word) != std::string::npos) return true;
    return false;
}

static void ComputeNormals(MmoLayer& layer) {
    const size_t vertexCount = layer.vertices.size();
    for (auto& v : layer.vertices) v.normal[0] = v.normal[1] = v.normal[2] = 0.f;
    // sum of (area-weighted) face normals, like the original loader
    for (const auto& f : layer.faces) {
        if (f.index[0] >= vertexCount || f.index[1] >= vertexCount || f.index[2] >= vertexCount) continue;
        const float* a = layer.vertices[f.index[0]].pos;
        const float* b = layer.vertices[f.index[1]].pos;
        const float* c = layer.vertices[f.index[2]].pos;
        float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        float e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        for (int corner = 0; corner < 3; ++corner)
            for (int k = 0; k < 3; ++k) layer.vertices[f.index[corner]].normal[k] += n[k];
    }
    for (auto& v : layer.vertices) {
        float len = std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] + v.normal[2] * v.normal[2]);
        if (len > 1e-12f) {
            for (float& x : v.normal) x /= len;
        } else {
            v.normal[0] = 0; v.normal[1] = 1; v.normal[2] = 0;
        }
    }
}

bool MmoModel::Parse(const uint8_t* data, size_t size, std::string* error) {
    if (size < 8 || std::memcmp(data, "MMO1", 4) != 0) {
        if (error) *error = "not an MMO1 file";
        return false;
    }
    BinaryReader r(data + 4, size - 4);

    const uint32_t materialCount = r.U32();
    if (materialCount > 4096) {
        if (error) *error = "implausible material count";
        return false;
    }
    materials.resize(materialCount);
    for (auto& m : materials) {
        m.name = r.CString();
        for (float& f : m.diffuse) f = r.F32();
        m.alpha = r.F32();
        for (float& f : m.unknown) f = r.F32();
        m.texture = r.CString();
    }

    const uint8_t layerCount = r.U8();
    layers.resize(layerCount);
    bool firstVertex = true;
    for (auto& layer : layers) {
        layer.name = r.CString();

        const uint32_t vertexCount = r.U32();
        if (!r.Need((size_t)vertexCount * 20)) break;
        layer.vertices.resize(vertexCount);
        for (auto& v : layer.vertices) {
            v.pos[0] = r.F32(); v.pos[1] = r.F32(); v.pos[2] = r.F32();
            v.uv[0] = r.F32(); v.uv[1] = r.F32();
            for (int k = 0; k < 3; ++k) {
                if (firstVertex) boundsMin[k] = boundsMax[k] = v.pos[k];
                boundsMin[k] = std::min(boundsMin[k], v.pos[k]);
                boundsMax[k] = std::max(boundsMax[k], v.pos[k]);
            }
            firstVertex = false;
        }

        const uint32_t faceCount = r.U32();
        if (!r.Need((size_t)faceCount * 10)) break;
        layer.faces.resize(faceCount);
        for (auto& f : layer.faces) {
            f.material = r.U32();
            for (auto& i : f.index) i = r.U16();
        }
        ComputeNormals(layer);
    }
    if (!r.ok) {
        if (error) *error = "truncated MMO file";
        return false;
    }
    return true;
}

const MmoLayer* MmoModel::FindLayer(const std::string& name) const {
    for (const auto& layer : layers)
        if (layer.name == name) return &layer;
    return nullptr;
}

}  // namespace reborn

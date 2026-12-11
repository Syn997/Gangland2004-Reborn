// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/assets/model_cache.h - MMO models uploaded to the GPU, cached by path
// =====================================================================================================
//  One GpuModel = one vertex buffer holding all layers. Each layer is a list of DrawBatches (index
//  ranges sharing one material), so the renderer can pick layers by name ("wall3", "night", ...)
//  and draw each with one call per material.
//
//  Vertex layout (MmoVertex): location 0 = position, 1 = normal, 2 = uv.
// =====================================================================================================
#pragma once

#include "render/backend/gl/gl_api.h"
#include "render/assets/texture_cache.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

struct DrawBatch {
    uint32_t firstIndex = 0, indexCount = 0;
    const Texture* texture = nullptr;     // never null
    float color[4] = {1, 1, 1, 1};        // material diffuse colour
    float opacity = 1;                    // < 1: see-through glass (the material's 5th unknown value is its
                                          // transparency, "Windows" 0.75: shop counters, windows)
};

struct GpuLayer {
    std::string name;
    std::vector<DrawBatch> batches;
    float minY = 0, maxY = 0;             // height range of its vertices (model space)
};

struct GpuModel {
    GLuint vao = 0, vbo = 0, ibo = 0;
    std::vector<GpuLayer> layers;
    float boundsMin[3] = {}, boundsMax[3] = {};

    const GpuLayer* Layer(const std::string& name) const {
        for (const auto& layer : layers)
            if (layer.name == name) return &layer;
        return nullptr;
    }
};

class ModelCache {
public:
    explicit ModelCache(TextureCache& textures) : mTextures(textures) {}
    ~ModelCache();
    ModelCache(const ModelCache&) = delete;
    ModelCache& operator=(const ModelCache&) = delete;

    /// nullptr if the file is missing or broken (logged once).
    const GpuModel* Get(const std::string& path);
    size_t Count() const { return mModels.size(); }

private:
    std::unique_ptr<GpuModel> Load(const std::string& vfsPath);

    TextureCache& mTextures;
    std::unordered_map<std::string, std::unique_ptr<GpuModel>> mModels;   // null entry = known missing
};

/// Issues one glDrawElements for a batch (the model's VAO must be bound).
inline void DrawBatchElements(const DrawBatch& batch) {
    glDrawElements(GL_TRIANGLES, (GLsizei)batch.indexCount, GL_UNSIGNED_INT,
                   (const void*)(uintptr_t)(batch.firstIndex * sizeof(uint32_t)));
}

}  // namespace reborn

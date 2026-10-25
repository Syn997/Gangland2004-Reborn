// Gangland Reborn - GPU resource caches: textures (DDS from the game archives) and models (MMO)
#pragma once
#include "formats/mmo.h"
#include "render/gl.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gl
{

    struct Texture
    {
        GLuint id = 0;
        int width = 0, height = 0;
        bool hasAlpha = false;
    };

    class TextureCache
    {
    public:
        // Accepts the paths stored in models/ini files (".tga" is mapped to the shipped ".dds").
        const Texture *Get(const std::string &path);
        const Texture *White();
        size_t Count() const { return mTextures.size(); }

    private:
        std::unordered_map<std::string, std::unique_ptr<Texture>> mTextures;
        Texture mWhite;
    };

    // One draw batch: a contiguous index range sharing a material/texture.
    struct DrawBatch
    {
        uint32_t firstIndex = 0, indexCount = 0;
        const Texture *texture = nullptr;
        float color[4] = {1, 1, 1, 1};
    };

    struct GpuLayer
    {
        std::string name;
        std::vector<DrawBatch> batches;
    };

    struct GpuModel
    {
        GLuint vao = 0, vbo = 0, ibo = 0;
        std::vector<GpuLayer> layers;
        float bmin[3], bmax[3];
        const GpuLayer *Layer(const std::string &n) const
        {
            for (auto &l : layers)
                if (l.name == n)
                    return &l;
            return nullptr;
        }
    };

    class ModelCache
    {
    public:
        explicit ModelCache(TextureCache &t) : mTex(t) {}
        const GpuModel *Get(const std::string &path); // nullptr if missing/broken
        size_t Count() const { return mModels.size(); }

    private:
        TextureCache &mTex;
        std::unordered_map<std::string, std::unique_ptr<GpuModel>> mModels;
    };

} // namespace gl

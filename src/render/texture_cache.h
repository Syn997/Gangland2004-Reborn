// =====================================================================================================
//  render/texture_cache.h - GPU textures loaded from the game's DDS files, cached by path
// =====================================================================================================
//  Models and ini files name textures ".tga" (the artists' source files); the game ships the same
//  names as ".dds". Get() accepts either. A missing texture is logged once and replaced by white, so
//  a broken mod never crashes the engine.
// =====================================================================================================
#pragma once

#include "render/gl_api.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace reborn {

struct Texture {
    GLuint id = 0;
    int width = 0, height = 0;
    bool hasAlpha = false;
};

class TextureCache {
public:
    TextureCache() = default;
    ~TextureCache();
    TextureCache(const TextureCache&) = delete;
    TextureCache& operator=(const TextureCache&) = delete;

    /// Never returns null (falls back to White()).
    const Texture* Get(const std::string& path);
    /// 1x1 white texture, used for untextured materials.
    const Texture* White();
    size_t Count() const { return mTextures.size(); }

private:
    std::unique_ptr<Texture> LoadDds(const std::string& vfsPath);

    std::unordered_map<std::string, std::unique_ptr<Texture>> mTextures;   // null entry = known missing
    Texture mWhite;
};

/// "data/textures/Wall.tga" -> "data/textures/wall.dds"
std::string TexturePathToDds(const std::string& path);

}  // namespace reborn

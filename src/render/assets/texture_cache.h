// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/assets/texture_cache.h - GPU textures loaded from the game's DDS files, cached by path
// =====================================================================================================
//  Models and ini files name textures ".tga" (the artists' source files); the game ships the same
//  names as ".dds". Get() accepts either. A missing texture is logged once and replaced by white, so
//  a broken mod never crashes the engine.
// =====================================================================================================
#pragma once

#include "render/backend/gl/gl_api.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace reborn {

/// Milestone Q.3: what a texture is made of, from its folder (the modern light's roughness, reflection, relief).
/// The buildings' textures are atlases (wall, windows and door in one picture) and stay Plain.
enum class SurfaceMaterial { Plain, Street, CarPaint, Glass, Metal, Wood };
SurfaceMaterial MaterialOfTexture(const std::string& path);

struct Texture {
    GLuint id = 0;
    SurfaceMaterial material = SurfaceMaterial::Plain;
    int width = 0, height = 0;
    bool hasAlpha = false;
    bool mipmapped = false;
    int levels = 1;            // mip levels uploaded
    int generatedLevels = 0;   // of them made by Reborn (milestone G.9: the original's have none)
    bool hd = false;           // milestone M.1: from the HD texture pack (render/assets/texture_pack.h)
};

class TexturePack;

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
    /// Milestone G.6: anisotropic filtering of the mipmapped textures (1 = off; both looks since Q.2); applied to the
    /// loaded ones and every one loaded later.
    void SetAnisotropy(float amount);
    /// Milestone G.9: show the mipmaps Reborn made (the remastered look) or only the full-size level (the original's).
    void SetMipmaps(bool on);
    /// Milestone M.1: the HD texture pack (may be null) and whether its textures are shown; switching reloads the
    /// loaded textures in place (pointers handed out stay valid).
    void SetPack(const TexturePack* pack) { mPack = pack; }
    void SetHd(bool on);
    size_t HdCount() const;

private:
    std::unique_ptr<Texture> LoadDds(const std::string& vfsPath);
    bool LoadFromPack(const std::string& vfsPath, size_t sourceSize, Texture& texture);
    const TexturePack* mPack = nullptr;
    bool mHd = true;

    std::unordered_map<std::string, std::unique_ptr<Texture>> mTextures;   // null entry = known missing
    Texture mWhite;
    float mAnisotropy = 1.f;
    bool mMipmaps = true;
};

/// "data/textures/Wall.tga" -> "data/textures/wall.dds"
std::string TexturePathToDds(const std::string& path);

}  // namespace reborn

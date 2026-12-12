// SPDX-License-Identifier: GPL-3.0-or-later
// render/assets/texture_cache.cpp - see texture_cache.h
#include "render/assets/texture_cache.h"

#include "core/log.h"
#include "core/vfs.h"
#include "formats/dds_image.h"
#include "render/assets/texture_pack.h"
#include "render/assets/texture_tools.h"
#include "render/backend/vk/vk_device.h"
#include "render/gpu.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

namespace reborn {

namespace {

// ---- milestone G.9: mipmaps. The original's textures have none (2962 DDS files, all one level) and its D3D renderer
// makes every texture with one level (rendererd3d.dll: CreateTexture(.., Levels = 1, ..)): distant streets shimmer.
// The remastered look builds them here: averaged 2 x 2 (colour weighted by alpha, so cut-outs get no dark rims), the
// share of a cut-out texture that passes the alpha test kept on every level (fences and leaves do not melt away in
// the distance), then compressed again (DXT3) so they cost a third more memory, not four times.

uint16_t To565(const float c[3]) {
    const int r = std::clamp((int)std::lround(c[0] * 31.f / 255.f), 0, 31);
    const int g = std::clamp((int)std::lround(c[1] * 63.f / 255.f), 0, 63);
    const int b = std::clamp((int)std::lround(c[2] * 31.f / 255.f), 0, 31);
    return (uint16_t)(r << 11 | g << 5 | b);
}

void From565(uint16_t v, float c[3]) {
    c[0] = (float)((v >> 11) & 31) * 255.f / 31.f;
    c[1] = (float)((v >> 5) & 63) * 255.f / 63.f;
    c[2] = (float)(v & 31) * 255.f / 31.f;
}

/// One DXT3 block (explicit 4-bit alpha, four colours on the line between the block's darkest and brightest).
void EncodeDxt3Block(const Rgba& image, int bx, int by, uint8_t* out) {
    float lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
    uint64_t alpha = 0;
    for (int i = 0; i < 16; ++i) {
        const uint8_t* p = image.At(bx + (i & 3), by + (i >> 2));
        alpha |= (uint64_t)((p[3] * 15 + 127) / 255) << (4 * i);
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], (float)p[k]);
            hi[k] = std::max(hi[k], (float)p[k]);
        }
    }
    for (int k = 0; k < 3; ++k) {   // inset a little: the ends are hit less often than the middle
        const float inset = (hi[k] - lo[k]) / 16.f;
        lo[k] += inset;
        hi[k] -= inset;
    }
    const uint16_t c0 = To565(hi), c1 = To565(lo);
    float palette[4][3];
    From565(c0, palette[0]);
    From565(c1, palette[1]);
    for (int k = 0; k < 3; ++k) {
        palette[2][k] = (2 * palette[0][k] + palette[1][k]) / 3.f;
        palette[3][k] = (palette[0][k] + 2 * palette[1][k]) / 3.f;
    }
    uint32_t indices = 0;
    for (int i = 0; i < 16; ++i) {
        const uint8_t* p = image.At(bx + (i & 3), by + (i >> 2));
        int best = 0;
        float bestDistance = 1e30f;
        for (int j = 0; j < 4; ++j) {
            float d = 0;
            for (int k = 0; k < 3; ++k) d += (p[k] - palette[j][k]) * (p[k] - palette[j][k]);
            if (d < bestDistance) bestDistance = d, best = j;
        }
        indices |= (uint32_t)best << (2 * i);
    }
    std::memcpy(out, &alpha, 8);
    std::memcpy(out + 8, &c0, 2);
    std::memcpy(out + 10, &c1, 2);
    std::memcpy(out + 12, &indices, 4);
}

std::vector<uint8_t> EncodeDxt3(const Rgba& image) {
    const int blocksX = (image.width + 3) / 4, blocksY = (image.height + 3) / 4;
    std::vector<uint8_t> out((size_t)blocksX * blocksY * 16);
    for (int y = 0; y < blocksY; ++y)
        for (int x = 0; x < blocksX; ++x) EncodeDxt3Block(image, x * 4, y * 4, &out[((size_t)y * blocksX + x) * 16]);
    return out;
}

bool OnVulkan() {
    return gpu::ActiveApi() == gpu::Api::Vulkan;
}

/// A texture being made (milestone S.3b). OpenGL: the very calls as before, in their order (glGenTextures,
/// glBindTexture, one glTexImage2D / glCompressedTexImage2D per level, glTexParameter). Vulkan: the levels are
/// kept and become one image in Finish (a level given twice - the base made again as DXT3 - keeps the last).
class Upload {
public:
    explicit Upload(Texture& texture) : mTexture(texture), mVulkan(OnVulkan()) {
        if (mVulkan) return;
        glGenTextures(1, &texture.id);
        glBindTexture(GL_TEXTURE_2D, texture.id);
    }

    void Rgba(int level, int width, int height, const void* pixels) {
        if (!mVulkan) {
            glTexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            return;
        }
        Keep(level, vk::TextureFormat::Rgba8, width, height, pixels, (size_t)width * height * 4);
    }

    void Compressed(int level, GLenum format, int width, int height, size_t bytes, const void* blocks) {
        if (!mVulkan) {
            glCompressedTexImage2D(GL_TEXTURE_2D, (GLint)level, format, width, height, 0, (GLsizei)bytes, blocks);
            return;
        }
        const vk::TextureFormat f = format == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT   ? vk::TextureFormat::Bc1
                                    : format == GL_COMPRESSED_RGBA_S3TC_DXT3_EXT ? vk::TextureFormat::Bc2
                                                                                 : vk::TextureFormat::Bc3;
        Keep(level, f, width, height, blocks, bytes);
    }

    /// The reading: the last mip level shown (0: none), repeated, anisotropic filtering (> 1 only with mips).
    void Finish(int maxLevel, float anisotropy) {
        if (!mVulkan) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, maxLevel);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, maxLevel > 0 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            if (anisotropy > 1.f) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, anisotropy);
            return;
        }
        std::vector<vk::TextureLevel> levels;
        for (const Level& l : mLevels) {
            if (l.bytes.empty()) break;   // levels come in order; a gap ends the chain
            vk::TextureLevel level;
            level.width = l.width;
            level.height = l.height;
            level.data = l.bytes.data();
            level.bytes = l.bytes.size();
            levels.push_back(level);
        }
        vk::Sampling sampling;
        sampling.repeat = true;
        sampling.maxLevel = std::min(maxLevel, (int)levels.size() - 1);
        sampling.anisotropy = anisotropy;
        mTexture.id = vk::GetDevice().CreateTextureLevels(mFormat, levels, sampling);
    }

private:
    struct Level {
        int width = 0, height = 0;
        std::vector<uint8_t> bytes;
    };
    void Keep(int level, vk::TextureFormat format, int width, int height, const void* data, size_t bytes) {
        if (level < 0) return;
        if ((size_t)level >= mLevels.size()) mLevels.resize((size_t)level + 1);
        Level& l = mLevels[(size_t)level];
        l.width = width;
        l.height = height;
        const uint8_t* from = static_cast<const uint8_t*>(data);
        l.bytes.assign(from, from + bytes);
        if (level == 0 || mLevels.size() == 1) mFormat = format;
    }

    Texture& mTexture;
    bool mVulkan;
    vk::TextureFormat mFormat = vk::TextureFormat::Rgba8;
    std::vector<Level> mLevels;
};

void DeleteGpuTexture(GLuint& id) {
    if (!id) return;
    if (OnVulkan()) vk::GetDevice().DeleteTexture(id);
    else glDeleteTextures(1, &id);
    id = 0;
}

/// Vulkan: how a world texture is read (repeated; its mip levels while shown; anisotropic with mips).
vk::Sampling WorldSampling(const Texture& t, bool showMips, float anisotropy) {
    vk::Sampling s;
    s.repeat = true;
    s.maxLevel = showMips ? t.levels - 1 : 0;
    s.anisotropy = t.mipmapped ? anisotropy : 1.f;
    return s;
}

bool GpuDecodesS3tc() {
    static const bool yes = OnVulkan() ? vk::GetDevice().HasBc() : HasGlExtension("GL_EXT_texture_compression_s3tc");
    return yes;
}

}  // namespace

std::string TexturePathToDds(const std::string& path) {
    std::string p = Vfs::Normalize(path);
    const size_t dot = p.find_last_of('.');
    if (dot != std::string::npos && p.find('/', dot) == std::string::npos) p.erase(dot);
    return p + ".dds";
}

TextureCache::~TextureCache() {
    for (auto& entry : mTextures)
        if (entry.second && entry.second->id) DeleteGpuTexture(entry.second->id);
    if (mWhite.id) DeleteGpuTexture(mWhite.id);
}

const Texture* TextureCache::White() {
    if (!mWhite.id) {
        const uint8_t pixel[4] = {255, 255, 255, 255};
        if (OnVulkan()) {   // nearest and repeated, as OpenGL's defaults below
            vk::Sampling sampling;
            sampling.repeat = sampling.nearest = true;
            mWhite.id = vk::GetDevice().CreateTextureLevels(vk::TextureFormat::Rgba8, {{1, 1, pixel, 4}}, sampling);
            mWhite.width = mWhite.height = 1;
            return &mWhite;
        }
        glGenTextures(1, &mWhite.id);
        glBindTexture(GL_TEXTURE_2D, mWhite.id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        mWhite.width = mWhite.height = 1;
    }
    return &mWhite;
}

SurfaceMaterial MaterialOfTexture(const std::string& pathIn) {
    std::string path = pathIn;
    for (char& c : path) c = c == '\\' ? '/' : (char)std::tolower((unsigned char)c);
    auto has = [&](const char* part) { return path.find(part) != std::string::npos; };
    if (has("ground_tiles/") && (has("asphalt") || has("cobblestone") || has("pavement") || has("freeway") ||
                                  has("parkinglot")))
        return SurfaceMaterial::Street;
    if (has("vehicles/windows") || has("buildings/windows/")) return SurfaceMaterial::Glass;
    if (has("vehicles/") && !has("vehicles/headlights") && !has("vehicles/selection") && !has("vehicles/damage"))
        return SurfaceMaterial::CarPaint;
    for (const char* metal : {"light_post", "container", "/crane", "girders", "trafficlight", "mailbox", "parkometer",
                              "firehydrant", "phonebooth", "powerpoles", "search_light", "train_waggon", "barrels",
                              "garbage_bin", "small_round_container", "trafficsigns"})
        if (has(metal)) return SurfaceMaterial::Metal;
    for (const char* wood : {"pallet", "planks", "pier", "bench", "walkbridge"})
        if (has(wood)) return SurfaceMaterial::Wood;
    return SurfaceMaterial::Plain;
}

const Texture* TextureCache::Get(const std::string& path) {
    if (path.empty()) return White();
    const std::string key = TexturePathToDds(path);
    auto it = mTextures.find(key);
    if (it == mTextures.end()) {
        it = mTextures.emplace(key, LoadDds(key)).first;
        if (it->second) it->second->material = MaterialOfTexture(key);
    }
    return it->second ? it->second.get() : White();
}

std::unique_ptr<Texture> TextureCache::LoadDds(const std::string& vfsPath) {
    std::vector<uint8_t> bytes;
    DdsImage image;
    if (!GetVfs().Read(vfsPath, bytes) || !image.Parse(bytes.data(), bytes.size())) {
        LogWarn("texture not found: %s", vfsPath.c_str());
        return nullptr;
    }
    const bool gpuDecodesS3tc = GpuDecodesS3tc();

    auto texture = std::make_unique<Texture>();
    if (mHd && mPack && LoadFromPack(vfsPath, bytes.size(), *texture)) return texture;
    texture->width = (int)image.width;
    texture->height = (int)image.height;
    texture->hasAlpha = image.format != DdsImage::Format::DXT1;
    Upload upload(*texture);

    std::vector<uint8_t> rgba;
    for (size_t level = 0; level < image.levels.size(); ++level) {
        const DdsImage::Level& mip = image.levels[level];
        if (image.format == DdsImage::Format::RGBA8) {
            rgba.assign(mip.data, mip.data + mip.size);
            for (size_t i = 0; i + 3 < rgba.size(); i += 4) std::swap(rgba[i], rgba[i + 2]);   // BGRA -> RGBA
            upload.Rgba((int)level, mip.width, mip.height, rgba.data());
        } else if (gpuDecodesS3tc) {
            const GLenum format = image.format == DdsImage::Format::DXT1   ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
                                  : image.format == DdsImage::Format::DXT3 ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
                                                                           : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
            upload.Compressed((int)level, format, mip.width, mip.height, mip.size, mip.data);
        } else {   // decode on the CPU
            rgba.resize((size_t)mip.width * mip.height * 4);
            DecodeDxt(image.format, mip.width, mip.height, mip.data, rgba.data());
            upload.Rgba((int)level, mip.width, mip.height, rgba.data());
        }
    }
    int levels = (int)image.levels.size();
    // milestone G.9: the missing mipmaps (see the top), from the full-size level
    if (levels == 1 && std::max(image.width, image.height) >= 8) {
        Rgba level;
        level.width = (int)image.width;
        level.height = (int)image.height;
        const DdsImage::Level& base = image.levels[0];
        if (image.format == DdsImage::Format::RGBA8) {
            level.pixels.assign(base.data, base.data + base.size);
            for (size_t i = 0; i + 3 < level.pixels.size(); i += 4) std::swap(level.pixels[i], level.pixels[i + 2]);
        } else {
            level.pixels.resize((size_t)level.width * level.height * 4);
            DecodeDxt(image.format, base.width, base.height, base.data, level.pixels.data());
        }
        const float coverage = Coverage(level, 1.f);
        const bool cutOut = texture->hasAlpha && coverage > 0.02f && coverage < 0.98f;
        const bool compress = gpuDecodesS3tc && image.format != DdsImage::Format::RGBA8;
        while (level.width > 1 || level.height > 1) {
            level = Half(level);
            if (cutOut) KeepCoverage(level, coverage);
            if (compress) {
                const std::vector<uint8_t> blocks = EncodeDxt3(level);
                upload.Compressed(levels, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, level.width, level.height, blocks.size(),
                                  blocks.data());
            } else {
                upload.Rgba(levels, level.width, level.height, level.pixels.data());
            }
            ++levels;
        }
        if (compress && image.format != DdsImage::Format::DXT3) {   // all levels need one format: the base again as DXT3
            Rgba full;
            full.width = (int)image.width;
            full.height = (int)image.height;
            full.pixels.resize((size_t)full.width * full.height * 4);
            DecodeDxt(image.format, base.width, base.height, base.data, full.pixels.data());
            const std::vector<uint8_t> blocks = EncodeDxt3(full);
            upload.Compressed(0, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, full.width, full.height, blocks.size(), blocks.data());
        }
        texture->generatedLevels = levels - 1;
    }
    const bool hasMips = levels > 1;
    texture->levels = levels;
    // Reborn's own levels only while SetMipmaps allows them (both looks since milestone Q.2)
    const bool showMips = hasMips && (texture->generatedLevels == 0 || mMipmaps);
    upload.Finish(showMips ? levels - 1 : 0, hasMips ? mAnisotropy : 1.f);
    texture->mipmapped = hasMips;
    return texture;
}

bool TextureCache::LoadFromPack(const std::string& vfsPath, size_t sourceSize, Texture& texture) {
    // only the game's own file (a mod's texture wins), as the pack recorded it
    const std::string real = GetVfs().Resolve(vfsPath);
    const std::string origin = GetVfs().Origin(vfsPath);
    if (real.empty() || origin.size() < 4 || origin.compare(origin.size() - 4, 4, ".lfm") != 0) return false;
    const std::string file = mPack->Find(real, sourceSize);
    if (file.empty()) return false;
    std::ifstream in(std::filesystem::u8path(file), std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    DdsImage image;
    if (bytes.empty() || !image.Parse(bytes.data(), bytes.size()) || image.format == DdsImage::Format::RGBA8) return false;
    const bool gpuDecodesS3tc = GpuDecodesS3tc();
    texture.width = (int)image.width;
    texture.height = (int)image.height;
    texture.hasAlpha = image.format != DdsImage::Format::DXT1;
    texture.hd = true;
    Upload upload(texture);
    std::vector<uint8_t> rgba;
    for (size_t level = 0; level < image.levels.size(); ++level) {
        const DdsImage::Level& mip = image.levels[level];
        if (gpuDecodesS3tc) {
            const GLenum format = image.format == DdsImage::Format::DXT1   ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
                                  : image.format == DdsImage::Format::DXT3 ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
                                                                           : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
            upload.Compressed((int)level, format, mip.width, mip.height, mip.size, mip.data);
        } else {
            rgba.resize((size_t)mip.width * mip.height * 4);
            DecodeDxt(image.format, mip.width, mip.height, mip.data, rgba.data());
            upload.Rgba((int)level, mip.width, mip.height, rgba.data());
        }
    }
    texture.levels = (int)image.levels.size();
    texture.mipmapped = texture.levels > 1;
    upload.Finish(texture.levels - 1, texture.mipmapped ? mAnisotropy : 1.f);
    return true;
}

void TextureCache::SetHd(bool on) {
    if (on == mHd) return;
    mHd = on;
    if (!mPack) return;
    for (auto& entry : mTextures) {   // reload in place: models keep their Texture pointers
        if (!entry.second) continue;
        std::unique_ptr<Texture> fresh = LoadDds(entry.first);
        if (!fresh) continue;
        DeleteGpuTexture(entry.second->id);
        *entry.second = *fresh;
        fresh->id = 0;
    }
    if (!OnVulkan()) glBindTexture(GL_TEXTURE_2D, 0);
}

size_t TextureCache::HdCount() const {
    size_t count = 0;
    for (const auto& entry : mTextures) count += entry.second && entry.second->hd ? 1 : 0;
    return count;
}

void TextureCache::SetMipmaps(bool on) {
    if (on == mMipmaps) return;
    mMipmaps = on;
    for (auto& entry : mTextures) {
        const Texture* t = entry.second.get();
        if (!t || t->generatedLevels == 0) continue;
        if (OnVulkan()) {
            vk::GetDevice().SetSampling(t->id, WorldSampling(*t, on, mAnisotropy));
            continue;
        }
        glBindTexture(GL_TEXTURE_2D, t->id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, on ? t->levels - 1 : 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, on ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    }
    if (!OnVulkan()) glBindTexture(GL_TEXTURE_2D, 0);
}

void TextureCache::SetAnisotropy(float amount) {
    if (amount == mAnisotropy) return;
    mAnisotropy = amount;
    for (auto& entry : mTextures) {
        if (!entry.second || !entry.second->mipmapped) continue;
        if (OnVulkan()) {
            const Texture& t = *entry.second;
            vk::GetDevice().SetSampling(t.id, WorldSampling(t, t.levels > 1 && (t.generatedLevels == 0 || mMipmaps), amount));
            continue;
        }
        glBindTexture(GL_TEXTURE_2D, entry.second->id);
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, amount);
    }
    if (!OnVulkan()) glBindTexture(GL_TEXTURE_2D, 0);
}

}  // namespace reborn

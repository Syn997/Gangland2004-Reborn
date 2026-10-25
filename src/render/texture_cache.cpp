// render/texture_cache.cpp - see texture_cache.h
#include "render/texture_cache.h"

#include "core/log.h"
#include "core/vfs.h"
#include "formats/dds_image.h"

#include <utility>
#include <vector>

namespace reborn {

std::string TexturePathToDds(const std::string& path) {
    std::string p = Vfs::Normalize(path);
    const size_t dot = p.find_last_of('.');
    if (dot != std::string::npos && p.find('/', dot) == std::string::npos) p.erase(dot);
    return p + ".dds";
}

TextureCache::~TextureCache() {
    for (auto& entry : mTextures)
        if (entry.second && entry.second->id) glDeleteTextures(1, &entry.second->id);
    if (mWhite.id) glDeleteTextures(1, &mWhite.id);
}

const Texture* TextureCache::White() {
    if (!mWhite.id) {
        const uint8_t pixel[4] = {255, 255, 255, 255};
        glGenTextures(1, &mWhite.id);
        glBindTexture(GL_TEXTURE_2D, mWhite.id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        mWhite.width = mWhite.height = 1;
    }
    return &mWhite;
}

const Texture* TextureCache::Get(const std::string& path) {
    if (path.empty()) return White();
    const std::string key = TexturePathToDds(path);
    auto it = mTextures.find(key);
    if (it == mTextures.end()) it = mTextures.emplace(key, LoadDds(key)).first;
    return it->second ? it->second.get() : White();
}

std::unique_ptr<Texture> TextureCache::LoadDds(const std::string& vfsPath) {
    std::vector<uint8_t> bytes;
    DdsImage image;
    if (!GetVfs().Read(vfsPath, bytes) || !image.Parse(bytes.data(), bytes.size())) {
        LogWarn("texture not found: %s", vfsPath.c_str());
        return nullptr;
    }
    static const bool gpuDecodesS3tc = HasGlExtension("GL_EXT_texture_compression_s3tc");

    auto texture = std::make_unique<Texture>();
    texture->width = (int)image.width;
    texture->height = (int)image.height;
    texture->hasAlpha = image.format != DdsImage::Format::DXT1;
    glGenTextures(1, &texture->id);
    glBindTexture(GL_TEXTURE_2D, texture->id);

    std::vector<uint8_t> rgba;
    for (size_t level = 0; level < image.levels.size(); ++level) {
        const DdsImage::Level& mip = image.levels[level];
        if (image.format == DdsImage::Format::RGBA8) {
            rgba.assign(mip.data, mip.data + mip.size);
            for (size_t i = 0; i + 3 < rgba.size(); i += 4) std::swap(rgba[i], rgba[i + 2]);   // BGRA -> RGBA
            glTexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA, mip.width, mip.height, 0, GL_RGBA,
                         GL_UNSIGNED_BYTE, rgba.data());
        } else if (gpuDecodesS3tc) {
            const GLenum format = image.format == DdsImage::Format::DXT1   ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
                                  : image.format == DdsImage::Format::DXT3 ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
                                                                           : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
            glCompressedTexImage2D(GL_TEXTURE_2D, (GLint)level, format, mip.width, mip.height, 0,
                                   (GLsizei)mip.size, mip.data);
        } else {   // decode on the CPU
            rgba.resize((size_t)mip.width * mip.height * 4);
            DecodeDxt(image.format, mip.width, mip.height, mip.data, rgba.data());
            glTexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA, mip.width, mip.height, 0, GL_RGBA,
                         GL_UNSIGNED_BYTE, rgba.data());
        }
    }
    const bool hasMips = image.levels.size() > 1;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)image.levels.size() - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, hasMips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return texture;
}

}  // namespace reborn

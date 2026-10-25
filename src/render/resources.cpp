#include "render/resources.h"
#include "core/log.h"
#include "core/vfs.h"
#include "formats/dds.h"
#include <algorithm>

#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif

namespace gl
{

    static std::string TextureCandidate(const std::string &p)
    {
        std::string n = Vfs::Normalize(p);
        size_t dot = n.find_last_of('.');
        if (dot != std::string::npos)
            n = n.substr(0, dot);
        return n + ".dds";
    }

    const Texture *TextureCache::White()
    {
        if (!mWhite.id)
        {
            uint8_t px[4] = {255, 255, 255, 255};
            glGenTextures(1, &mWhite.id);
            glBindTexture(GL_TEXTURE_2D, mWhite.id);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            mWhite.width = mWhite.height = 1;
        }
        return &mWhite;
    }

    const Texture *TextureCache::Get(const std::string &path)
    {
        if (path.empty())
            return White();
        std::string key = TextureCandidate(path);
        auto it = mTextures.find(key);
        if (it != mTextures.end())
            return it->second.get();

        auto tex = std::make_unique<Texture>();
        std::vector<uint8_t> buf;
        DdsImage img;
        if (!GetVfs().Read(key, buf) || !img.Parse(buf.data(), buf.size()))
        {
            LogWarn("texture not found: %s", key.c_str());
            mTextures[key] = nullptr;
            return White();
        }
        static const bool s3tc = HasExtension("GL_EXT_texture_compression_s3tc");
        glGenTextures(1, &tex->id);
        glBindTexture(GL_TEXTURE_2D, tex->id);
        tex->width = (int)img.width;
        tex->height = (int)img.height;
        tex->hasAlpha = img.format != DdsImage::DXT1;
        std::vector<uint8_t> rgba;
        for (size_t i = 0; i < img.levels.size(); ++i)
        {
            const auto &L = img.levels[i];
            if (img.format == DdsImage::RGBA8)
            {
                rgba.assign(L.data, L.data + L.size);
                for (size_t k = 0; k + 3 < rgba.size(); k += 4)
                    std::swap(rgba[k], rgba[k + 2]);
                glTexImage2D(GL_TEXTURE_2D, (GLint)i, GL_RGBA, L.w, L.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            }
            else if (s3tc)
            {
                GLenum f = img.format == DdsImage::DXT1   ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
                           : img.format == DdsImage::DXT3 ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
                                                          : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
                glCompressedTexImage2D(GL_TEXTURE_2D, (GLint)i, f, L.w, L.h, 0, (GLsizei)L.size, L.data);
            }
            else
            {
                rgba.resize((size_t)L.w * L.h * 4);
                DecodeDxt(img.format, L.w, L.h, L.data, rgba.data());
                glTexImage2D(GL_TEXTURE_2D, (GLint)i, GL_RGBA, L.w, L.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            }
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)img.levels.size() - 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, img.levels.size() > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        const Texture *r = tex.get();
        mTextures[key] = std::move(tex);
        return r;
    }

    const GpuModel *ModelCache::Get(const std::string &path)
    {
        std::string key = Vfs::Normalize(path);
        auto it = mModels.find(key);
        if (it != mModels.end())
            return it->second.get();

        std::vector<uint8_t> buf;
        MmoModel mmo;
        std::string err;
        if (!GetVfs().Read(key, buf) || !mmo.Parse(buf.data(), buf.size(), &err))
        {
            LogWarn("model not loaded: %s %s", key.c_str(), err.c_str());
            mModels[key] = nullptr;
            return nullptr;
        }
        auto gm = std::make_unique<GpuModel>();
        for (int k = 0; k < 3; ++k)
        {
            gm->bmin[k] = mmo.bmin[k];
            gm->bmax[k] = mmo.bmax[k];
        }

        // Interleave all layers into one VBO; indices sorted by material per layer.
        std::vector<MmoVertex> verts;
        std::vector<uint32_t> idx;
        for (auto &L : mmo.layers)
        {
            GpuLayer gl;
            gl.name = L.name;
            uint32_t base = (uint32_t)verts.size();
            verts.insert(verts.end(), L.verts.begin(), L.verts.end());
            std::vector<const MmoFace *> faces;
            for (auto &f : L.faces)
                faces.push_back(&f);
            std::stable_sort(faces.begin(), faces.end(), [](auto *a, auto *b)
                             { return a->material < b->material; });
            for (size_t i = 0; i < faces.size();)
            {
                uint32_t mat = faces[i]->material;
                DrawBatch b;
                b.firstIndex = (uint32_t)idx.size();
                for (; i < faces.size() && faces[i]->material == mat; ++i)
                    for (int k = 0; k < 3; ++k)
                        idx.push_back(base + faces[i]->idx[k]);
                b.indexCount = (uint32_t)idx.size() - b.firstIndex;
                if (mat < mmo.materials.size())
                {
                    const auto &m = mmo.materials[mat];
                    b.texture = mTex.Get(m.texture);
                    b.color[0] = m.diffuse[0];
                    b.color[1] = m.diffuse[1];
                    b.color[2] = m.diffuse[2];
                }
                else
                {
                    b.texture = mTex.White();
                }
                gl.batches.push_back(b);
            }
            gm->layers.push_back(std::move(gl));
        }
        glGenVertexArrays(1, &gm->vao);
        glBindVertexArray(gm->vao);
        glGenBuffers(1, &gm->vbo);
        glBindBuffer(GL_ARRAY_BUFFER, gm->vbo);
        glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(MmoVertex), verts.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &gm->ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm->ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MmoVertex), (void *)offsetof(MmoVertex, pos));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MmoVertex), (void *)offsetof(MmoVertex, normal));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(MmoVertex), (void *)offsetof(MmoVertex, uv));
        glBindVertexArray(0);
        const GpuModel *r = gm.get();
        mModels[key] = std::move(gm);
        return r;
    }

} // namespace gl

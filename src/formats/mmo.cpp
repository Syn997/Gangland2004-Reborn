#include "formats/mmo.h"
#include <cmath>
#include <cstring>

namespace gl
{

    namespace
    {
        struct Reader
        {
            const uint8_t *p;
            const uint8_t *end;
            bool ok = true;
            bool Need(size_t n)
            {
                if ((size_t)(end - p) < n)
                    ok = false;
                return ok;
            }
            uint32_t U32()
            {
                if (!Need(4))
                    return 0;
                uint32_t v;
                memcpy(&v, p, 4);
                p += 4;
                return v;
            }
            uint16_t U16()
            {
                if (!Need(2))
                    return 0;
                uint16_t v;
                memcpy(&v, p, 2);
                p += 2;
                return v;
            }
            uint8_t U8()
            {
                if (!Need(1))
                    return 0;
                return *p++;
            }
            float F32()
            {
                if (!Need(4))
                    return 0;
                float v;
                memcpy(&v, p, 4);
                p += 4;
                return v;
            }
            std::string Str()
            {
                const uint8_t *s = p;
                while (p < end && *p)
                    ++p;
                if (p >= end)
                {
                    ok = false;
                    return {};
                }
                std::string r((const char *)s, p - s);
                ++p;
                return r;
            }
        };
    }

    bool MmoLayerIsHelper(const std::string &n)
    {
        static const char *helpers[] = {"collision", "path", "shadow", "physics", "height", "workzone",
                                        "helper", "editor", "fow", "door", "entrance", "pickup", "walk", "seek", "window pos"};
        for (auto *h : helpers)
            if (n.find(h) != std::string::npos)
                return true;
        return false;
    }

    bool MmoModel::Parse(const uint8_t *data, size_t size, std::string *err)
    {
        Reader r{data, data + size};
        if (size < 8 || memcmp(data, "MMO1", 4) != 0)
        {
            if (err)
                *err = "not an MMO1 file";
            return false;
        }
        r.p += 4;
        uint32_t nmat = r.U32();
        if (nmat > 4096)
        {
            if (err)
                *err = "bad material count";
            return false;
        }
        materials.resize(nmat);
        for (auto &m : materials)
        {
            m.name = r.Str();
            for (float &f : m.diffuse)
                f = r.F32();
            m.alpha = r.F32();
            for (float &f : m.extra)
                f = r.F32();
            m.texture = r.Str();
        }
        uint8_t nlayers = r.U8();
        layers.resize(nlayers);
        bool first = true;
        for (auto &L : layers)
        {
            L.name = r.Str();
            uint32_t nv = r.U32();
            if (!r.ok || !r.Need((size_t)nv * 20))
                break;
            L.verts.resize(nv);
            for (auto &v : L.verts)
            {
                v.pos[0] = r.F32();
                v.pos[1] = r.F32();
                v.pos[2] = r.F32();
                v.uv[0] = r.F32();
                v.uv[1] = r.F32();
                v.normal[0] = v.normal[1] = v.normal[2] = 0.f;
                for (int k = 0; k < 3; ++k)
                {
                    if (first)
                    {
                        bmin[k] = bmax[k] = v.pos[k];
                    }
                    bmin[k] = std::fmin(bmin[k], v.pos[k]);
                    bmax[k] = std::fmax(bmax[k], v.pos[k]);
                }
                first = false;
            }
            uint32_t nf = r.U32();
            if (!r.ok || !r.Need((size_t)nf * 10))
                break;
            L.faces.resize(nf);
            for (auto &f : L.faces)
            {
                f.material = r.U32();
                for (auto &i : f.idx)
                    i = r.U16();
            }
            // Normals: sum of (unnormalised) face normals, then normalise - same as the original loader.
            for (auto &f : L.faces)
            {
                if (f.idx[0] >= nv || f.idx[1] >= nv || f.idx[2] >= nv)
                    continue;
                const float *a = L.verts[f.idx[0]].pos;
                const float *b = L.verts[f.idx[1]].pos;
                const float *c = L.verts[f.idx[2]].pos;
                float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
                float w[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
                float n[3] = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
                for (int k = 0; k < 3; ++k)
                    for (int j = 0; j < 3; ++j)
                        L.verts[f.idx[k]].normal[j] += n[j];
            }
            for (auto &v : L.verts)
            {
                float l = std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] + v.normal[2] * v.normal[2]);
                if (l > 1e-12f)
                    for (float &x : v.normal)
                        x /= l;
                else
                {
                    v.normal[0] = 0;
                    v.normal[1] = 1;
                    v.normal[2] = 0;
                }
            }
        }
        if (!r.ok)
        {
            if (err)
                *err = "truncated MMO file";
            return false;
        }
        return true;
    }

    const MmoLayer *MmoModel::FindLayer(const std::string &name) const
    {
        for (auto &l : layers)
            if (l.name == name)
                return &l;
        return nullptr;
    }

} // namespace gl

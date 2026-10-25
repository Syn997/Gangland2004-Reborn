#include "game/characters.h"
#include "core/ini.h"
#include "core/log.h"
#include "core/vfs.h"
#include "formats/mmo.h"
#include "formats/vta.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace gl
{

    CharacterLibrary &GetCharacters()
    {
        static CharacterLibrary c;
        return c;
    }

    bool CharacterLibrary::Init()
    {
        Ini ini;
        if (!ini.Load("data/characters/characters.ini"))
            return false;
        for (auto &s : ini.Sections())
        {
            if (s.name.empty())
                continue;
            std::string path = Ini::Get(s, "path");
            if (path.empty())
                continue;
            std::string id = s.name;
            for (auto &c : id)
                c = (char)std::toupper((unsigned char)c);
            mIndex[id] = {Ini::Get(s, "name", s.name), Vfs::Normalize(path)};
        }
        // generic townsfolk live outside characters.ini
        for (auto *g : {"civilian_female", "civilian_male", "cop", "hoodlum", "hoodlum_leader", "newspaper_boy",
                        "construction_worker", "fbi_agent", "mayor", "heavy_store_manager"})
        {
            std::string id = g;
            for (auto &c : id)
                c = (char)std::toupper((unsigned char)c);
            if (!mIndex.count(id))
                mIndex[id] = {g, std::string("data/characters/general/") + g + "/"};
        }
        LogInfo("Characters: %zu types indexed", mIndex.size());
        return true;
    }

    std::vector<std::string> CharacterLibrary::Ids() const
    {
        std::vector<std::string> r;
        for (auto &kv : mIndex)
            r.push_back(kv.first);
        return r;
    }

    CharacterType *CharacterLibrary::Get(const std::string &idIn)
    {
        std::string id = idIn;
        for (auto &c : id)
            c = (char)std::toupper((unsigned char)c);
        auto it = mTypes.find(id);
        if (it != mTypes.end())
            return it->second.get();
        auto idx = mIndex.find(id);
        std::unique_ptr<CharacterType> t;
        if (idx != mIndex.end())
        {
            t = std::make_unique<CharacterType>();
            if (!t->Load(id, idx->second.first, idx->second.second))
            {
                LogWarn("character %s failed to load", id.c_str());
                t.reset();
            }
        }
        else
            LogWarn("unknown character type %s", id.c_str());
        CharacterType *r = t.get();
        mTypes[id] = std::move(t);
        return r;
    }

    const CharAnimState *CharacterType::State(const std::string &s) const
    {
        std::string k = ToLower(s);
        auto it = states.find(k);
        if (it != states.end())
            return &it->second;
        for (const char *fb : {"idle", "walk"})
        {
            auto f = states.find(fb);
            if (f != states.end())
                return &f->second;
        }
        return states.empty() ? nullptr : &states.begin()->second;
    }

    std::string CharacterType::SkinTexture(int m, int variant, bool poor) const
    {
        if (m < 0 || m >= (int)materialTextures.size())
            return "";
        std::string t = materialTextures[m];
        if (t.empty())
            return t;
        size_t dot = t.find_last_of('.');
        std::string stem = dot == std::string::npos ? t : t.substr(0, dot);
        // skin variants: "<name>_.tga" -> "<name>_00_.tga" / "<name>_poor_00_.tga"
        if (!stem.empty() && stem.back() == '_')
        {
            std::string base = stem.substr(0, stem.size() - 1);
            int n = poor ? numPoorTextures : numTextures;
            std::string pre = poor ? base + "_poor" : base;
            if (variant >= 0 && n > 0)
            {
                char buf[16];
                snprintf(buf, sizeof(buf), "_%02d_", variant % n);
                std::string cand = pre + buf + ".dds";
                if (GetVfs().Exists(cand))
                    return cand;
            }
            if (poor && GetVfs().Exists(pre + "_.dds"))
                return pre + "_.dds";
        }
        return t;
    }

    bool CharacterType::Load(const std::string &idIn, const std::string &nameIn, const std::string &dirIn)
    {
        id = idIn;
        name = nameIn;
        dir = dirIn;
        Ini ini;
        if (!ini.Load(dir + "character.ini"))
        {
            LogWarn("no character.ini in %s", dir.c_str());
            return false;
        }
        std::string objFile = ini.Get("general", "objectfile");
        std::string cloneFile = ini.Get("general", "explodefile");
        std::string animPath = ini.Get("general", "animpath");
        numTextures = ini.GetInt("general", "numtextures", 1);
        numPoorTextures = ini.GetInt("general", "numpoortextures", 0);
        if (cloneFile.empty() || !GetVfs().Exists(cloneFile))
        {
            std::string c = objFile;
            size_t dot = c.find_last_of('.');
            if (dot != std::string::npos)
                c = c.substr(0, dot) + ".mmc";
            cloneFile = c;
        }
        std::vector<uint8_t> buf;
        MmoModel mmo;
        if (!GetVfs().Read(objFile, buf) || !mmo.Parse(buf.data(), buf.size()) || mmo.layers.empty())
        {
            LogWarn("character model %s", objFile.c_str());
            return false;
        }
        CloneMap clones;
        if (!GetVfs().Read(cloneFile, buf) || !clones.Parse(buf.data(), buf.size()))
        {
            LogWarn("clone file %s", cloneFile.c_str());
            return false;
        }
        const MmoLayer &L = mmo.layers[0];
        vertexCount = L.verts.size();
        if (clones.ExpandedCount() != vertexCount)
        {
            LogWarn("clone/vertex mismatch for %s", id.c_str());
            return false;
        }
        height = mmo.bmax[1];

        for (auto &m : mmo.materials)
        {
            materialTextures.push_back(m.texture);
            std::string n = ToLower(m.name);
            materialHidden.push_back(m.texture.empty() || n.find("socket") != std::string::npos);
        }
        // indices sorted by material
        std::vector<const MmoFace *> faces;
        for (auto &f : L.faces)
            faces.push_back(&f);
        std::stable_sort(faces.begin(), faces.end(), [](auto *a, auto *b)
                         { return a->material < b->material; });
        std::vector<uint32_t> idx;
        for (size_t i = 0; i < faces.size();)
        {
            uint32_t m = faces[i]->material;
            CharBatch b{(uint32_t)idx.size(), 0, (int)m};
            for (; i < faces.size() && faces[i]->material == m; ++i)
                for (int k = 0; k < 3; ++k)
                    idx.push_back(faces[i]->idx[k]);
            b.count = (uint32_t)idx.size() - b.first;
            batches.push_back(b);
        }
        std::vector<float> uv(vertexCount * 2);
        for (size_t i = 0; i < vertexCount; ++i)
        {
            uv[i * 2] = L.verts[i].uv[0];
            uv[i * 2 + 1] = L.verts[i].uv[1];
        }
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenBuffers(1, &uvVbo);
        glBindBuffer(GL_ARRAY_BUFFER, uvVbo);
        glBufferData(GL_ARRAY_BUFFER, uv.size() * 4, uv.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8, (void *)0);
        glGenBuffers(1, &ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
        glBindVertexArray(0);

        // animation states
        for (auto &s : ini.Sections())
        {
            if (s.name.empty() || s.name == "general")
                continue;
            std::string file = Ini::Get(s, "file");
            if (file.empty())
                continue;
            std::string path = file.find('/') != std::string::npos ? file : animPath + file;
            CharAnimState st;
            st.name = s.name;
            st.file = path;
            st.fps = Ini::GetFloat(s, "fps", 25.f);
            st.startFrame = Ini::GetInt(s, "startframe", 0);
            st.looping = Ini::GetInt(s, "looping", 1) != 0;
            // states that share a file share the GPU data
            for (auto &kv : states)
                if (kv.second.file == path)
                {
                    st.vbo = kv.second.vbo;
                    st.times = kv.second.times;
                    st.numbers = kv.second.numbers;
                }
            if (!st.vbo)
            {
                VtaAnim anim;
                if (!GetVfs().Read(path, buf) || !anim.Parse(buf.data(), buf.size()))
                    continue;
                std::vector<float> data;
                data.reserve(anim.frames.size() * vertexCount * 6);
                std::vector<float> pos(vertexCount * 3), nrm(vertexCount * 3);
                bool ok = true;
                for (auto &f : anim.frames)
                {
                    if (f.pos.size() != clones.counts.size() * 3)
                    {
                        ok = false;
                        break;
                    }
                    size_t v = 0;
                    for (size_t u = 0; u < clones.counts.size(); ++u)
                        for (int c = 0; c < clones.counts[u]; ++c, ++v)
                            for (int k = 0; k < 3; ++k)
                                pos[v * 3 + k] = f.pos[u * 3 + k];
                    std::fill(nrm.begin(), nrm.end(), 0.f);
                    for (auto &fc : L.faces)
                    {
                        const float *a = &pos[fc.idx[0] * 3];
                        const float *b = &pos[fc.idx[1] * 3];
                        const float *c = &pos[fc.idx[2] * 3];
                        float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
                        float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                        for (int k = 0; k < 3; ++k)
                            for (int j = 0; j < 3; ++j)
                                nrm[fc.idx[k] * 3 + j] += n[j];
                    }
                    // clones share smoothed normals (same as the original loader)
                    size_t base = 0;
                    for (auto cnt : clones.counts)
                    {
                        float s[3] = {0, 0, 0};
                        for (int c = 0; c < cnt; ++c)
                            for (int j = 0; j < 3; ++j)
                                s[j] += nrm[(base + c) * 3 + j];
                        float l = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
                        if (l > 1e-12f)
                            for (float &x : s)
                                x /= l;
                        for (int c = 0; c < cnt; ++c)
                            for (int j = 0; j < 3; ++j)
                                nrm[(base + c) * 3 + j] = s[j];
                        base += cnt;
                    }
                    for (size_t i = 0; i < vertexCount; ++i)
                    {
                        data.insert(data.end(), &pos[i * 3], &pos[i * 3] + 3);
                        data.insert(data.end(), &nrm[i * 3], &nrm[i * 3] + 3);
                    }
                    st.times.push_back(f.time);
                    st.numbers.push_back((int)f.number);
                }
                if (!ok)
                {
                    LogWarn("animation %s does not match %s", path.c_str(), id.c_str());
                    continue;
                }
                glGenBuffers(1, &st.vbo);
                glBindBuffer(GL_ARRAY_BUFFER, st.vbo);
                glBufferData(GL_ARRAY_BUFFER, data.size() * 4, data.data(), GL_STATIC_DRAW);
            }
            states[s.name] = st;
        }
        LogInfo("Character %s: %zu vertices, %zu animation states", id.c_str(), vertexCount, states.size());
        return !states.empty();
    }

} // namespace gl

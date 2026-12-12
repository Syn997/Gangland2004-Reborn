// SPDX-License-Identifier: GPL-3.0-or-later
// game/characters/character_skin.cpp - see character_skin.h
#include "game/characters/character_skin.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "game/characters/character_library.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>

namespace reborn {

namespace {

/// Bump when the decomposition or the file changes: every cached skin is computed again.
constexpr uint32_t kSkinFileVersion = 1;
const char kSkinMagic[4] = {'R', 'S', 'K', 'N'};

std::string gCacheFolder;

uint64_t Fnv(uint64_t hash, const void* data, size_t size) {
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ p[i]) * 1099511628211ull;
    return hash;
}

uint64_t FnvString(uint64_t hash, const std::string& s) {
    return Fnv(Fnv(hash, s.data(), s.size()), "\0", 1);
}

}  // namespace

// ------------------------------------------------------------------------------------------- source

size_t CharacterSkinSource::FrameCount() const {
    size_t n = 0;
    for (const Clip& c : clips) n += c.vta.frames.size();
    return n;
}

std::vector<const float*> CharacterSkinSource::Frames() const {
    std::vector<const float*> frames;
    for (const Clip& c : clips)
        for (const VtaFrame& f : c.vta.frames) frames.push_back(f.positions.data());
    return frames;
}

bool LoadCharacterSkinSource(const std::string& idIn, CharacterSkinSource& out) {
    out = CharacterSkinSource();
    out.id = ToUpper(idIn);
    std::string name;
    if (!GetCharacters().Init() || !GetCharacters().Find(out.id, name, out.directory)) return false;
    IniFile ini;
    if (!ini.Load(out.directory + "character.ini")) return false;
    out.objectFile = ini.Get("general", "objectfile");
    out.cloneFile = ini.Get("general", "explodefile");
    out.shadowFile = ini.Get("general", "shadowfile");
    out.animPath = ini.Get("general", "animpath");
    if (out.cloneFile.empty() || !GetVfs().Exists(out.cloneFile)) {   // as CharacterType::Load
        const size_t dot = out.objectFile.find_last_of('.');
        out.cloneFile = (dot == std::string::npos ? out.objectFile : out.objectFile.substr(0, dot)) + ".mmc";
    }
    std::vector<uint8_t> bytes;
    if (!GetVfs().Read(out.objectFile, bytes) || !out.model.Parse(bytes.data(), bytes.size()) || out.model.layers.empty())
        return false;
    uint64_t hash = Fnv(14695981039346656037ull, &kSkinFileVersion, sizeof(kSkinFileVersion));
    hash = Fnv(hash, bytes.data(), bytes.size());
    if (!GetVfs().Read(out.cloneFile, bytes) || !out.clones.Parse(bytes.data(), bytes.size())) return false;
    hash = Fnv(hash, bytes.data(), bytes.size());
    const MmoLayer& rest = out.model.layers[0];
    if (out.clones.ExpandedCount() != rest.vertices.size()) return false;

    const size_t positions = out.clones.counts.size();
    out.rest.reserve(positions * 3);
    uint32_t vertex = 0;
    for (size_t p = 0; p < positions; ++p) {
        out.firstVertex.push_back(vertex);
        out.rest.insert(out.rest.end(), rest.vertices[vertex].pos, rest.vertices[vertex].pos + 3);
        for (int c = 0; c < out.clones.counts[p]; ++c, ++vertex) out.positionOfVertex.push_back((uint32_t)p);
    }

    // the hand sockets (as CharacterType::FindSockets: the first two triangles of a "socket" material)
    for (const MmoFace& face : rest.faces) {
        if (out.sockets.size() == 2) break;
        if (face.material >= out.model.materials.size() ||
            ToLower(out.model.materials[face.material].name).find("socket") == std::string::npos)
            continue;
        std::vector<uint32_t> group;
        float x = 0;
        for (uint16_t index : face.index) {
            group.push_back(out.positionOfVertex[index]);
            x += rest.vertices[index].pos[0];
        }
        out.sockets.push_back(group);
        out.socketRight.push_back(x > 0);
    }

    // every clip of the character.ini, once per file
    for (const IniFile::Section& s : ini.Sections()) {
        if (s.name.empty() || s.name == "general") continue;
        std::string file = s.Get("file");
        if (file.empty()) continue;
        file = file.find('/') != std::string::npos ? file : out.animPath + file;
        auto known = std::find_if(out.clips.begin(), out.clips.end(), [&](const CharacterSkinSource::Clip& c) { return c.file == file; });
        if (known != out.clips.end()) {
            known->states.push_back(s.name);
            known->stateFps.push_back(s.GetFloat("fps", 25.f));
            continue;
        }
        if (std::find_if(out.mismatched.begin(), out.mismatched.end(),
                         [&](const std::string& m) { return m.compare(0, file.size(), file) == 0; }) != out.mismatched.end())
            continue;
        CharacterSkinSource::Clip clip;
        clip.file = file;
        clip.states.push_back(s.name);
        clip.fps = s.GetFloat("fps", 25.f);
        clip.stateFps.push_back(clip.fps);
        if (!GetVfs().Read(file, bytes) || !clip.vta.Parse(bytes.data(), bytes.size())) continue;
        bool fits = true;
        size_t count = 0;
        for (const VtaFrame& f : clip.vta.frames)
            if (f.positions.size() != positions * 3) fits = false, count = f.positions.size() / 3;
        if (!fits) {
            out.mismatched.push_back(file + " (" + std::to_string(count) + " positions, the clone map " +
                                     std::to_string(positions) + ")");
            continue;
        }
        hash = FnvString(hash, file);
        const uint64_t size = bytes.size();
        hash = Fnv(hash, &size, sizeof(size));
        hash = Fnv(hash, bytes.data(), std::min<size_t>(bytes.size(), 4096));
        clip.firstFrame = out.FrameCount();
        out.clips.push_back(std::move(clip));
    }
    out.hash = hash;
    return true;
}

// ------------------------------------------------------------------------------------------- skin

const CharacterSkin::ClipRange* CharacterSkin::Clip(const std::string& file) const {
    for (const ClipRange& c : clips)
        if (c.file == file) return &c;
    return nullptr;
}

float SocketStretch(const CharacterSkinSource& source, size_t socket) {
    const std::vector<uint32_t>& g = source.sockets[socket];
    auto distance = [](const float* a, const float* b) {
        return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    };
    float stretch = 0;
    for (const CharacterSkinSource::Clip& c : source.clips)
        for (const VtaFrame& f : c.vta.frames)
            for (size_t e = 0; e < 3; ++e) {
                const uint32_t a = g[e], b = g[(e + 1) % 3];
                stretch = std::max(stretch, std::fabs(distance(&f.positions[a * 3], &f.positions[b * 3]) -
                                                      distance(&source.rest[a * 3], &source.rest[b * 3])));
            }
    return stretch;
}

bool ComputeCharacterSkin(const CharacterSkinSource& source, CharacterSkin& out) {
    out = CharacterSkin();
    const std::vector<const float*> frames = source.Frames();
    if (frames.empty()) return false;
    // a socket triangle that keeps its shape gets a rigid bone of its own (hand_r / hand_l); some do not (LAWYER's
    // stretch by up to 66 mm): those are skinned like every other position, so the weapon moves as in the original
    SkinOptions options;
    std::vector<int> socketGroup(source.sockets.size(), -1);
    for (size_t k = 0; k < source.sockets.size(); ++k)
        if (SocketStretch(source, k) <= kRigidSocket) {
            socketGroup[k] = (int)options.rigidGroups.size();
            options.rigidGroups.push_back(source.sockets[k]);
        }
    const auto start = std::chrono::steady_clock::now();
    if (!DecomposeSkin(source.rest.data(), source.Positions(), frames, options, out.skin)) return false;
    out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    for (const CharacterSkinSource::Clip& c : source.clips)
        out.clips.push_back({c.file, (uint32_t)c.firstFrame, (uint32_t)c.vta.frames.size()});
    // each socket's bone: its own, or the one its corner follows most
    for (size_t k = 0; k < source.sockets.size(); ++k) {
        int bone = socketGroup[k] >= 0 ? out.skin.groupBone[(size_t)socketGroup[k]] : 0;
        if (socketGroup[k] < 0) {
            const uint32_t corner = source.sockets[k][0];
            float best = -1;
            for (int i = 0; i < 4; ++i)
                if (out.skin.boneWeight[corner * 4 + (size_t)i] > best)
                    best = out.skin.boneWeight[corner * 4 + (size_t)i], bone = out.skin.boneIndex[corner * 4 + (size_t)i];
        }
        out.sockets.push_back({bone, source.socketRight[k], socketGroup[k] >= 0});
    }
    return true;
}

void SetCharacterSkinCacheFolder(const std::string& folder) {
    gCacheFolder = folder;
}

namespace {

struct Writer {
    std::vector<uint8_t> bytes;
    template <class T>
    void Put(const T& v) {
        const uint8_t* p = (const uint8_t*)&v;
        bytes.insert(bytes.end(), p, p + sizeof(T));
    }
    void PutArray(const void* data, size_t size) {
        const uint8_t* p = (const uint8_t*)data;
        bytes.insert(bytes.end(), p, p + size);
    }
};

struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    bool ok = true;
    template <class T>
    T Get() {
        T v{};
        GetArray(&v, sizeof(T));
        return v;
    }
    void GetArray(void* data, size_t size) {
        if ((size_t)(end - p) < size) {
            ok = false;
            std::memset(data, 0, size);
            return;
        }
        std::memcpy(data, p, size);
        p += size;
    }
};

std::filesystem::path SkinPath(const std::string& id) {
    return std::filesystem::u8path(gCacheFolder) / (ToUpper(id) + ".skin");
}

void SaveSkin(const std::string& id, uint64_t hash, const CharacterSkin& skin) {
    if (gCacheFolder.empty()) return;
    const RecoveredSkin& s = skin.skin;
    const size_t positions = s.rest.size() / 3, bones = s.bones.size(), frames = bones ? s.poses.size() / bones : 0;
    Writer w;
    w.PutArray(kSkinMagic, 4);
    w.Put(kSkinFileVersion);
    w.Put(hash);
    w.Put((uint32_t)positions);
    w.Put((uint32_t)bones);
    w.Put((uint32_t)frames);
    w.Put((uint32_t)skin.clips.size());
    w.Put((uint32_t)s.groupBone.size());
    w.Put(s.rmsError);
    w.Put(s.maxError);
    w.Put((uint32_t)s.worstPosition);
    for (const SkinBone& b : s.bones) {
        w.Put((int32_t)b.parent);
        w.PutArray(b.restPosition, sizeof(b.restPosition));
    }
    w.PutArray(s.boneIndex.data(), s.boneIndex.size());
    w.PutArray(s.boneWeight.data(), s.boneWeight.size() * sizeof(float));
    for (int g : s.groupBone) w.Put((int32_t)g);
    w.Put((uint32_t)skin.sockets.size());
    for (const CharacterSkin::Socket& socket : skin.sockets) {
        w.Put((int32_t)socket.bone);
        w.Put((uint8_t)((socket.right ? 1 : 0) | (socket.rigid ? 2 : 0)));
    }
    for (const CharacterSkin::ClipRange& c : skin.clips) {
        w.Put((uint32_t)c.file.size());
        w.PutArray(c.file.data(), c.file.size());
        w.Put(c.firstFrame);
        w.Put(c.frames);
    }
    w.PutArray(s.poses.data(), s.poses.size() * sizeof(SkinPose));
    w.PutArray(s.positionRms.data(), positions * sizeof(float));
    w.PutArray(s.positionMax.data(), positions * sizeof(float));
    w.PutArray(s.rest.data(), s.rest.size() * sizeof(float));

    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(gCacheFolder), ec);
    const std::filesystem::path path = SkinPath(id), temporary = path.u8string() + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file || !file.write((const char*)w.bytes.data(), (std::streamsize)w.bytes.size())) {
            LogWarn("skin cache: cannot write %s", temporary.u8string().c_str());
            return;
        }
    }
    std::filesystem::rename(temporary, path, ec);
    if (ec) LogWarn("skin cache: cannot write %s", path.u8string().c_str());
}

bool LoadSkin(const std::string& id, uint64_t hash, CharacterSkin& skin) {
    if (gCacheFolder.empty()) return false;
    std::ifstream file(SkinPath(id), std::ios::binary);
    if (!file) return false;
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Reader r{bytes.data(), bytes.data() + bytes.size()};
    char magic[4];
    r.GetArray(magic, 4);
    if (!r.ok || std::memcmp(magic, kSkinMagic, 4) != 0 || r.Get<uint32_t>() != kSkinFileVersion || r.Get<uint64_t>() != hash)
        return false;
    const uint32_t positions = r.Get<uint32_t>(), bones = r.Get<uint32_t>(), frames = r.Get<uint32_t>();
    const uint32_t clips = r.Get<uint32_t>(), groups = r.Get<uint32_t>();
    if (!r.ok || bones == 0 || bones > 255 || positions > 100000 || frames > 1000000 || clips > 10000 || groups > 16) return false;
    if ((uint64_t)frames * bones * sizeof(SkinPose) > bytes.size()) return false;
    RecoveredSkin& s = skin.skin;
    s.rmsError = r.Get<float>();
    s.maxError = r.Get<float>();
    s.worstPosition = r.Get<uint32_t>();
    s.bones.resize(bones);
    for (SkinBone& b : s.bones) {
        b.parent = r.Get<int32_t>();
        r.GetArray(b.restPosition, sizeof(b.restPosition));
        if (b.parent >= (int)bones) return false;
    }
    s.boneIndex.resize((size_t)positions * 4);
    r.GetArray(s.boneIndex.data(), s.boneIndex.size());
    for (uint8_t index : s.boneIndex)
        if (index >= bones) return false;
    s.boneWeight.resize((size_t)positions * 4);
    r.GetArray(s.boneWeight.data(), s.boneWeight.size() * sizeof(float));
    for (uint32_t g = 0; g < groups; ++g) s.groupBone.push_back(r.Get<int32_t>());
    const uint32_t sockets = r.Get<uint32_t>();
    if (sockets > 2) return false;
    for (uint32_t k = 0; k < sockets; ++k) {
        CharacterSkin::Socket socket;
        socket.bone = r.Get<int32_t>();
        const uint8_t flags = r.Get<uint8_t>();
        socket.right = (flags & 1) != 0;
        socket.rigid = (flags & 2) != 0;
        if (socket.bone < 0 || socket.bone >= (int)bones) return false;
        skin.sockets.push_back(socket);
    }
    for (uint32_t c = 0; c < clips && r.ok; ++c) {
        CharacterSkin::ClipRange range;
        const uint32_t length = r.Get<uint32_t>();
        if (length > 1024) return false;
        range.file.resize(length);
        r.GetArray(range.file.data(), length);
        range.firstFrame = r.Get<uint32_t>();
        range.frames = r.Get<uint32_t>();
        if ((uint64_t)range.firstFrame + range.frames > frames) return false;
        skin.clips.push_back(range);
    }
    s.poses.resize((size_t)frames * bones);
    r.GetArray(s.poses.data(), s.poses.size() * sizeof(SkinPose));
    s.positionRms.resize(positions);
    r.GetArray(s.positionRms.data(), positions * sizeof(float));
    s.positionMax.resize(positions);
    r.GetArray(s.positionMax.data(), positions * sizeof(float));
    s.rest.resize((size_t)positions * 3);
    r.GetArray(s.rest.data(), s.rest.size() * sizeof(float));
    return r.ok && r.p == r.end;
}

}  // namespace

const CharacterSkin* GetCharacterSkin(const std::string& idIn) {
    static std::map<std::string, std::unique_ptr<CharacterSkin>> skins;   // null entry: cannot be made
    const std::string id = ToUpper(idIn);
    auto it = skins.find(id);
    if (it != skins.end()) return it->second.get();
    std::unique_ptr<CharacterSkin> skin;
    CharacterSkinSource source;
    if (LoadCharacterSkinSource(id, source) && !source.clips.empty()) {
        skin = std::make_unique<CharacterSkin>();
        if (LoadSkin(id, source.hash, *skin)) {
            LogInfo("Skin %s: from the cache, %zu bones, error %.1f mm (worst %.1f mm)", id.c_str(), skin->skin.bones.size(),
                    skin->skin.rmsError * 1000, skin->skin.maxError * 1000);
        } else if (ComputeCharacterSkin(source, *skin)) {
            LogInfo("Skin %s: computed in %.2f s, %zu bones, error %.1f mm (worst %.1f mm)", id.c_str(), skin->seconds,
                    skin->skin.bones.size(), skin->skin.rmsError * 1000, skin->skin.maxError * 1000);
            SaveSkin(id, source.hash, *skin);
        } else {
            skin.reset();
        }
    }
    if (!skin) LogWarn("Skin %s: cannot be made (unknown type or no clips)", id.c_str());
    return skins.emplace(id, std::move(skin)).first->second.get();
}

// ------------------------------------------------------------------------------------------- the test

namespace {

/// A rough name for where on the figure a rest-pose position is (for the error table).
std::string BodyPart(const float* p, float height) {
    const float h = p[1] / std::max(0.1f, height), x = std::fabs(p[0]) / std::max(0.1f, height);
    const char* side = p[0] > 0 ? "right" : "left";
    char text[64];
    // the rest poses are T / A poses, some with the legs spread wide (feet up to 0.5 m out)
    if (h > 0.86f) std::snprintf(text, sizeof(text), "head%s", p[2] > 0.06f ? " (back: hair / hat)" : "");
    else if (h < 0.12f) std::snprintf(text, sizeof(text), "%s foot", side);
    else if (h < 0.30f) std::snprintf(text, sizeof(text), "%s%s", side, x < 0.04f ? " hem between the legs" : " lower leg");
    else if (x > 0.17f && h > 0.45f) std::snprintf(text, sizeof(text), "%s arm / hand", side);
    else if (h > 0.55f) std::snprintf(text, sizeof(text), "%s", p[2] > 0.08f ? "upper back" : "chest / shoulders");
    else std::snprintf(text, sizeof(text), "%s", p[2] > 0.06f ? "coat tail / back of the hips" : x > 0.12f ? "thigh / coat side" : "hips / coat front");
    return text;
}

}  // namespace

int SkeletonTest(const std::string& type) {
    if (!GetCharacters().Init()) {
        LogError("skeleton test: no character index");
        return 1;
    }
    const std::vector<std::string> ids = type.empty() ? GetCharacters().Ids() : std::vector<std::string>{ToUpper(type)};
    LogInfo("skeleton test: %zu types", ids.size());
    LogInfo("%-22s %5s %5s %5s %5s | %5s %7s %7s %7s %6s | %s", "type", "pos", "clips", "frms", "bad", "bones", "rms mm",
            "95% mm", "max mm", "sec", "worst position");
    int failed = 0, done = 0;
    double totalSeconds = 0;
    struct Row {
        std::string id, part;
        float rms, max;
    };
    std::vector<Row> rows;
    for (const std::string& id : ids) {
        CharacterSkinSource source;
        if (!LoadCharacterSkinSource(id, source)) {
            LogWarn("%-22s cannot be read", id.c_str());
            ++failed;
            continue;
        }
        for (const std::string& m : source.mismatched) LogInfo("  %s: clip does not match: %s", id.c_str(), m.c_str());
        CharacterSkin skin;
        if (!ComputeCharacterSkin(source, skin)) {
            LogWarn("%-22s no clips", id.c_str());
            ++failed;
            continue;
        }
        SaveSkin(id, source.hash, skin);
        const RecoveredSkin& s = skin.skin;
        std::vector<float> maxima = s.positionMax;
        std::sort(maxima.begin(), maxima.end());
        const float p95 = maxima.empty() ? 0.f : maxima[std::min(maxima.size() - 1, maxima.size() * 95 / 100)];
        const float height = source.model.boundsMax[1];
        const std::string part = BodyPart(&source.rest[s.worstPosition * 3], height);
        const bool pass = s.rmsError <= 0.005f && s.maxError <= 0.030f;
        if (!pass) ++failed;
        ++done;
        totalSeconds += skin.seconds;
        LogInfo("%-22s %5zu %5zu %5zu %5zu | %5zu %7.2f %7.2f %7.2f %6.2f | %s (%.2f %.2f %.2f)%s", id.c_str(), source.Positions(),
                source.clips.size(), source.FrameCount(), source.mismatched.size(), s.bones.size(), s.rmsError * 1000, p95 * 1000,
                s.maxError * 1000, skin.seconds, part.c_str(), source.rest[s.worstPosition * 3], source.rest[s.worstPosition * 3 + 1],
                source.rest[s.worstPosition * 3 + 2], pass ? "" : "  FAILS");
        rows.push_back({id, part, s.rmsError, s.maxError});
        {   // rest positions the animations' rig had elsewhere
            size_t moved = 0;
            float most = 0;
            for (size_t i = 0; i < source.Positions(); ++i) {
                const float* a = &source.rest[i * 3];
                const float* b = &s.rest[i * 3];
                const float d = std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
                if (d > 0.01f) ++moved;
                most = std::max(most, d);
            }
            LogInfo("  rest pose: %zu positions moved by more than 1 cm to fit the rig (the most %.1f mm)", moved, most * 1000);
        }
        // the clips with the largest errors
        {
            std::vector<float> skinned(source.rest.size());
            for (const CharacterSkinSource::Clip& c : source.clips) {
                double sum = 0, worst = 0;
                size_t worstFrame = 0, worstPos = 0;
                for (size_t f = 0; f < c.vta.frames.size(); ++f) {
                    ApplySkin(s, s.rest.data(), source.Positions(), c.firstFrame + f, skinned.data());
                    const std::vector<float>& v = c.vta.frames[f].positions;
                    for (size_t i = 0; i < source.Positions(); ++i) {
                        const double d = std::sqrt((skinned[i * 3] - v[i * 3]) * (skinned[i * 3] - v[i * 3]) +
                                                   (skinned[i * 3 + 1] - v[i * 3 + 1]) * (skinned[i * 3 + 1] - v[i * 3 + 1]) +
                                                   (skinned[i * 3 + 2] - v[i * 3 + 2]) * (skinned[i * 3 + 2] - v[i * 3 + 2]));
                        sum += d * d;
                        if (d > worst) worst = d, worstFrame = f, worstPos = i;
                    }
                }
                const double rms = std::sqrt(sum / (double)std::max<size_t>(1, c.vta.frames.size() * source.Positions()));
                if (worst > 0.030)
                    LogInfo("  clip %s (%s): rms %.2f mm, worst %.2f mm (key frame %zu of %zu, frame number %u, position %zu: %s)",
                            c.file.c_str(), c.states[0].c_str(), rms * 1000, worst * 1000, worstFrame, c.vta.frames.size(),
                            c.vta.frames[worstFrame].number, worstPos, BodyPart(&source.rest[worstPos * 3], height).c_str());
            }
        }

        // V.0: the facts around the skin
        // 1. the rest pose: the nearest key frame and where the hands are
        double nearest = 1e30;
        std::string nearestClip;
        size_t nearestFrame = 0;
        for (const CharacterSkinSource::Clip& c : source.clips)
            for (size_t f = 0; f < c.vta.frames.size(); ++f) {
                double e = 0;
                const std::vector<float>& v = c.vta.frames[f].positions;
                for (size_t k = 0; k < v.size(); ++k) e += (v[k] - source.rest[k]) * (v[k] - source.rest[k]);
                e = std::sqrt(e / (double)source.Positions());
                if (e < nearest) nearest = e, nearestClip = c.file, nearestFrame = f;
            }
        std::string hands;
        for (size_t k = 0; k < source.sockets.size(); ++k) {
            const float* p = &source.rest[source.sockets[k][0] * 3];
            char text[96];
            std::snprintf(text, sizeof(text), " %s hand at %.0f%% height, %.0f%% out", source.socketRight[k] ? "right" : "left",
                          p[1] / height * 100, std::fabs(p[0]) / height * 100);
            hands += text;
        }
        LogInfo("  rest pose: height %.2f m, nearest key frame %s #%zu (rms %.1f mm);%s", height, nearestClip.c_str(),
                nearestFrame, nearest * 1000, hands.c_str());
        // 4. the sockets: does the triangle keep its shape, and how far is it off as skinned
        for (size_t k = 0; k < source.sockets.size(); ++k) {
            float err = 0;
            for (uint32_t i : source.sockets[k]) err = std::max(err, s.positionMax[i]);
            const CharacterSkin::Socket& socket = skin.sockets[k];
            LogInfo("  socket %s: edges change by up to %.2f mm; %s bone %d, off by up to %.2f mm", socket.right ? "right" : "left",
                    SocketStretch(source, k) * 1000, socket.rigid ? "rigid on its own" : "skinned, mostly on", socket.bone, err * 1000);
        }
        // 3. what shares a rig: the model, its clone map's size and the anim path
        LogInfo("  model %s, %zu model vertices, anim path %s, shadow model %s", source.objectFile.c_str(),
                source.model.layers[0].vertices.size(), source.animPath.c_str(),
                source.shadowFile.empty() ? "(none)" : source.shadowFile.c_str());
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.max > b.max; });
    LogInfo("skeleton test: %d types decomposed in %.1f s, %d outside rms <= 5 mm / worst <= 30 mm", done, totalSeconds, failed);
    for (size_t k = 0; k < std::min<size_t>(10, rows.size()); ++k)
        LogInfo("  worst %2zu: %-22s rms %5.2f mm, worst %6.2f mm at %s", k + 1, rows[k].id.c_str(), rows[k].rms * 1000,
                rows[k].max * 1000, rows[k].part.c_str());
    return failed == 0 ? 0 : 2;
}

}  // namespace reborn

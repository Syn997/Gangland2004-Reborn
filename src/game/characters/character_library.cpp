// SPDX-License-Identifier: GPL-3.0-or-later
// game/characters/character_library.cpp - see character_library.h
#include "game/characters/character_library.h"

#include "game/characters/character_skin.h"
#include "game/characters/character_smooth.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "formats/vta_animation.h"
#include "render/gpu.h"
#include "render/assets/texture_cache.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace reborn {

namespace {

const char* const kCharacterIndex = "data/characters/characters.ini";
const char* const kGenericCharacterDir = "data/characters/general/";

/// Townsfolk that are not listed in characters.ini.
const char* const kGenericCharacters[] = {"civilian_female", "civilian_male", "cop", "hoodlum", "hoodlum_leader",
                                          "newspaper_boy", "construction_worker", "fbi_agent", "mayor",
                                          "heavy_store_manager"};

/// GPU data of one .vta file, shared by every state that plays it.
struct UploadedClip {
    std::vector<float> data;          // frames x vertices x {position, normal}, until appended to the type's buffer
    uint32_t firstFrame = 0;          // its first key frame in the type's buffer (MorphMesh::frameBuffer)
    std::vector<float> keyTimes;
    uint32_t lastFrameNumber = 1;
    std::shared_ptr<std::vector<Vec3>> socketFrames;   // see CharacterAnimation::socketFrames
    float groundMetresPerFrame = 0;                     // see CharacterAnimation::groundSpeed
};

/// How far the planted feet move per frame number (milestone G.2): the soles are the vertices that come
/// within 1.5 cm of the lowest point of the clip; between two key frames where a foot's sole is on the
/// ground (within 2.5 cm of that frame's lowest point) in both, it slides backwards (+Z, characters face
/// -Z) by as much as the body moves forwards. 0 when fewer than 3 such steps are found (no walk cycle).
float GroundMetresPerFrame(const VtaAnimation& vta) {
    if (vta.frames.size() < 3) return 0;
    const size_t n = vta.frames[0].positions.size() / 3;
    for (const VtaFrame& f : vta.frames)
        if (f.positions.size() != n * 3) return 0;
    std::vector<float> lowest(n, 1e9f);
    float ground = 1e9f;
    for (const VtaFrame& f : vta.frames)
        for (size_t i = 0; i < n; ++i) lowest[i] = std::min(lowest[i], f.positions[i * 3 + 1]);
    for (float y : lowest) ground = std::min(ground, y);
    // the soles of the left (x < 0) and the right foot
    std::vector<size_t> feet[2];
    for (size_t i = 0; i < n; ++i) {
        if (lowest[i] >= ground + 0.015f) continue;
        float x = 0;
        for (const VtaFrame& f : vta.frames) x += f.positions[i * 3];
        feet[x < 0 ? 0 : 1].push_back(i);
    }
    auto frameGround = [&](const VtaFrame& f) {
        float y = 1e9f;
        for (size_t i = 0; i < n; ++i) y = std::min(y, f.positions[i * 3 + 1]);
        return y;
    };
    auto soleHeight = [](const VtaFrame& f, const std::vector<size_t>& sole) {
        float y = 1e9f;
        for (size_t i : sole) y = std::min(y, f.positions[i * 3 + 1]);
        return y;
    };
    constexpr float kOnGround = 0.025f;
    double distance = 0, frames = 0;
    int steps = 0;
    std::vector<float> dz;
    for (size_t k = 0; k + 1 < vta.frames.size(); ++k) {
        const VtaFrame& a = vta.frames[k];
        const VtaFrame& b = vta.frames[k + 1];
        if (b.number <= a.number) continue;
        const float groundA = frameGround(a), groundB = frameGround(b);
        for (const std::vector<size_t>& sole : feet) {
            if (sole.empty() || soleHeight(a, sole) >= groundA + kOnGround || soleHeight(b, sole) >= groundB + kOnGround)
                continue;
            dz.clear();
            for (size_t i : sole) dz.push_back(b.positions[i * 3 + 2] - a.positions[i * 3 + 2]);
            std::nth_element(dz.begin(), dz.begin() + dz.size() / 2, dz.end());
            const float moved = dz[dz.size() / 2];
            if (moved <= 0) continue;
            distance += moved;
            frames += b.number - a.number;
            ++steps;
        }
    }
    return steps >= 3 && frames > 0 ? (float)(distance / frames) : 0.f;
}

constexpr size_t kSocketVerticesPerFrame = 6;   // 2 hands x 3 corners

/// Builds the key frames of one .vta file: frames x vertices x {position, normal} of the smoother's mesh. Also keeps the
/// positions of `socketVertices` (up to 6) per frame on the CPU for attaching weapons.
bool UploadAnimation(const VtaAnimation& vta, const MeshSmoother& smoother,
                     const std::vector<uint16_t>& socketVertices, UploadedClip& out) {
    if (!socketVertices.empty()) out.socketFrames = std::make_shared<std::vector<Vec3>>();
    const size_t vertexCount = smoother.VertexCount();
    std::vector<float> interleaved;
    interleaved.reserve(vta.frames.size() * vertexCount * 6);
    std::vector<float> positions(vertexCount * 3), normals(vertexCount * 3);

    for (const VtaFrame& frame : vta.frames) {
        if (frame.positions.size() != smoother.UniqueCount() * 3) return false;
        // the stored positions to the (smoothed) mesh's vertices; the model's own come first, so the sockets' too
        smoother.Apply(frame.positions.data(), positions.data(), normals.data());
        for (size_t i = 0; i < vertexCount; ++i) {
            interleaved.insert(interleaved.end(), &positions[i * 3], &positions[i * 3] + 3);
            interleaved.insert(interleaved.end(), &normals[i * 3], &normals[i * 3] + 3);
        }
        out.keyTimes.push_back((float)frame.number);   // normalised below
        if (out.socketFrames) {
            for (size_t i = 0; i < kSocketVerticesPerFrame; ++i) {
                const uint16_t v = socketVertices[std::min(i, socketVertices.size() - 1)];
                out.socketFrames->push_back({positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2]});
            }
        }
    }
    out.lastFrameNumber = vta.frames.empty() ? 1 : std::max(1u, vta.frames.back().number);
    out.groundMetresPerFrame = GroundMetresPerFrame(vta);
    // the files' own times are seconds at the exporter's frame rate (24, 30, 36 ...); the game plays the
    // frame numbers at the ini's fps, so the key times are the frame numbers over the last one (0..1)
    for (float& t : out.keyTimes) t /= (float)out.lastFrameNumber;
    out.data = std::move(interleaved);
    return true;
}

}  // namespace

// ------------------------------------------------------------------------------------------- library

CharacterLibrary& GetCharacters() {
    static CharacterLibrary library;
    return library;
}

const BalancingMultipliers& Balancing() {
    static BalancingMultipliers values;
    static bool loaded = false;
    if (!loaded) {   // the original's defaults are 100 (no effect) when the file or a key is missing
        loaded = true;
        IniFile ini;
        if (ini.Load("data/text/characterproperties/general.ini")) {
            values.sittingAccuracy = ini.GetFloat("balancing", "sittingaccuracymultiplier", 100);
            values.sittingArmor = ini.GetFloat("balancing", "sittingarmormultiplier", 100);
            values.standingArmor = ini.GetFloat("balancing", "standingarmormultiplier", 100);
            values.fortifyingAccuracy = ini.GetFloat("balancing", "fortifyingaccuracymultiplier", 100);
            values.fortifyingArmor = ini.GetFloat("balancing", "fortifyingarmormultiplier", 100);
        }
    }
    return values;
}

bool CharacterLibrary::Init() {
    if (!mIndex.empty()) return true;
    IniFile ini;
    if (!ini.Load(kCharacterIndex)) return false;
    for (const IniFile::Section& s : ini.Sections()) {
        const std::string path = s.Get("path");
        if (s.name.empty() || path.empty()) continue;
        mIndex[ToUpper(s.name)] = {s.Get("name", s.name), Vfs::Normalize(path)};
    }
    for (const char* generic : kGenericCharacters) {
        const std::string id = ToUpper(generic);
        if (!mIndex.count(id)) mIndex[id] = {generic, std::string(kGenericCharacterDir) + generic + "/"};
    }
    LogInfo("Characters: %zu types indexed", mIndex.size());
    return true;
}

std::vector<std::string> CharacterLibrary::Ids() const {
    std::vector<std::string> ids;
    for (const auto& entry : mIndex) ids.push_back(entry.first);
    return ids;
}

bool CharacterLibrary::Find(const std::string& id, std::string& name, std::string& directory) const {
    auto it = mIndex.find(ToUpper(id));
    if (it == mIndex.end()) return false;
    name = it->second.name;
    directory = it->second.directory;
    return true;
}

CharacterType* CharacterLibrary::Get(const std::string& idIn) {
    const std::string id = ToUpper(idIn);
    auto it = mTypes.find(id);
    if (it != mTypes.end()) return it->second.get();

    std::unique_ptr<CharacterType> type;
    auto entry = mIndex.find(id);
    if (entry == mIndex.end()) {
        LogWarn("unknown character type %s", id.c_str());
    } else {
        type = std::make_unique<CharacterType>();
        if (!type->Load(id, entry->second.name, entry->second.directory)) {
            LogWarn("character %s failed to load", id.c_str());
            type.reset();
        }
    }
    return mTypes.emplace(id, std::move(type)).first->second.get();
}

CharacterType* CharacterLibrary::GetSkinned(const std::string& idIn) {
    const std::string id = ToUpper(idIn), key = id + "#SKINNED";
    auto it = mTypes.find(key);
    if (it != mTypes.end()) return it->second.get();
    std::unique_ptr<CharacterType> type;
    auto entry = mIndex.find(id);
    if (entry != mIndex.end()) {
        type = std::make_unique<CharacterType>();
        if (!type->Load(id, entry->second.name, entry->second.directory, true)) {
            LogWarn("character %s: no skinned version", id.c_str());
            type.reset();
        }
    }
    return mTypes.emplace(key, std::move(type)).first->second.get();
}

void CharacterLibrary::Clear() {
    mTypes.clear();
}

// ------------------------------------------------------------------------------------------- type

CharacterType::~CharacterType() {
    gpu::ReleaseMorphMesh(mMesh);
}

const CharacterAnimation* CharacterType::Animation(const std::string& state) const {
    auto it = mAnimations.find(ToLower(state));
    if (it != mAnimations.end()) return &it->second;
    for (const char* fallback : {"idle", "walk"}) {
        it = mAnimations.find(fallback);
        if (it != mAnimations.end()) return &it->second;
    }
    return mAnimations.empty() ? nullptr : &mAnimations.begin()->second;
}

std::vector<std::string> CharacterType::AnimationNames() const {
    std::vector<std::string> names;
    for (const auto& entry : mAnimations) names.push_back(entry.first);
    return names;
}

std::string CharacterType::SkinTexturePath(int material, int variant, bool poor) const {
    const std::string& texture = mMaterialTextures[material];
    if (texture.empty()) return texture;
    const size_t dot = texture.find_last_of('.');
    const std::string stem = dot == std::string::npos ? texture : texture.substr(0, dot);

    // clothing variants: "<name>_.tga" ships as "<name>_00_.dds" ... and "<name>_poor_00_.dds" ...
    if (!stem.empty() && stem.back() == '_') {
        const std::string base = stem.substr(0, stem.size() - 1);
        const std::string prefix = poor ? base + "_poor" : base;
        const int count = poor ? mNumPoorTextures : mNumTextures;
        if (variant >= 0 && count > 0) {
            char suffix[32];
            std::snprintf(suffix, sizeof(suffix), "_%02d_", variant % count);
            const std::string candidate = prefix + suffix + ".dds";
            if (GetVfs().Exists(candidate)) return candidate;
        }
        if (poor && GetVfs().Exists(prefix + "_.dds")) return prefix + "_.dds";
    }
    return texture;
}

const std::vector<const Texture*>& CharacterType::SkinTextures(int variant, bool poor, TextureCache& textures) {
    const int key = variant * 2 + (poor ? 1 : 0);
    auto it = mSkins.find(key);
    if (it != mSkins.end()) return it->second;

    std::vector<const Texture*> skin(mMaterialTextures.size(), nullptr);
    for (size_t m = 0; m < skin.size(); ++m)
        if (!mMaterialHidden[m]) skin[m] = textures.Get(SkinTexturePath((int)m, variant, poor));
    return mSkins.emplace(key, std::move(skin)).first->second;
}

const CharacterSkin* CharacterType::Skin() const {
    return GetCharacterSkin(mId);
}

bool CharacterType::Load(const std::string& id, const std::string& displayName, const std::string& directory, bool skinned) {
    mId = id;
    mSkinned = skinned;
    const CharacterSkin* skin = skinned ? Skin() : nullptr;
    if (skinned && !skin) return false;
    mName = displayName;
    mDirectory = directory;

    IniFile ini;
    if (!ini.Load(directory + "character.ini")) {
        LogWarn("no character.ini in %s", directory.c_str());
        return false;
    }
    const std::string objectFile = ini.Get("general", "objectfile");
    std::string cloneFile = ini.Get("general", "explodefile");
    mNumTextures = ini.GetInt("general", "numtextures", 1);
    mNumPoorTextures = ini.GetInt("general", "numpoortextures", 0);
    if (cloneFile.empty() || !GetVfs().Exists(cloneFile)) {   // default: model name with .mmc
        const size_t dot = objectFile.find_last_of('.');
        cloneFile = (dot == std::string::npos ? objectFile : objectFile.substr(0, dot)) + ".mmc";
    }

    std::vector<uint8_t> bytes;
    MmoModel mmo;
    if (!GetVfs().Read(objectFile, bytes) || !mmo.Parse(bytes.data(), bytes.size()) || mmo.layers.empty()) {
        LogWarn("character model %s", objectFile.c_str());
        return false;
    }
    CloneMap clones;
    if (!GetVfs().Read(cloneFile, bytes) || !clones.Parse(bytes.data(), bytes.size())) {
        LogWarn("clone file %s", cloneFile.c_str());
        return false;
    }
    const MmoLayer& rest = mmo.layers[0];
    mHeight = mmo.boundsMax[1];
    if (clones.ExpandedCount() != rest.vertices.size()) {
        LogWarn("clone/vertex mismatch for %s", id.c_str());
        return false;
    }
    // the rest pose's stored positions: the first model vertex of each clone group (the skin's own when skinned)
    std::vector<float> restPositions;
    for (size_t p = 0, vertex = 0; p < clones.counts.size(); vertex += clones.counts[p++])
        restPositions.insert(restPositions.end(), rest.vertices[vertex].pos, rest.vertices[vertex].pos + 3);
    if (skin) {
        if (skin->skin.rest.size() != restPositions.size()) return false;
        restPositions = skin->skin.rest;
    }

    for (const MmoMaterial& m : mmo.materials) {
        mMaterialTextures.push_back(m.texture);
        mMaterialHidden.push_back(m.texture.empty() || ToLower(m.name).find("socket") != std::string::npos);
    }
    // the mesh that is drawn: the model's, or a rounder one with four times the triangles (character_smooth.h);
    // the hidden materials (hand sockets) stay as they are
    MeshSmoother smoother;
    if (!smoother.Build(rest, clones, mMaterialHidden, GetCharacters().SmoothModels())) {
        LogWarn("clone/vertex mismatch for %s", id.c_str());
        return false;
    }

    // --- static mesh: uvs and triangles grouped by material
    std::vector<const MeshSmoother::Face*> faces;
    for (const MeshSmoother::Face& f : smoother.Faces()) faces.push_back(&f);
    std::stable_sort(faces.begin(), faces.end(),
                     [](const MeshSmoother::Face* a, const MeshSmoother::Face* b) { return a->material < b->material; });
    std::vector<uint32_t> indices;
    for (size_t i = 0; i < faces.size();) {
        const uint32_t material = faces[i]->material;
        MorphBatch batch{(uint32_t)indices.size(), 0, (int)material};
        for (; i < faces.size() && faces[i]->material == material; ++i)
            for (uint32_t index : faces[i]->index) indices.push_back(index);
        batch.indexCount = (uint32_t)indices.size() - batch.firstIndex;
        mMesh.batches.push_back(batch);
    }
    mMesh.vertexCount = smoother.VertexCount();
    gpu::UploadMorphMesh(mMesh, smoother.Uvs(), indices);

    FindSockets(mmo);
    mDefaultWeapon = ToUpper(Trim(ini.Get("general", "weaponfire")));
    LoadStats();
    LoadAnimations(ini, ini.Get("general", "animpath"), smoother, restPositions, skin);
    const CharacterAnimation* walk = FindAnimation("walk");
    const CharacterAnimation* run = FindAnimation("run");
    LogInfo("Character %s: %zu vertices (the model's %zu), %zu animations, feet walk %.2f m/s (moves %.2f), run %.2f m/s (moves %.2f)",
            id.c_str(), mMesh.vertexCount, rest.vertices.size(), mAnimations.size(), walk ? walk->groundSpeed : 0.f, mStats.walkSpeed,
            run ? run->groundSpeed : 0.f, mStats.runSpeed);
    return !mAnimations.empty();
}

bool CharacterType::LoadAnimations(const IniFile& ini, const std::string& animPath, const MeshSmoother& smoother,
                                   const std::vector<float>& restPositions, const CharacterSkin* skin) {
    std::map<std::string, UploadedClip> byFile;
    std::vector<uint8_t> bytes;
    std::vector<float> allFrames;   // every clip's key frames one after another (milestone G.3)
    const size_t floatsPerFrame = smoother.VertexCount() * 6;
    for (const IniFile::Section& s : ini.Sections()) {
        if (s.name.empty() || s.name == "general") continue;
        const std::string file = s.Get("file");
        if (file.empty()) continue;

        CharacterAnimation anim;
        anim.name = s.name;
        anim.file = file.find('/') != std::string::npos ? file : animPath + file;
        anim.fps = s.GetFloat("fps", 25.f);
        anim.startFrame = s.GetInt("startframe", 0);

        anim.weapon = ToUpper(Trim(s.Get("weapon")));
        anim.sockets = s.GetInt("sockets", 1);
        float camera[3];
        if (std::sscanf(s.Get("crwcampos").c_str(), "%f %f %f", &camera[0], &camera[1], &camera[2]) == 3) {
            anim.portraitCamera = Vec3(camera[0], camera[1], camera[2]);
            anim.hasPortraitCamera = true;
        }
        // "attackframes = 1;15;" -> seconds
        for (const std::string& frame : SplitList(s.Get("attackframes"), ';'))
            anim.attackTimes.push_back(std::max(0.f, (float)std::atof(frame.c_str())) / std::max(1.f, anim.fps));
        if (s.Has("bloodframe")) {
            anim.bloodTime = s.GetFloat("bloodframe", 0) / std::max(1.f, anim.fps);
            anim.bloodX = s.GetFloat("bloodx", 0);
            anim.bloodZ = s.GetFloat("bloodz", 0);
        }

        auto clip = byFile.find(anim.file);
        if (clip == byFile.end()) {
            VtaAnimation vta;
            UploadedClip uploaded;
            std::vector<uint16_t> socketVertices;
            for (const HandSocket& h : mSockets) socketVertices.insert(socketVertices.end(), {h.corner, h.arm, h.up});
            if (!GetVfs().Read(anim.file, bytes) || !vta.Parse(bytes.data(), bytes.size())) continue;
            if (skin) {   // milestone V.2: the key frames as the recovered skin plays them
                const CharacterSkin::ClipRange* range = skin->Clip(anim.file);
                const size_t positions = restPositions.size() / 3;
                if (!range || range->frames != vta.frames.size()) {
                    LogWarn("skinned %s: clip %s is not in the skin", mId.c_str(), anim.file.c_str());
                } else {
                    for (size_t k = 0; k < vta.frames.size(); ++k)
                        if (vta.frames[k].positions.size() == positions * 3)
                            ApplySkin(skin->skin, restPositions.data(), positions, range->firstFrame + k, vta.frames[k].positions.data());
                }
            }
            if (!UploadAnimation(vta, smoother, socketVertices, uploaded)) {
                LogWarn("animation %s does not match %s", anim.file.c_str(), mId.c_str());
                continue;
            }
            uploaded.firstFrame = (uint32_t)(allFrames.size() / std::max<size_t>(1, floatsPerFrame));
            allFrames.insert(allFrames.end(), uploaded.data.begin(), uploaded.data.end());
            uploaded.data = std::vector<float>();
            clip = byFile.emplace(anim.file, std::move(uploaded)).first;
        }
        anim.gpu.firstFrame = clip->second.firstFrame;
        anim.gpu.keyTimes = clip->second.keyTimes;
        anim.gpu.looping = s.GetInt("looping", 1) != 0;
        anim.gpu.duration = clip->second.lastFrameNumber / std::max(1.f, anim.fps);
        // a plausible walking or running pace only (a dance or a fidget that happens to step is not one)
        const float ground = clip->second.groundMetresPerFrame * anim.fps;
        anim.groundSpeed = ground >= 0.3f && ground <= 8.f ? ground : 0.f;
        anim.socketFrames = clip->second.socketFrames;
        mAnimations[s.name] = std::move(anim);
    }
    if (allFrames.empty()) return false;
    // the rest pose as one more key frame (the gallery shows it: Animation = rest)
    {
        VtaAnimation vta;
        vta.frames.resize(1);
        vta.frames[0].positions = restPositions;
        UploadedClip uploaded;
        std::vector<uint16_t> socketVertices;
        for (const HandSocket& h : mSockets) socketVertices.insert(socketVertices.end(), {h.corner, h.arm, h.up});
        if (UploadAnimation(vta, smoother, socketVertices, uploaded)) {
            mRestPose.name = "rest";
            mRestPose.gpu.firstFrame = (uint32_t)(allFrames.size() / std::max<size_t>(1, floatsPerFrame));
            mRestPose.gpu.keyTimes = {0.f};
            mRestPose.socketFrames = uploaded.socketFrames;
            allFrames.insert(allFrames.end(), uploaded.data.begin(), uploaded.data.end());
        }
    }
    const bool batched = gpu::UploadMorphFrames(mMesh, allFrames);
    for (auto& entry : mAnimations) entry.second.gpu.frameBuffer = mMesh.frameBuffer;
    mRestPose.gpu.frameBuffer = mMesh.frameBuffer;
    if (!batched)
        LogWarn("character %s: %zu animation floats exceed the driver's texture buffers, drawn one by one",
                mId.c_str(), allFrames.size());
    return !mAnimations.empty();
}

const CharacterAnimation* CharacterType::FindAnimation(const std::string& state) const {
    auto it = mAnimations.find(ToLower(state));
    return it == mAnimations.end() ? nullptr : &it->second;
}

void CharacterType::LoadStats() {
    // the property file is named after the type, sometimes without underscores (FBI_AGENT -> fbiagent.ini)
    std::string noUnderscores = ToLower(mId);
    noUnderscores.erase(std::remove(noUnderscores.begin(), noUnderscores.end(), '_'), noUnderscores.end());
    // a few types use a differently named property file
    std::string alias;
    if (mId == "COP") alias = "streetcop";
    IniFile ini;
    for (const std::string& name : {ToLower(mId), noUnderscores, ToLower(mName), alias}) {
        if (name.empty()) continue;
        if (!ini.Load("data/text/characterproperties/" + name + ".ini")) continue;
        constexpr float kCentimetres = 0.01f;
        mStats.hitPoints = ini.GetFloat("properties", "hitpoints", mStats.hitPoints);
        mStats.walkSpeed = ini.GetFloat("properties", "walkspeed", mStats.walkSpeed / kCentimetres) * kCentimetres;
        mStats.runSpeed = ini.GetFloat("properties", "runspeed", mStats.runSpeed / kCentimetres) * kCentimetres;
        mStats.visualRange = ini.GetFloat("properties", "visualrange", mStats.visualRange);
        mStats.woundedBelow = ini.GetFloat("properties", "deterioationlimit", mStats.woundedBelow);   // sic
        mStats.walkWoundedSpeed = ini.GetFloat("properties", "walkdeterioratedspeed", mStats.walkWoundedSpeed / kCentimetres) * kCentimetres;
        mStats.visibleInMinimap = ini.GetInt("properties", "visibleinminimap", 1) > 0;
        for (int n = 0; n < 6; ++n) {   // 0x4b4de0 reads AccuracyN / ArmorN / LoyaltyN, N = 1-6
            const std::string i = std::to_string(n + 1);
            mStats.accuracyLevels[(size_t)n] = ini.GetFloat("levels", "accuracy" + i, 100.f);
            mStats.armorLevels[(size_t)n] = ini.GetFloat("levels", "armor" + i, 100.f);
            mStats.loyaltyLevels[(size_t)n] = ini.GetInt("levels", "loyalty" + i, 0);
            mStats.staminaIncrease[(size_t)n] = ini.GetFloat("levels", "staminaincrease" + i, mStats.staminaIncrease[(size_t)n]);
            mStats.staminaDecrease[(size_t)n] = ini.GetFloat("levels", "staminadecrease" + i, mStats.staminaDecrease[(size_t)n]);
            mStats.stealPercent[(size_t)n] = ini.GetInt("levels", "stealpercentage" + i, n > 0 ? mStats.stealPercent[(size_t)n - 1] : 0);
            mStats.stealth[(size_t)n] = ini.GetInt("levels", "stealth" + i, n > 0 ? mStats.stealth[(size_t)n - 1] : 0);
            mStats.revealStealth[(size_t)n] = ini.GetInt("levels", "revealstealth" + i, n > 0 ? mStats.revealStealth[(size_t)n - 1] : 0);
        }
        // the original reads the same key for all three levels (defaults 5000 / 3000 / 1000 ms)
        mStats.placeBombMs = ini.GetInt("specials", "placebombtime", 0);
        mStats.disarmBombMs = ini.GetInt("specials", "disarmbombtime", 0);
        if (ini.Find("specials") && ini.Get("specials", "boostrange") != "") {   // 0x4a2e80's defaults
            mStats.boostRange = ini.GetFloat("specials", "boostrange", 100.f);
            mStats.inOfficeBoost = ini.GetFloat("specials", "inofficeboost", 0.1f);
            mStats.inShopBoost = ini.GetFloat("specials", "inshopboost", 0.5f);
            mStats.bribeCost = ini.GetInt("specials", "bribecost", 0);
        }
        mStats.workerReplacement = ToUpper(Trim(ini.Get("properties", "workerreplacement")));
        mStats.accuracy = mStats.accuracyLevels[0];
        mStats.damageTaken = mStats.armorLevels[0];
        mStats.recruitCost = ini.GetInt("properties", "recruitcost", 0);
        mStats.foodUpkeep = ini.GetInt("properties", "foodupkeep", 0);
        mStats.liquorCost = ini.GetInt("properties", "liquorcost", 0);
        mStats.uiName = Trim(ini.Get("properties", "uiname"));
        if (const IniFile::Section* weapons = ini.Find("availableweapons"))
            for (const auto& [key, value] : weapons->values) {
                const std::string id = ToUpper(Trim(value));
                if (id.empty()) continue;
                if (!mStats.hasStartWeapon) {
                    mStats.hasStartWeapon = true;
                    mStats.startWeapon = id == "NONE" ? "" : id;
                }
                if (id != "NONE") mStats.availableWeapons.push_back(id);
            }
        return;
    }
    LogWarn("no character properties for %s (defaults used)", mId.c_str());
}

void CharacterType::FindSockets(const MmoModel& model) {
    const MmoLayer& rest = model.layers[0];
    for (const MmoFace& face : rest.faces) {
        if (face.material >= model.materials.size() ||
            ToLower(model.materials[face.material].name).find("socket") == std::string::npos)
            continue;
        if (mSockets.size() == 2) break;
        Vec3 p[3];
        for (int k = 0; k < 3; ++k) {
            const float* v = rest.vertices[face.index[k]].pos;
            p[k] = Vec3(v[0], v[1], v[2]);
        }
        // the corner is the vertex with the most perpendicular edges; the longer edge runs along the arm
        int corner = 0;
        float bestCos = 2;
        for (int k = 0; k < 3; ++k) {
            const Vec3 e1 = Normalize(p[(k + 1) % 3] - p[k]), e2 = Normalize(p[(k + 2) % 3] - p[k]);
            const float c = std::fabs(Dot(e1, e2));
            if (c < bestCos) {
                bestCos = c;
                corner = k;
            }
        }
        int arm = (corner + 1) % 3, up = (corner + 2) % 3;
        if (Length(p[arm] - p[corner]) < Length(p[up] - p[corner])) std::swap(arm, up);

        HandSocket socket;
        socket.corner = face.index[corner];
        socket.arm = face.index[arm];
        socket.up = face.index[up];
        const Vec3 forward = Cross(p[arm] - p[corner], p[up] - p[corner]);
        socket.forwardSign = forward.z < 0 ? 1.f : -1.f;   // characters face -Z
        socket.rightHand = (p[0].x + p[1].x + p[2].x) > 0;
        mSockets.push_back(socket);
    }
}

bool CharacterType::HandTransform(const CharacterAnimation& anim, float animTime, bool rightHand, Mat4& out) const {
    if (!anim.socketFrames || anim.socketFrames->empty()) return false;
    size_t socketIndex = mSockets.size();
    for (size_t i = 0; i < mSockets.size(); ++i)
        if (mSockets[i].rightHand == rightHand) socketIndex = i;
    if (socketIndex == mSockets.size()) socketIndex = 0;
    if (mSockets.empty()) return false;

    const std::vector<Vec3>& frames = *anim.socketFrames;
    const MorphSample sample = SampleMorph(anim.gpu, animTime);
    auto corner = [&](int k) {   // k: 0 corner, 1 arm, 2 up
        const size_t offset = socketIndex * 3 + k;
        const Vec3 a = frames[sample.frameA * kSocketVerticesPerFrame + offset];
        const Vec3 b = frames[sample.frameB * kSocketVerticesPerFrame + offset];
        return a + (b - a) * sample.lerp;
    };
    const Vec3 c = corner(0), arm = corner(1), up = corner(2);
    // the barrel runs along the arm edge (the hand holds the gun the way the arm points), the grip down along the
    // triangle's normal (fixed 2026-11-03: the normal as the barrel made every gun point up or sideways)
    const Vec3 forward = Normalize(arm - c);
    const Vec3 y = Normalize(Cross(arm - c, up - c)) * mSockets[socketIndex].forwardSign;
    const Vec3 z = forward * -1.f;                 // weapon models point their barrel along -Z
    const Vec3 x = Normalize(Cross(y, z));
    const Vec3 yOrtho = Cross(z, x);
    const Vec3 origin = (c + arm + up) * (1.f / 3.f);

    out = Mat4::Identity();
    const Vec3 columns[4] = {x, yOrtho, z, origin};
    for (int col = 0; col < 4; ++col) {
        out.m[col * 4 + 0] = columns[col].x;
        out.m[col * 4 + 1] = columns[col].y;
        out.m[col * 4 + 2] = columns[col].z;
    }
    return true;
}

}  // namespace reborn

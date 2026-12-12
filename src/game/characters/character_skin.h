// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/characters/character_skin.h - A character type's recovered skeleton, computed once and cached (V.2)
// =====================================================================================================
//  formats/skin_decomposition.h turns a type's vertex animation into bones and weights. Here that runs on
//  the original's files of one type (its rest model, clone map and every clip of its character.ini) and
//  the result is kept in Reborn/cache/skins/<TYPE>.skin, so it is computed on the player's PC once and
//  never shipped. The file carries a hash of the model, the clone map and every clip (size and first
//  bytes): a stale or broken file is computed again.
//
//      CharacterSkinSource source;                    // the original's data on the CPU (no GPU, no window)
//      LoadCharacterSkinSource("HERO", source);
//      const CharacterSkin* skin = GetCharacterSkin("HERO");   // cached; null if the type has no clips
//      skin->Clip("data/characters/hero_0/anims/walk.vta")    // its key frames in skin->skin.poses
//
//  Nothing is computed for types nobody asks for (the gallery's Skinned test, the export, V.4's models).
// =====================================================================================================
#pragma once

#include "formats/mmo_model.h"
#include "formats/skin_decomposition.h"
#include "formats/vta_animation.h"

#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

/// One type's original data on the CPU: what the decomposition and the export need.
struct CharacterSkinSource {
    struct Clip {
        std::string file;                  // as character.ini names it, with the anim path
        std::vector<std::string> states;   // the character.ini sections that play it
        std::vector<float> stateFps;       // and their fps (frame numbers per second)
        float fps = 25;                    // of its first state
        VtaAnimation vta;
        size_t firstFrame = 0;             // in Frames()
    };
    std::string id, directory, objectFile, cloneFile, shadowFile, animPath;
    MmoModel model;
    CloneMap clones;
    std::vector<float> rest;                       // stored positions x 3: the model's rest pose
    std::vector<uint32_t> firstVertex;             // per stored position: its first model vertex
    std::vector<uint32_t> positionOfVertex;        // per model vertex: its stored position
    std::vector<Clip> clips;                       // the ones that fit the clone map
    std::vector<std::string> mismatched;           // clips whose position count differs ("file (count)")
    /// The hand sockets: per socket its three stored positions; socketRight: +X side of the model.
    std::vector<std::vector<uint32_t>> sockets;
    std::vector<bool> socketRight;
    uint64_t hash = 0;                             // of the model, the clone map and the clips

    size_t Positions() const { return rest.size() / 3; }
    size_t FrameCount() const;
    /// Every key frame of every clip, in clip order.
    std::vector<const float*> Frames() const;
};

/// Reads one type's character.ini, model, clone map and clips. False if the type is unknown or broken.
bool LoadCharacterSkinSource(const std::string& id, CharacterSkinSource& out);

/// A type's recovered skin and where each clip's key frames are in it.
struct CharacterSkin {
    struct ClipRange {
        std::string file;
        uint32_t firstFrame = 0, frames = 0;
    };
    /// A hand socket (CharacterSkinSource::sockets): a rigid one has a bone of its own (named hand_r / hand_l in
    /// the export); one whose triangle stretches is skinned as any position and `bone` is the one it follows most.
    struct Socket {
        int bone = 0;
        bool right = false, rigid = false;
    };
    RecoveredSkin skin;
    std::vector<ClipRange> clips;
    std::vector<Socket> sockets;
    double seconds = 0;                 // how long the decomposition took (0: read from the cache)

    const ClipRange* Clip(const std::string& file) const;
};

/// A socket triangle with edges that change by up to this much (metres) gets a rigid bone of its own.
constexpr float kRigidSocket = 0.005f;
/// How much the edges of a socket triangle change through all clips (metres).
float SocketStretch(const CharacterSkinSource& source, size_t socket);

/// Computes the skin of a loaded source (no cache).
bool ComputeCharacterSkin(const CharacterSkinSource& source, CharacterSkin& out);

/// The type's skin from memory, the cache file or computed now (and stored). Null if it cannot be made.
const CharacterSkin* GetCharacterSkin(const std::string& id);

/// Where the .skin files go (Reborn/cache/skins); empty: nothing is written or read.
void SetCharacterSkinCacheFolder(const std::string& folder);

/// --skeleton-test [TYPE]: decomposes one or every type and prints the errors (V.0 / V.1). Exit code.
int SkeletonTest(const std::string& type);

}  // namespace reborn

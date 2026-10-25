// =====================================================================================================
//  game/character_library.h - Character types and their animations (data/characters/**/character.ini)
// =====================================================================================================
//  data/characters/characters.ini indexes the named characters ([HERO] Path = ...); the generic
//  townsfolk (civilian_male, cop ...) live in data/characters/general/<name>/. Every type folder has
//
//      character.ini       [General] ObjectFile, ExplodeFile (.mmc), AnimPath, NumTextures, NumPoorTextures
//                          [<state>] File = walk.vta, Fps = 25, Looping = 1     (one section per animation)
//      <model>.mmo         the mesh in its rest pose
//      <model>.mmc         clone map (formats/vta_animation.h)
//      *.vta               the animations
//
//  Types load on first use and stay cached. Each animation becomes one GPU buffer holding all key
//  frames (positions + smoothed normals); the shader blends between two of them.
//
//      CharacterType* hero = GetCharacters().Get("HERO");
//      const CharacterAnimation* walk = hero->Animation("walk");
// =====================================================================================================
#pragma once

#include "render/scene_types.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace reborn {

class IniFile;
class TextureCache;
struct CloneMap;
struct MmoLayer;

struct CharacterAnimation {
    std::string name, file;
    float fps = 25.f;
    int startFrame = 0;
    MorphAnimation gpu;   // states that use the same file share gpu.frameBuffer
};

class CharacterType {
public:
    CharacterType() = default;
    ~CharacterType();
    CharacterType(const CharacterType&) = delete;
    CharacterType& operator=(const CharacterType&) = delete;

    bool Load(const std::string& id, const std::string& displayName, const std::string& directory);

    const std::string& Id() const { return mId; }
    const std::string& Name() const { return mName; }
    float Height() const { return mHeight; }
    const MorphMesh& Mesh() const { return mMesh; }

    bool HasAnimation(const std::string& state) const { return mAnimations.count(state) != 0; }
    /// The state, or idle / walk / any as fallbacks (null only if the type has no animations).
    const CharacterAnimation* Animation(const std::string& state) const;
    std::vector<std::string> AnimationNames() const;

    /// Textures per material for a clothing variant (cached). `poor` = the poor clothing set.
    const std::vector<const Texture*>& SkinTextures(int variant, bool poor, TextureCache& textures);

private:
    std::string SkinTexturePath(int material, int variant, bool poor) const;
    bool LoadAnimations(const IniFile& ini, const std::string& animPath, const MmoLayer& rest,
                        const CloneMap& clones);

    std::string mId, mName, mDirectory;
    int mNumTextures = 1, mNumPoorTextures = 0;
    float mHeight = 1.8f;
    MorphMesh mMesh;
    std::vector<std::string> mMaterialTextures;   // as stored in the model
    std::vector<bool> mMaterialHidden;            // sockets and untextured helpers
    std::map<std::string, CharacterAnimation> mAnimations;
    std::map<int, std::vector<const Texture*>> mSkins;   // key: variant * 2 + poor
};

class CharacterLibrary {
public:
    /// Reads the index. Cheap; types load on demand.
    bool Init();
    /// Loads on first use, e.g. "CIVILIAN_FEMALE", "HERO". Case-insensitive. Null if unknown/broken.
    CharacterType* Get(const std::string& id);
    std::vector<std::string> Ids() const;
    /// Frees all GPU data (call before the GL context goes away).
    void Clear();

private:
    struct IndexEntry {
        std::string name, directory;
    };
    std::map<std::string, IndexEntry> mIndex;
    std::map<std::string, std::unique_ptr<CharacterType>> mTypes;   // null entry = failed to load
};

/// The engine-wide character library.
CharacterLibrary& GetCharacters();

}  // namespace reborn

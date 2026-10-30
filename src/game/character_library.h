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
//  Combat data:
//      text/characterproperties/<id>.ini   HitPoints, WalkSpeed / RunSpeed (cm/s), VisualRange (m),
//                                          [Levels] Accuracy1 / Armor1 (percent, level 1 is used)
//      character.ini [GENERAL] weaponfire = HANDGUN            the weapon the character carries
//      character.ini [<state>] attackframes = 2;15;            frames where a shot / blow happens
//                              weapon = HANDGUN, sockets = 1|2 (one or two hands)
//                              bloodframe / bloodx / bloodz    (DIE) when and where the blood pool appears
//
//  Hand sockets: the model has a material "socket" with two small triangles, one per hand. They are
//  animated like every other vertex, so a weapon drawn in the triangle's frame follows the hand.
//
//      CharacterType* hero = GetCharacters().Get("HERO");
//      const CharacterAnimation* walk = hero->Animation("walk");
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/scene_types.h"

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace reborn {

class IniFile;
class TextureCache;
struct CloneMap;
struct MmoLayer;
struct MmoModel;

struct CharacterAnimation {
    std::string name, file;
    float fps = 25.f;
    int startFrame = 0;
    MorphAnimation gpu;                 // states that use the same file share gpu.frameBuffer

    // combat
    std::string weapon;                 // weapon this state is made for (FIST, HANDGUN ...), may be empty
    int sockets = 1;                    // hands holding a weapon
    std::vector<float> attackTimes;     // seconds into the animation where a shot / blow happens
    float bloodTime = -1;               // DIE: seconds until the blood pool appears (-1 = none)
    float bloodX = 0, bloodZ = 0;       // DIE: blood pool offset (model space)
    // the original's portrait camera ("character render window") for this state: crwcampos = x y z in model space
    Vec3 portraitCamera;
    bool hasPortraitCamera = false;

    /// Socket vertex positions per key frame: frames x (2 hands x 3 corners), empty if the model has none.
    std::shared_ptr<const std::vector<Vec3>> socketFrames;
};

/// From text/characterproperties/<id>.ini (values converted to metres and seconds).
struct CharacterStats {
    float hitPoints = 200;
    float walkSpeed = 1.65f, runSpeed = 4.5f;   // m/s
    float visualRange = 30;                     // metres
    float accuracy = 100;                       // [Levels] Accuracy1 (aim error at level 1, lower is better)
    float damageTaken = 100;                    // [Levels] Armor1: percent of incoming damage that hurts
    // [Levels] per level 1-6 (game/character_levels.h); missing ones as the original: 100 / 100 / 0
    std::array<float, 6> accuracyLevels{100, 100, 100, 100, 100, 100};
    std::array<float, 6> armorLevels{100, 100, 100, 100, 100, 100};
    std::array<int, 6> loyaltyLevels{};
    float woundedBelow = 30;                    // percent of hit points: wounded animations below this
    int recruitCost = 0;                        // $ to hire one (RecruitCost)
    int foodUpkeep = 0, liquorCost = 0;         // FoodUpkeep, LiquorCost
    std::string uiName;                         // UIName ("Gunman")
    std::vector<std::string> availableWeapons;  // [AvailableWeapons], upper case ("NONE" left out)
    /// The weapon a new character of this type carries: the first [AvailableWeapons] entry (level 1;
    /// "none" = unarmed, e.g. the Hero). hasStartWeapon is false for types without the list (then the
    /// character.ini's weaponfire is used).
    std::string startWeapon;
    bool hasStartWeapon = false;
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
    /// The state if it exists, without fallback.
    const CharacterAnimation* FindAnimation(const std::string& state) const;
    /// The state, or idle / walk / any as fallbacks (null only if the type has no animations).
    const CharacterAnimation* Animation(const std::string& state) const;
    std::vector<std::string> AnimationNames() const;

    /// Textures per material for a clothing variant (cached). `poor` = the poor clothing set.
    const std::vector<const Texture*>& SkinTextures(int variant, bool poor, TextureCache& textures);

    const CharacterStats& Stats() const { return mStats; }
    /// [GENERAL] weaponfire, e.g. "HANDGUN" (empty: unarmed).
    const std::string& DefaultWeapon() const { return mDefaultWeapon; }

    /// Model-space frame of a hand at a moment of an animation: origin in the palm, -Z along the
    /// barrel of a held gun, +Y up. False if the model or animation has no socket data.
    bool HandTransform(const CharacterAnimation& animation, float animTime, bool rightHand, Mat4& out) const;

private:
    std::string SkinTexturePath(int material, int variant, bool poor) const;
    void LoadStats();
    void FindSockets(const MmoModel& model);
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
    CharacterStats mStats;
    std::string mDefaultWeapon;

    /// One hand socket triangle, vertices ordered (corner, along the arm, up).
    struct HandSocket {
        uint16_t corner = 0, arm = 0, up = 0;
        float forwardSign = 1;   // makes cross(arm, up) point forward (-Z) in the rest pose
        bool rightHand = false;  // +X in model space
    };
    std::vector<HandSocket> mSockets;   // 0..2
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

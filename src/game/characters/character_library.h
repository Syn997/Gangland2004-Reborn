// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/characters/character_library.h - Character types and their animations (data/characters/**/character.ini)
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
//  frames (positions + smoothed normals); the shader blends between two of them. The mesh is the
//  model's or, by default, a rounder one with four times the triangles (character_smooth.h).
//
//  Combat data:
//      text/characterproperties/<id>.ini   HitPoints, WalkSpeed / RunSpeed / WalkDeterioratedSpeed (cm/s),
//                                          VisualRange (m), DeterioationLimit (sic, percent), VisibleInMinimap,
//                                          [Levels] AccuracyN / ArmorN / LoyaltyN / StaminaIncreaseN /
//                                          StaminaDecreaseN (N = level 1-6; gangland.exe 0x4b4de0)
//      text/characterproperties/general.ini [Balancing]: the sitting / fortifying multipliers (Balancing())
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
#include "render/scene/scene_types.h"

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace reborn {

class IniFile;
class MeshSmoother;
struct CharacterSkin;
class TextureCache;
struct MmoModel;

struct CharacterAnimation {
    std::string name, file;
    float fps = 25.f;
    int startFrame = 0;                 // looping states start here (the original: startframe / fps added to the time)
    /// Milestone G.2: how fast the planted feet slide back at the ini fps (m/s), measured from the .vta when it
    /// loads; 0 = not a walk / run cycle. Reborn plays walk and run at movement speed / this, so feet stick.
    float groundSpeed = 0;
    MorphAnimation gpu;                 // all share the type's frame buffer; states of the same file the same frames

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
    // [Levels] per level 1-6 (game/characters/character_levels.h); missing ones as the original: 100 / 100 / 0
    std::array<float, 6> accuracyLevels{100, 100, 100, 100, 100, 100};
    std::array<float, 6> armorLevels{100, 100, 100, 100, 100, 100};
    std::array<int, 6> loyaltyLevels{};
    float woundedBelow = 50;                    // DeterioationLimit: percent of hit points, wounded below (0x32)
    float walkWoundedSpeed = 1.f;               // WalkDeterioratedSpeed, m/s (100 cm/s): a wounded man who limps
    bool visibleInMinimap = true;               // VisibleInMinimap (ninjas: 0 - not on the other families' map)
    // stamina per level 1-6 (gangland.exe 0x4ac8e0): running uses StaminaDecreaseN x 0.01 of it a second,
    // resting gives StaminaIncreaseN x 0.01 a second back (half of it while walking); the defaults are 0x4b4de0's
    std::array<float, 6> staminaIncrease{5, 7, 9, 11, 13, 15};
    std::array<float, 6> staminaDecrease{8, 5, 3, 2, 1, 1};
    std::array<int, 6> stealPercent{};         // StealPercentageN: a thief's share of a rival's liquor and ammunition
    // stealth (milestone 9D.8): StealthN hides a man from the other families, RevealStealthN finds hidden ones
    std::array<int, 6> stealth{}, revealStealth{};
    // the Bomber (milestone 9D.9, 0x4a2140): [Specials] PlaceBombTime / DisarmBombTime in ms; 0: he cannot
    int placeBombMs = 0, disarmBombMs = 0;
    // the Businessman and the Lawyer (milestone 9D.10, 0x4a2e80 / 0x4a69f0), [Specials]: inside a business it earns
    // InShopBoost more (1.0: double); sitting in the office every business of his family within BoostRange metres
    // InOfficeBoost more; BribeCost $ buys a civilian (0 = he cannot bribe)
    float boostRange = 0, inOfficeBoost = 0, inShopBoost = 0;
    int bribeCost = 0;
    std::string workerReplacement;              // [Properties] WorkerReplacement: who comes in to become this worker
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

    /// `skinned` (milestone V.2): every key frame is replaced by the type's recovered skin (character_skin.h) played on
    /// the same mesh - the gallery's side-by-side test of the skin; false if the skin cannot be made.
    bool Load(const std::string& id, const std::string& displayName, const std::string& directory, bool skinned = false);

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
    /// The model's rest pose as a one-frame animation (the recovered skin's rest pose when skinned).
    const CharacterAnimation* RestPose() const { return mRestPose.gpu.keyTimes.empty() ? nullptr : &mRestPose; }
    bool Skinned() const { return mSkinned; }
    /// The type's recovered skeleton (computed on first use and cached; null if it cannot be made).
    const CharacterSkin* Skin() const;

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
    bool LoadAnimations(const IniFile& ini, const std::string& animPath, const MeshSmoother& smoother,
                        const std::vector<float>& restPositions, const CharacterSkin* skin);

    std::string mId, mName, mDirectory;
    int mNumTextures = 1, mNumPoorTextures = 0;
    float mHeight = 1.8f;
    MorphMesh mMesh;
    std::vector<std::string> mMaterialTextures;   // as stored in the model
    std::vector<bool> mMaterialHidden;            // sockets and untextured helpers
    std::map<std::string, CharacterAnimation> mAnimations;
    CharacterAnimation mRestPose;
    bool mSkinned = false;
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
    /// Milestone V.2: the type's mesh played by its recovered skin instead of its vertex animation (a separate type
    /// object; the gallery's Skinned test). Null if unknown or the skin cannot be made.
    CharacterType* GetSkinned(const std::string& id);
    std::vector<std::string> Ids() const;
    /// The folder (with character.ini) and the display name of a type id. False if unknown.
    bool Find(const std::string& id, std::string& name, std::string& directory) const;
    /// Frees all GPU data (call before the GL context goes away).
    void Clear();
    /// Rounder meshes (character_smooth.h; settings.ini [Graphics] SmoothCharacters). Types that are loaded
    /// already keep their mesh: set it before the first Get().
    void SetSmoothModels(bool smooth) { mSmoothModels = smooth; }
    bool SmoothModels() const { return mSmoothModels; }

private:
    struct IndexEntry {
        std::string name, directory;
    };
    std::map<std::string, IndexEntry> mIndex;
    std::map<std::string, std::unique_ptr<CharacterType>> mTypes;   // null entry = failed to load; "<ID>#SKINNED" = GetSkinned
    bool mSmoothModels = true;
};

/// The engine-wide character library.
CharacterLibrary& GetCharacters();

/// text/characterproperties/general.ini [Balancing] (gangland.exe 0x4b4de0 -> 0x6ae228..0x6ae238), percent:
/// a crouching or fortifying man aims better (his aim error x SittingAccuracy / FortifyingAccuracy), and a
/// family's man takes less damage (x StandingArmor or SittingArmor, and x FortifyingArmor while he guards).
struct BalancingMultipliers {
    float sittingAccuracy = 100, sittingArmor = 100, standingArmor = 100;
    float fortifyingAccuracy = 100, fortifyingArmor = 100;
};
const BalancingMultipliers& Balancing();

}  // namespace reborn

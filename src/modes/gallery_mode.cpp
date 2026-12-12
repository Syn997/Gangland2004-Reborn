// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/gallery_mode.cpp - Scenario type "gallery": every character and car of the game on display
// =====================================================================================================
//  Characters stand in rows and cycle through their original animations; the cars below them turn
//  their wheels and steer, with lights at night.
//
//      [Gallery]
//      Characters   = all | HERO, COP, ...       which character types
//      Vehicles     = all | chrysler, mini, ...  which vehicle types ("" = none)
//      Position     = x,z                        first slot, metres
//      Spacing      = 2.2                        metres between characters
//      PerRow       = 12
//      CycleSeconds = 3.5                        time per animation
//      Animation    = die                        show only this animation ("" = cycle through them); a list
//                                                (walk, run, shoot, die) cycles through those a type has - a
//                                                word that is no state picks the first state starting with it;
//                                                "rest" is the model's rest pose
//      Skinned      = 1                          milestone V.2: each type twice side by side - its vertex
//                                                animation and the same mesh played by the recovered skin
//                                                (game/characters/character_skin.h)
//      Weapons      = 1                          the weapon a state names in the hands (default: = Skinned)
// =====================================================================================================
#include "app/game_mode.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/localization.h"
#include "game/characters/character_library.h"
#include "game/characters/weapons.h"
#include "game/campaign/scenario.h"
#include "game/world/vehicles.h"
#include "modes/view_helpers.h"
#include "render/scene/lighting.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>

namespace reborn {

class GalleryMode : public GameMode {
public:
    bool Start(GameContext& ctx) override {
        const IniFile& ini = ctx.scenario.ini;
        GetCharacters().Init();
        float origin[2] = {80, 80};
        ParseFloats(ini.Get("gallery", "position", "80,80"), origin, 2);
        mOrigin = Vec3(origin[0], 0, origin[1]);
        mSpacing = ini.GetFloat("gallery", "spacing", 2.2f);
        mPerRow = std::max(1, ini.GetInt("gallery", "perrow", 12));
        mCycleSeconds = std::max(0.5f, ini.GetFloat("gallery", "cycleseconds", 3.5f));

        mOnly = SplitList(ToLower(Trim(ini.Get("gallery", "animation"))));
        mSkinned = ini.GetInt("gallery", "skinned", 0) != 0;
        mWeapons = ini.GetInt("gallery", "weapons", mSkinned ? 1 : 0) != 0;
        AddCharacters(ini.Get("gallery", "characters", "all"));
        AddVehicles(ini.Get("gallery", "vehicles", ""), ctx.renderer.Models());
        LogInfo("Gallery: %zu characters, %zu vehicles", mEntries.size(), mCars.size());
        return !mEntries.empty() || !mCars.empty();
    }

    void Update(GameContext& ctx, float dt) override {
        mTime += dt;
        Renderer& r = ctx.renderer;
        r.characters.clear();
        r.dynamics.clear();
        r.lights.clear();
        for (size_t i = 0; i < mEntries.size(); ++i) {
            Entry& e = mEntries[i];
            for (int twin = 0; twin < (e.skinned ? 2 : 1); ++twin) {
                CharacterType* type = twin ? e.skinned : e.type;
                const CharacterAnimation* anim = nullptr;
                if (!e.animations.empty())
                    anim = CurrentAnimation(e) == "rest" ? type->RestPose() : type->Animation(CurrentAnimation(e));
                CharacterDraw d;
                d.mesh = &type->Mesh();
                d.animation = anim ? &anim->gpu : nullptr;
                d.animTime = std::fmod(mTime, mCycleSeconds);
                d.position = SlotPosition(i) + Vec3(twin ? mSpacing : 0.f, 0, 0);
                d.yaw = kPi * 0.5f;
                d.textures = &type->SkinTextures(e.skin, false, r.Textures());
                d.motion = MotionKey(MotionKind::Character, (int)(i * 2) + twin);
                r.characters.push_back(d);
                if (mWeapons && anim) AppendWeapon(r, *type, *anim, d, (int)(i * 2) + twin);
            }
        }
        const bool night = IsNight(ctx.clock.hour);
        for (Vehicle& car : mCars) {
            car.wheelSpin += dt * 3.f;                         // show the wheel layers turning
            car.steerAngle = std::sin(mTime * 0.8f) * 25.f;    // ... and steering
            car.AppendDraws(r.dynamics, night);
        }
    }

    void DrawHud(GameContext& ctx) override {
        Ui& ui = ctx.ui;
        const UiFont* font = ui.Font("impact", 17);
        for (size_t i = 0; i < mEntries.size(); ++i) {
            const Entry& e = mEntries[i];
            float x, y;
            if (!ProjectToCanvas(ctx, SlotPosition(i) + Vec3(0, e.type->Height() + 0.35f, 0), x, y)) continue;
            ui.TextCentered(font, e.type->Id(), x, y - 18, {1, 0.85f, 0.4f, 1}, 0.8f);
            if (!e.animations.empty())
                ui.TextCentered(font, CurrentAnimation(e), x, y - 4, {0.85f, 0.85f, 0.85f, 0.9f}, 0.7f);
            if (e.skinned && ProjectToCanvas(ctx, SlotPosition(i) + Vec3(mSpacing, e.type->Height() + 0.35f, 0), x, y))
                ui.TextCentered(font, Tr("skeleton"), x, y - 18, {0.5f, 0.9f, 1, 1}, 0.8f);
        }
    }

    std::string HelpLine() const override {
        return "Character gallery - every type cycles through its original animations  -  Esc menu";
    }

private:
    struct Entry {
        CharacterType* type;
        std::vector<std::string> animations;
        int skin;
        CharacterType* skinned = nullptr;   // Skinned = 1: the same type played by its recovered skin
    };

    /// The weapon the state names, in the hand(s) as the game puts it there (World::AppendWeaponDraw).
    void AppendWeapon(Renderer& r, const CharacterType& type, const CharacterAnimation& anim, const CharacterDraw& d, int id) {
        if (anim.weapon.empty()) return;
        const WeaponDef* weapon = GetWeapons().Get(anim.weapon);
        const GpuModel* model = weapon && !weapon->model.empty() ? r.Models().Get(weapon->model) : nullptr;
        const GpuLayer* gun = model ? model->Layer("weapon") : nullptr;
        if (!gun) return;
        const Mat4 body = Mat4::Translate(d.position) * Mat4::RotateY(d.yaw);
        for (int hand = 0; hand < std::min(2, anim.sockets); ++hand) {
            Mat4 grip;
            if (!type.HandTransform(anim, d.animTime, hand == 0, grip)) return;
            DynamicDraw w;
            w.model = model;
            w.layers = {gun};
            w.world = body * grip;
            w.motion = MotionKey(MotionKind::Weapon, id, hand);
            r.dynamics.push_back(w);
        }
    }

    // the interesting animations first, then up to 10 in total
    void AddCharacters(const std::string& list) {
        static const char* const kPreferred[] = {"idle", "walk", "run", "walk2", "hands", "idle_window", "dance", "die"};
        constexpr size_t kMaxAnimations = 10;
        const std::vector<std::string> ids = ToLower(list) == "all" ? GetCharacters().Ids() : SplitList(list);
        int skin = 0;
        for (const std::string& id : ids) {
            CharacterType* type = GetCharacters().Get(id);
            if (!type) continue;
            Entry e{type, {}, skin++};
            if (mSkinned) e.skinned = GetCharacters().GetSkinned(id);
            if (!mOnly.empty()) {
                const std::vector<std::string> names = type->AnimationNames();
                for (const std::string& wanted : mOnly) {
                    if (wanted == "rest" || type->HasAnimation(wanted)) {
                        e.animations.push_back(wanted);
                        continue;
                    }
                    for (const std::string& name : names)
                        if (name.compare(0, wanted.size(), wanted) == 0) {
                            e.animations.push_back(name);
                            break;
                        }
                }
                mEntries.push_back(std::move(e));
                continue;
            }
            for (const char* name : kPreferred)
                if (type->HasAnimation(name)) e.animations.push_back(name);
            for (const std::string& name : type->AnimationNames())
                if (e.animations.size() < kMaxAnimations &&
                    std::find(e.animations.begin(), e.animations.end(), name) == e.animations.end())
                    e.animations.push_back(name);
            mEntries.push_back(std::move(e));
        }
    }

    // cars in one row below the characters, side by side
    void AddVehicles(const std::string& list, ModelCache& models) {
        const std::vector<std::string> ids = ToLower(list) == "all" ? VehicleLibrary::AvailableIds() : SplitList(list);
        const int rows = ((int)mEntries.size() + mPerRow - 1) / mPerRow;
        const float rowZ = mOrigin.z + rows * mSpacing * kRowDepth + 1.5f;
        float x = 0;
        for (const std::string& id : ids) {
            VehicleType* type = GetVehicles().Get(id, models);
            if (!type) continue;
            Vehicle car;
            car.type = type;
            car.position = Vec3(mOrigin.x + x, 0, rowZ);
            car.yaw = kPi / 2;
            mCars.push_back(car);
            x += type->halfWidth * 2 + 2.2f;
        }
    }

    const std::string& CurrentAnimation(const Entry& e) const {
        return e.animations[(size_t)(mTime / mCycleSeconds) % e.animations.size()];
    }

    /// Where entry i stands (with Skinned its twin stands Spacing to the right, so slots are twice as far apart).
    Vec3 SlotPosition(size_t i) const {
        const float pitch = mSpacing * (mSkinned ? 2.f : 1.f);
        return mOrigin + Vec3((float)(i % mPerRow) * pitch, 0, (float)(i / mPerRow) * mSpacing * kRowDepth);
    }

    static constexpr float kRowDepth = 1.6f;   // rows are further apart than columns (labels)
    std::vector<Entry> mEntries;
    std::vector<Vehicle> mCars;
    std::vector<std::string> mOnly;
    bool mSkinned = false, mWeapons = false;
    Vec3 mOrigin;
    float mTime = 0, mCycleSeconds = 3.5f, mSpacing = 2.2f;
    int mPerRow = 12;
};

REBORN_REGISTER_GAME_MODE("gallery", GalleryMode);

}  // namespace reborn

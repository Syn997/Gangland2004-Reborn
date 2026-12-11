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
//      Animation    = die                        show only this animation ("" = cycle through them)
// =====================================================================================================
#include "app/game_mode.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/characters/character_library.h"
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

        mOnly = ToLower(Trim(ini.Get("gallery", "animation")));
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
            const CharacterAnimation* anim = e.animations.empty() ? nullptr : e.type->Animation(CurrentAnimation(e));
            CharacterDraw d;
            d.mesh = &e.type->Mesh();
            d.animation = anim ? &anim->gpu : nullptr;
            d.animTime = std::fmod(mTime, mCycleSeconds);
            d.position = SlotPosition(i);
            d.yaw = kPi * 0.5f;
            d.textures = &e.type->SkinTextures(e.skin, false, r.Textures());
            r.characters.push_back(d);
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
    };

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
            if (!mOnly.empty()) {
                if (type->HasAnimation(mOnly)) e.animations.push_back(mOnly);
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

    Vec3 SlotPosition(size_t i) const {
        return mOrigin + Vec3((float)(i % mPerRow) * mSpacing, 0, (float)(i / mPerRow) * mSpacing * kRowDepth);
    }

    static constexpr float kRowDepth = 1.6f;   // rows are further apart than columns (labels)
    std::vector<Entry> mEntries;
    std::vector<Vehicle> mCars;
    std::string mOnly;
    Vec3 mOrigin;
    float mTime = 0, mCycleSeconds = 3.5f, mSpacing = 2.2f;
    int mPerRow = 12;
};

REBORN_REGISTER_GAME_MODE("gallery", GalleryMode);

}  // namespace reborn

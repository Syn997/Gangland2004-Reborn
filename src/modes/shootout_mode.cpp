// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/shootout_mode.cpp - Type = shootout: a scripted cinematic fight, then the player takes over
// =====================================================================================================
//  Everything of the movement mode (units, enemies, open buildings, combat - see tactical_mode.h) plus
//  a small script in [Cinematic]. Times are seconds since the scenario started (real time, so slow
//  motion slows the fight but not the camera).
//
//      [Cinematic]
//      Letterbox  = 1                                   black bars while the script runs
//      Camera1    = 0, 70,40, -1.2,0.7,30               time, target x,z, yaw, pitch, distance
//      Camera2    = 6, 80,45, -1.6,1.1,18               ... smoothly blended from key to key
//      Caption1   = 0.5, 4, Little Italy, 1923.         time, seconds shown, text
//      Caption9   = end+1, 5, The restaurant is ours.   "end" = when the last enemy fell
//      Order1     = 1, Player*, moveto, 72,45, run      time, unit(s), action ...
//      Order2     = 6, Player1, attack, Enemy1
//      SlowMotion = 0.3, 1.5                            on the first kill: speed factor, real seconds
//      EndTime    = 30                                  the script ends at the latest here; otherwise when
//                                                       the last enemy fell (+4 s, or after the end captions)
//
//  Units: Player1, Player2 ... / Enemy1 ... in the order of [Units]; "Player*" / "Enemy*" = all.
//  Actions: moveto x,z[,run]   attack EnemyN|PlayerN   face degrees
//  Space skips the cinematic.
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"

#include "core/localization.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/campaign/scenario.h"
#include "render/scene/camera.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

namespace {
constexpr float kLetterboxHeight = 86.f;     // canvas units
constexpr float kLetterboxSlideSeconds = 1.2f;
constexpr float kEndAfterLastKill = 4.f;
constexpr float kCaptionFade = 0.6f;
}  // namespace

class ShootoutMode : public TacticalMode {
public:
    bool Start(GameContext& ctx) override {
        if (!TacticalMode::Start(ctx)) return false;
        LoadScript(ctx.scenario.ini);
        // slow motion when the first enemy falls
        auto previous = mWorld.onDeath;
        mWorld.onDeath = [this, previous](Agent& victim, Agent* killer) {
            if (previous) previous(victim, killer);
            if (victim.team == Team::Enemy && !mSlowMotionUsed && mScripted) {
                mSlowMotionUsed = true;
                mSlowMotionLeft = mSlowMotionSeconds;
            }
        };
        if (mScripted && !mCameraKeys.empty()) ApplyCamera(ctx, 0);
        return true;
    }

    void Update(GameContext& ctx, float dt) override {
        if (ctx.paused) {   // T.4: P holds the script and the slow motion too
            TacticalMode::Update(ctx, dt);
            return;
        }
        mScriptTime += dt;
        mSlowMotionLeft = std::max(0.f, mSlowMotionLeft - dt);
        if (mScripted) {
            RunOrders();
            if (!mCameraKeys.empty()) ApplyCamera(ctx, mScriptTime);
            if (mAllDownTime < 0 && AllEnemiesDown()) StartOutro();
            if (mScriptTime >= mEndTime || (mAllDownTime >= 0 && mScriptTime > mOutroEnd)) EndCinematic();
        }
        const bool bars = mScripted && mLetterboxEnabled;
        mLetterbox = std::clamp(mLetterbox + (bars ? dt : -dt) / kLetterboxSlideSeconds, 0.f, 1.f);
        TacticalMode::Update(ctx, dt);
    }

    bool HandleEvent(GameContext& ctx, const SDL_Event& e) override {
        if (mScripted && e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_SPACE) {
            EndCinematic();
            return true;
        }
        return TacticalMode::HandleEvent(ctx, e);
    }

    void DrawHud(GameContext& ctx) override {
        TacticalMode::DrawHud(ctx);
        Ui& ui = ctx.ui;

        // letterbox bars slide in and out (cover the full window width)
        if (mLetterbox > 0) {
            const float h = kLetterboxHeight * mLetterbox;
            const float bottomEdge = ui.VisibleTop() + ui.VisibleHeight();
            ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), h - ui.VisibleTop(), {0, 0, 0, 1});
            ui.Rect(ui.VisibleLeft(), Ui::kCanvasHeight - h, ui.VisibleWidth(), bottomEdge - (Ui::kCanvasHeight - h), {0, 0, 0, 1});
        }
        // captions, centred in the lower bar
        const UiFont* font = ui.Font("impact", 26);
        for (const Caption& c : mCaptions) {
            const float age = mScriptTime - c.time;
            if (age < 0 || age > c.duration) continue;
            const float alpha = std::min({1.f, age / kCaptionFade, (c.duration - age) / kCaptionFade});
            ui.TextCentered(font, c.text, 512, Ui::kCanvasHeight - 62, {1, 0.92f, 0.75f, alpha});
        }
        if (mScripted) {
            const UiFont* small = ui.Font("impact", 17);
            ui.Text(small, "SPACE: skip", ui.VisibleLeft() + ui.VisibleWidth() - 84, Ui::kCanvasHeight - 24, {0.6f, 0.6f, 0.6f, 0.8f * mLetterbox});
        }
    }

    std::string HelpLine() const override {
        return mScripted ? "" : TacticalMode::HelpLine();
    }
    bool CameraControlsEnabled() const override { return TacticalMode::CameraControlsEnabled() && !mScripted; }
    /// The cinematic has no saved-game support (it would start over); the scenario is only a few minutes.
    bool CanSave(std::string& reason) const override {
        reason = "Cinematic scenarios cannot be saved.";
        return false;
    }

protected:
    bool PlayerInputEnabled() const override { return !mScripted; }
    float TimeScale() const override { return mSlowMotionLeft > 0 ? mSlowMotionFactor : 1.f; }

private:
    struct CameraKey {
        float time;
        CameraStart camera;
    };
    struct Caption {
        float time, duration;
        std::string text;
        bool afterEnd = false;   // time counts from the moment the last enemy fell
    };
    struct Order {
        float time;
        std::string unit, action;
        std::vector<std::string> arguments;
        bool done = false;
    };

    void LoadScript(const IniFile& ini) {
        const IniFile::Section* section = ini.Find("cinematic");
        mScripted = section != nullptr;
        if (!section) return;
        mLetterboxEnabled = section->GetInt("letterbox", 1) != 0;
        mLetterbox = 0;
        mEndTime = section->GetFloat("endtime", 1e9f);
        float slow[2];
        if (ParseFloats(section->Get("slowmotion"), slow, 2) == 2) {
            mSlowMotionFactor = std::clamp(slow[0], 0.05f, 1.f);
            mSlowMotionSeconds = slow[1];
        }
        for (const auto& [key, value] : section->values) {
            if (StartsWith(key, "camera")) {
                float v[6];
                if (ParseFloats(value, v, 6) == 6) mCameraKeys.push_back({v[0], {v[1], v[2], v[3], v[4], v[5]}});
            } else if (StartsWith(key, "caption")) {
                // "time, duration, text that may contain commas"
                const size_t a = value.find(','), b = a == std::string::npos ? a : value.find(',', a + 1);
                if (b == std::string::npos) continue;
                Caption caption;
                const std::string when = ToLower(Trim(value.substr(0, a)));
                caption.afterEnd = StartsWith(when, "end");
                caption.time = caption.afterEnd ? (float)std::atof(when.c_str() + 3) : (float)std::atof(when.c_str());
                caption.duration = (float)std::atof(value.c_str() + a + 1);
                caption.text = Trim(value.substr(b + 1));
                if (caption.afterEnd) caption.time += 1e6f;   // not before the fight is over
                mCaptions.push_back(caption);
            } else if (StartsWith(key, "order")) {
                std::vector<std::string> parts = SplitList(value);
                if (parts.size() < 3) continue;
                Order order;
                order.time = (float)std::atof(parts[0].c_str());
                order.unit = parts[1];
                order.action = ToLower(parts[2]);
                order.arguments.assign(parts.begin() + 3, parts.end());
                mOrders.push_back(order);
            }
        }
        std::sort(mCameraKeys.begin(), mCameraKeys.end(), [](auto& a, auto& b) { return a.time < b.time; });
        LogInfo("Cinematic: %zu camera keys, %zu captions, %zu orders", mCameraKeys.size(), mCaptions.size(),
                mOrders.size());
    }

    /// The last enemy fell: schedule the end captions and the end of the cinematic.
    void StartOutro() {
        mAllDownTime = mScriptTime;
        mOutroEnd = mScriptTime + kEndAfterLastKill;
        for (Caption& c : mCaptions)
            if (c.afterEnd) {
                c.time = c.time - 1e6f + mScriptTime;
                mOutroEnd = std::max(mOutroEnd, c.time + c.duration + 0.5f);
            }
    }

    void EndCinematic() {
        if (!mScripted) return;
        mScripted = false;
        mSlowMotionLeft = 0;
        Say("Your turn - the gang is yours");
    }

    bool AllEnemiesDown() {
        if (mEnemyIds.empty()) return false;
        for (int id : mEnemyIds)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive) return false;
        return true;
    }

    /// Units an order addresses: "Player2" or all of a side with "Player*".
    std::vector<Agent*> UnitsFor(const std::string& unit) {
        std::vector<Agent*> result;
        const std::string name = ToLower(unit);
        if (name == "player*" || name == "enemy*") {
            for (int id : name == "player*" ? mPlayerIds : mEnemyIds)
                if (Agent* a = mWorld.FindAgent(id)) result.push_back(a);
        } else if (Agent* a = UnitByName(name)) {
            result.push_back(a);
        }
        return result;
    }

    void RunOrders() {
        for (Order& order : mOrders) {
            if (order.done || mScriptTime < order.time) continue;
            order.done = true;
            const std::vector<Agent*> units = UnitsFor(order.unit);
            int index = 0;
            for (Agent* a : units) {
                if (!a->alive) continue;
                if (order.action == "moveto" && order.arguments.size() >= 2) {
                    // several units: spread them a little around the point
                    const float angle = index * 2.39996f, radius = index == 0 ? 0.f : 0.9f * std::sqrt((float)index);
                    const Vec3 target((float)std::atof(order.arguments[0].c_str()) + std::cos(angle) * radius, 0,
                                      (float)std::atof(order.arguments[1].c_str()) + std::sin(angle) * radius);
                    const bool run = order.arguments.size() > 2 && ToLower(order.arguments[2]) == "run";
                    a->targetId = 0;   // like a player's move order: stop fighting and go
                    a->orderedAttack = false;
                    mWorld.MoveTo(*a, target, run);
                } else if (order.action == "attack" && !order.arguments.empty()) {
                    if (Agent* target = UnitByName(order.arguments[0])) mWorld.Attack(*a, *target, true);
                } else if (order.action == "face" && !order.arguments.empty()) {
                    a->yaw = (float)std::atof(order.arguments[0].c_str()) * kPi / 180.f;
                } else {
                    LogWarn("cinematic: unknown order '%s'", order.action.c_str());
                }
                ++index;
            }
        }
    }

    void ApplyCamera(GameContext& ctx, float time) {
        // find the keys around `time` and blend with an ease-in/ease-out curve
        const CameraKey* a = &mCameraKeys.front();
        const CameraKey* b = a;
        for (size_t i = 0; i + 1 < mCameraKeys.size(); ++i)
            if (time >= mCameraKeys[i].time) {
                a = &mCameraKeys[i];
                b = &mCameraKeys[i + 1];
            }
        float t = b->time > a->time ? std::clamp((time - a->time) / (b->time - a->time), 0.f, 1.f) : 0.f;
        if (time >= mCameraKeys.back().time) a = b = &mCameraKeys.back();
        t = t * t * (3 - 2 * t);
        auto mix = [t](float x, float y) { return x + (y - x) * t; };
        RtsCamera& cam = ctx.camera;
        cam.target = Vec3(mix(a->camera.x, b->camera.x), 0, mix(a->camera.z, b->camera.z));
        cam.yaw = a->camera.yaw + AngleDifference(a->camera.yaw, b->camera.yaw) * t;
        cam.pitch = mix(a->camera.pitch, b->camera.pitch);
        cam.distance = mix(a->camera.distance, b->camera.distance);
    }

    bool mScripted = false, mLetterboxEnabled = true, mSlowMotionUsed = false;
    float mScriptTime = 0, mEndTime = 1e9f, mAllDownTime = -1, mOutroEnd = 0, mLetterbox = 0;
    float mSlowMotionFactor = 0.3f, mSlowMotionSeconds = 0, mSlowMotionLeft = 0;
    std::vector<CameraKey> mCameraKeys;
    std::vector<Caption> mCaptions;
    std::vector<Order> mOrders;
};

REBORN_REGISTER_GAME_MODE("shootout", ShootoutMode);

}  // namespace reborn

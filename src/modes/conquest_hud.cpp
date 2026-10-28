// modes/conquest_hud.cpp - ConquestMode: what the player sees (see conquest_mode.h)
#include "modes/conquest_mode.h"
#include "modes/conquest_internal.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/boss_graph.h"
#include "game/character_library.h"
#include "game/economy.h"
#include "game/level.h"
#include "game/weapons.h"
#include "game/save_game.h"
#include "game/scenario.h"
#include "modes/view_helpers.h"
#include "render/camera.h"
#include "render/renderer.h"
#include "script/original_api.h"
#include "script/original_runtime.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <set>
#include <type_traits>

namespace reborn {

using namespace conquest;

void ConquestMode::QueueMarkers(GameContext& ctx) {
    const GpuModel* marker = ctx.renderer.Models().Get(kMarkerModel);
    if (!marker) return;
    auto add = [&](const Vec3& p, const Vec3& tint) {
        DynamicDraw d;
        d.model = marker;
        for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
        d.world = Mat4::Translate(p + Vec3(0, 0.1f, 0)) * Mat4::Scale(1.4f + 0.4f * std::sin(mRealTime * 4.f));
        d.blend = BlendMode::Additive;
        d.emissive = 1;
        d.tint = tint;
        ctx.renderer.dynamics.push_back(d);
    };
    for (int id : mContracts)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive) add(a->position, Vec3(1.f, 0.25f, 0.2f));
    if (UnderBoss() && BossWaiting())   // "I need to talk to you."
        if (const Agent* boss = BossAgent()) add(boss->position, Vec3(1.f, 0.85f, 0.3f));
    while (!mAlerts.empty() && mRealTime - mAlerts.front().shownAt > 2.5f) mAlerts.pop_front();
    for (const Alert& alert : mAlerts) add(alert.position, Vec3(0.3f, 0.55f, 1.f));
    for (int building : mBuildingMarkers) {
        Vec3 door;
        if (ctx.level.BuildingEntrance(building, door)) add(door, Vec3(1.f, 0.8f, 0.2f));
    }
}

void ConquestMode::FillHud(GameContext& ctx, HudState& state) {
    TacticalMode::FillHud(ctx, state);
    // bottom right: the boss (while you work for him) and what he wants from you
    const bool underBoss = UnderBoss();
    if (underBoss) state.bossPortrait = mPortrait;
    state.infoLine = underBoss && BossWaiting() ? "I need to talk to you." : mDescription;
    // the phone only shows while it rings (as the boss: a leader in your safehouse answers it)
    state.phoneRinging = !underBoss && !mCalls.empty() && !Modal();
    // the scripts' messages (fw.onscreenmessage), 5 seconds each
    for (const Message& m : mMessages) {
        const float age = mRealTime - m.shownAt;
        if (age <= 5) state.messages.push_back({m.text, std::min(1.f, (5 - age) / 0.6f)});
    }
}

void ConquestMode::DrawTimer(GameContext& ctx) {
    // the safehouse countdown: 5 minutes to take one back
    if (const ScriptFamily& you = mFamilies.front(); you.safehouseLostAt >= 0 && !you.lost) {
        const int left = (int)std::max(0.f, kSafehouseGraceSeconds - (mGameTime - you.safehouseLostAt));
        char text[64];
        std::snprintf(text, sizeof text, "SAFEHOUSE LOST  %d:%02d", left / 60, left % 60);
        ctx.ui.Rect(512 - 150, 120, 300, 34, {0, 0, 0, 0.6f});
        ctx.ui.TextCentered(ctx.ui.Font("impact", 25), text, 512, 123, {1, 0.3f, 0.25f, 1});
    }
    if (!mTimer.on) return;
    const float elapsed = mGameTime - mTimer.startedAt;
    const int seconds = (int)std::max(0.f, mTimer.countUp ? elapsed : mTimer.seconds - elapsed);
    char text[16];
    std::snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
    const bool hurry = !mTimer.countUp && seconds < 30;
    ctx.ui.Rect(512 - 60, 80, 120, 36, {0, 0, 0, 0.6f});
    ctx.ui.TextCentered(ctx.ui.Font("impact", 29), text, 512, 82,
                        hurry ? UiColor{1, 0.3f, 0.25f, 1} : UiColor{1, 0.85f, 0.35f, 1});
}

void ConquestMode::DrawCall(GameContext& ctx) {
    Ui& ui = ctx.ui;
    // the original telephone dialog (512 x 256): picture window left, text window right
    const float scale = 1.5f, w = 512 * scale, h = 256 * scale;
    const float x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 70;
    ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), {0, 0, 0, 0.35f});
    ui.Draw(ui.Image(kPhoneDialog), x, y, w, h);
    if (const UiImage* portrait = ui.Image(mPortrait)) ui.Draw(portrait, x + 22 * scale, y + 100 * scale, 160 * scale, 128 * scale * 1.25f / 1.25f);
    ui.Text(ui.Font("impact", 26), mBossName, x + 214 * scale, y + 30 * scale, {1, 0.82f, 0.38f, 1});
    ui.TextBox(ui.Font(GetFontTable().Get("NPCDialog", "Texts")), mOpenCall.text, x + 214 * scale, y + 58 * scale, 276 * scale,
               {0.92f, 0.95f, 0.98f, 1}, 0.8f);
    // buttons below the dialog (the original button art)
    auto button = [&](const std::string& label, float bx) {
        const float bw = 256, bh = 40, by = y + h + 10;
        const bool hover = ui.Hover(bx, by, bw, bh);
        ui.Draw(ui.Image(kPhoneButton), bx, by, bw, bh, hover ? UiColor{1, 1, 1, 1} : UiColor{0.8f, 0.8f, 0.8f, 1});
        ui.TextCentered(ui.Font("impact", 22), label, bx + bw * 0.5f, by + 8, hover ? UiColor{1, 0.9f, 0.5f, 1} : UiColor{1, 1, 1, 1});
        return hover && ui.Clicked();
    };
    if (mOpenCall.withOk) {
        if (button("I'M ON IT!", 512 - 266)) CloseCall(true);
        else if (button("LATER", 512 + 10)) CloseCall(false);
    } else if (button("OK", 512 - 128)) {
        CloseCall(false);
    }
}

void ConquestMode::DrawSplash(GameContext& ctx) {
    Ui& ui = ctx.ui;
    ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), {0, 0, 0, 0.85f});
    const UiFont* headline = ui.Font("impact", 29);
    const UiFont* body = ui.Font(GetFontTable().Get("SplashScreen", "Text"));
    if (mEnd.active) {
        if (const UiImage* banner = ui.Image(mEnd.won ? kWinBanner : kLoseBanner)) ui.Draw(banner, 512 - 384, 190, 768, 192);
        ui.TextCentered(headline, mEnd.won ? "CHAPTER COMPLETE" : "CHAPTER LOST", 512, 400, {1, 0.82f, 0.35f, 1});
        if (!mEnd.reason.empty()) ui.TextCentered(ui.Font("impact", 23), mEnd.reason, 512, 444, {0.95f, 0.93f, 0.88f, 1});
        ui.TextCentered(ui.Font("impact", 19), "CLICK TO RETURN TO THE MENU", 512, 500, {1, 0.85f, 0.4f, 0.8f});
        if (ui.Clicked() && mRealTime - mModalOpened > 0.5f) mContext->returnToMenu();
        return;
    }
    if (const UiImage* image = mSplash.image.empty() ? nullptr : ui.Image(mSplash.image))
        ui.Draw(image, 0, 0, Ui::kCanvasWidth, Ui::kCanvasHeight, {}, 0, 0, 1, 768.f / 1024.f);
    ui.Rect(40, 480, 944, 236, {0, 0, 0, 0.62f});
    float ty = 494;
    if (!mSplash.headline.empty()) {
        ui.Text(headline, mSplash.headline, 64, ty, {1, 0.78f, 0.32f, 1});
        ty += 40;
    }
    ui.TextBox(body, mSplash.text, 64, ty, 896, {0.95f, 0.93f, 0.88f, 1}, 0.95f);
    ui.TextCentered(ui.Font("impact", 21), "CLICK TO CONTINUE", 512, 730, {1, 0.85f, 0.4f, 1});
    if (ui.Clicked() && mRealTime - mModalOpened > 0.4f) mSplash = Splash{};
}

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// modes/conquest/conquest_hud.cpp - ConquestMode: what the player sees (see conquest_mode.h)
#include "modes/conquest/conquest_mode.h"
#include "modes/conquest/conquest_internal.h"

#include "audio/audio.h"
#include "core/original_text.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/localization.h"
#include "core/strings.h"
#include "game/families/boss_graph.h"
#include "game/characters/character_library.h"
#include "game/economy/economy.h"
#include "game/city/level.h"
#include "game/characters/weapons.h"
#include "game/campaign/save_game.h"
#include "game/campaign/scenario.h"
#include "modes/view_helpers.h"
#include "render/scene/camera.h"
#include "render/renderer.h"
#include "script/original_api.h"
#include "script/original_runtime.h"
#include "hud/npc_dialog.h"
#include "hud/splash_screen.h"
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
    // the talk dialog shows the boss's live portrait
    if (mOpenCall.active)
        if (const Agent* boss = mOpenCall.speaker ? mWorld.FindAgent(mOpenCall.speaker) : UnderBoss() ? BossAgent() : nullptr)
            mWorld.AppendPortrait(ctx.renderer, *boss);
    const GpuModel* marker = ctx.renderer.Models().Get(kMarkerModel);
    if (!marker) return;
    auto add = [&](const Vec3& p, const Vec3& tint) {
        DynamicDraw d;
        d.model = marker;
        for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
        d.world = Mat4::Translate(p + Vec3(0, 0.1f, 0)) * Mat4::Scale(1.4f + 0.4f * std::sin(mRealTime * 4.f));
        d.blend = BlendMode::Additive;
        d.emissive = 1;
        d.marker = true;
        d.tint = tint;
        ctx.renderer.dynamics.push_back(d);
    };
    for (int id : mContracts)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive) add(a->position, Vec3(1.f, 0.25f, 0.2f));
    if (UnderBoss() && BossWaiting())   // he wants to talk to you
        if (const Agent* boss = BossAgent()) add(boss->position, Vec3(1.f, 0.85f, 0.3f));
    if (const Agent* boss = BriefingBoss()) add(boss->position, Vec3(1.f, 0.85f, 0.3f));   // the ally you should talk to
    while (!mAlerts.empty() && mRealTime - mAlerts.front().shownAt > 2.5f) mAlerts.pop_front();
    for (const Alert& alert : mAlerts) add(alert.position, Vec3(0.3f, 0.55f, 1.f));
    // the job's buildings: the original's green arrows (Building_marker.mmo) in front of the door. The model's two
    // arrows lie 2-3.7 m in front of its origin (-Z) and point back at it: the origin goes on the door, -Z out
    if (const GpuModel* arrows = ctx.renderer.Models().Get(kBuildingMarkerModel))
        for (int building : mBuildingMarkers) {
            Vec3 outside;
            if (!ctx.level.BuildingEntrance(building, outside)) continue;
            const Vec3 centre = ctx.level.Buildings()[building].centre;
            Vec3 out(outside.x - centre.x, 0, outside.z - centre.z);
            out = out * (1.f / std::max(0.001f, Length(out)));
            const Vec3 door = outside - out * kBuildingMarkerDoorDistance;
            DynamicDraw d;
            d.model = arrows;
            for (const GpuLayer& layer : arrows->layers) d.layers.push_back(&layer);
            // gangland.exe 0x4e3310: 3 m up, pulsing in size: sin(time * 5) * 0.2 + 1.1
            const float pulse = std::sin(mRealTime * 5.f) * 0.2f + 1.1f;
            d.world = Mat4::Translate(door + Vec3(0, 3.f, 0)) * Mat4::RotateY(std::atan2(-out.x, -out.z)) *
                      Mat4::Scale(pulse);
            d.emissive = 0.6f;
            ctx.renderer.dynamics.push_back(d);
        }
}

void ConquestMode::AppendMinimapMarkers(GameContext& ctx, std::vector<Minimap::Marker>& markers) {
    using Kind = Minimap::MarkerKind;
    TacticalMode::AppendMinimapMarkers(ctx, markers);   // the favour's targets
    // Reborn: the boss who wants to talk to you (the original says so in the info line only, text 0x694db0 at
    // 0x57f70d) gets the blue ring on the minimap and the city map, so that he can be found for his jobs
    if (const Agent* boss = UnderBoss() && BossWaiting() ? BossAgent() : nullptr)
        markers.push_back({boss->position, Kind::Favor});
    if (const Agent* boss = BriefingBoss()) markers.push_back({boss->position, Kind::Favor});
    // 0x464a5e: the minimap marks every player's home with the boss marker in the player's colour (Family+0x110,
    // Minimap::PlayerColour) - for every player whose capo lives (0x464a60 / 0x464a6f); your own only while you
    // have a safehouse (0x464a8b -> 0x4f6520), an allied family's always, and with the level's [Misc]
    // ShowPlayersOnMinimap (0x5b081b -> minimap+0x507, read at 0x464af9) every rival's; not on the hard difficulty
    // (0x5b085c: SinglePlayerDifficulty 3 clears the flag). The place (0x4f6590): the family's safehouse at
    // building (5, 10), without one its capo (or his car), else the map's centre - Reborn leaves that last one out.
    const bool showRivals = ctx.level.Info().GetInt("misc", "showplayersonminimap", 0) != 0 && ctx.difficulty != 2;
    const bool everyHome = showRivals || mSeeEverything;
    const Economy* economy = ActiveEconomy();
    for (const ScriptFamily& f : mFamilies) {
        const bool you = f.id == 0;
        if (f.lost || (!you && !everyHome && !mWorld.Relations().Allied(0, f.id))) continue;
        const Agent* capo = mWorld.FindAgent(f.F().capo);
        if (!capo || !capo->alive) continue;
        int safehouse = -1;   // 0x4f6520: the first business of the family's that is a safehouse (type 1)
        if (economy)
            for (const Business& b : economy->Businesses())
                if (b.owner == f.id && b.kind == BusinessKind::Safehouse && b.front >= 0) {
                    safehouse = b.front;
                    break;
                }
        if (you && safehouse < 0) continue;
        Vec3 home;
        bool found = safehouse >= 0 && ctx.level.BuildingToWorld(safehouse, 5, 10, home);
        if (!found && !capo->removed) {
            home = capo->position;
            found = true;
        }
        if (!found) continue;
        Minimap::Marker marker{home, Kind::Boss};
        Minimap::PlayerColour(f.F().color, marker.r, marker.g, marker.b);
        marker.family = f.id;
        markers.push_back(marker);
    }
    for (const Alert& alert : mAlerts) markers.push_back({alert.position, Kind::Alert});
    for (int id : mContracts)
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive) markers.push_back({a->position, Kind::Alert});
    for (const Agent& a : mWorld.Agents())   // Q.9: the bounties
        if (a.contractBy >= 0 && a.alive && !mContracts.count(a.id)) markers.push_back({a.position, Kind::Alert});
    for (int building : mBuildingMarkers) {
        Vec3 door;
        if (ctx.level.BuildingEntrance(building, door)) markers.push_back({door, Kind::Prospect});
    }
}

bool ConquestMode::HasSafehouse() {
    // 0x4f6520: a business of your family's that is a safehouse
    if (Economy* economy = ActiveEconomy())
        for (const Business& b : economy->Businesses())
            if (b.owner == mFamilies.front().id && b.kind == BusinessKind::Safehouse) return true;
    return false;
}

void ConquestMode::FillHud(GameContext& ctx, HudState& state) {
    TacticalMode::FillHud(ctx, state);
    // bottom right: the boss (while you work for him) and what he wants from you
    const bool underBoss = UnderBoss();
    if (underBoss) state.bossPortrait = mPortrait;
    // the boss view lists the running job's mission.setdescription line (0x481493 -> 0x5a1f90, set at 0x5a4bf0);
    // fw.setobjective goes to the in-game menu (0x588bf0), which Reborn's pause menu shows
    const std::string& jobLine = mFamilies.front().description;
    state.infoLine = underBoss && BossWaiting() ? OriginalText(text::kNeedToTalk) : mJobHandle ? jobLine
                     : BriefingBoss() ? mDescription : std::string();
    // the phone only shows while it rings (as the boss: a leader in your safehouse answers it)
    state.phoneRinging = !underBoss && !mCalls.empty() && !Modal() && !mReceiverOff;
    // the original's frame (gangland.exe 0x5bc2ef): with a safehouse, boss modes NOBOSS and WAR show the TelephoneView
    // (the golden phone, "Tasks:" and your running jobs) where the boss's portrait was; the others the boss's view
    if (TelephoneView()) {
        state.bossPhone = true;
        state.phoneOffHook = mOpenCall.active || mReceiverOff;
        state.infoLine.clear();   // fw.setobjective is not on this panel - the in-game menu shows it (0x588bf0)
        // the panel lists the descriptions of your running missions (0x4fd870, mission.setdescription); Reborn runs
        // one job at a time
        if (mJobHandle && !mFamilies.front().description.empty()) state.tasks.push_back(mFamilies.front().description);
        else if (BriefingBoss()) state.tasks.push_back(mDescription);
    }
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
        std::snprintf(text, sizeof text, "%s  %d:%02d", Tr("SAFEHOUSE LOST").c_str(), left / 60, left % 60);
        ctx.ui.Rect(512 - 150, 120, 300, 34, {0, 0, 0, 0.6f});
        ctx.ui.TextCentered(ctx.ui.Font("impact", 25), text, 512, 123, {1, 0.3f, 0.25f, 1});
    }
    if (!mTimer.on) return;
    const float elapsed = mGameTime - mTimer.startedAt;
    const int seconds = (int)std::max(0.f, mTimer.countUp ? elapsed : mTimer.seconds - elapsed);
    char text[32];
    std::snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
    const bool hurry = !mTimer.countUp && seconds < 30;
    ctx.ui.Rect(512 - 60, 80, 120, 36, {0, 0, 0, 0.6f});
    ctx.ui.TextCentered(ctx.ui.Font("impact", 29), text, 512, 82,
                        hurry ? UiColor{1, 0.3f, 0.25f, 1} : UiColor{1, 0.85f, 0.35f, 1});
}

void ConquestMode::DrawCall(GameContext& ctx) {
    // the original telephone dialog: the boss's live portrait left, his words right, text 0x694e28
    NpcDialog dialog;
    if (const Agent* boss = UnderBoss() ? BossAgent() : nullptr) dialog.portraitTexture = ctx.renderer.PortraitTexture(boss->id);
    dialog.portraitImage = mPortrait;
    dialog.name = mBossName;
    dialog.text = Tr(mOpenCall.text);
    if (const Agent* ally = mOpenCall.speaker ? mWorld.FindAgent(mOpenCall.speaker) : nullptr) {
        dialog.portraitTexture = ctx.renderer.PortraitTexture(ally->id);
        dialog.portraitImage.clear();
        dialog.name = Tr(ally->name);
    }
    // face to face there is only the accept button (the original's dialog, screenshot 2026-10-26); the telephone of a
    // boss of his own family offers LATER as well
    if (mOpenCall.withOk) dialog.buttons = UnderBoss() ? std::vector<std::string>{OriginalText(text::kOnIt)}
                                                      : std::vector<std::string>{OriginalText(text::kOnIt), Tr("LATER")};
    else dialog.buttons = {"OK"};
    const int clicked = DrawNpcDialog(HudBoxes(), dialog);
    if (clicked == 0) CloseCall(mOpenCall.withOk);
    else if (clicked == 1) CloseCall(false);
}

void ConquestMode::DrawSplash(GameContext& ctx) {
    Ui& ui = ctx.ui;
    ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), {0, 0, 0, 0.85f});
    if (mEnd.active) {
        const UiFont* headline = ui.Font("impact", 29);
        if (const UiImage* banner = ui.Image(mEnd.won ? kWinBanner : kLoseBanner)) ui.Draw(banner, 512 - 384, 190, 768, 192);
        ui.TextCentered(headline, Tr(mEnd.won ? "CHAPTER COMPLETE" : "CHAPTER LOST"), 512, 400, {1, 0.82f, 0.35f, 1});
        if (!mEnd.reason.empty()) ui.TextCentered(ui.Font("impact", 23), Tr(mEnd.reason), 512, 444, {0.95f, 0.93f, 0.88f, 1});
        ui.TextCentered(ui.Font("impact", 19), Tr("CLICK TO RETURN TO THE MENU"), 512, 500, {1, 0.85f, 0.4f, 0.8f});
        if (ui.Clicked() && mRealTime - mModalOpened > 0.5f) mContext->returnToMenu();
        return;
    }
    // the original's splash screen (any click goes on, like START)
    DrawSplashScreen(ui, {mSplash.image, Tr(mSplash.headline), Tr(mSplash.text), true, OriginalText(text::kGoOn)});
    if (ui.Clicked() && mRealTime - mModalOpened > 0.4f) mSplash = Splash{};
}

// Milestone 10.5: the win / lose window of a skirmish (gangland.exe 0x4823f0 builds it: 512 x 141 in the middle of the
// screen, fonts.ini [WinLose] Text = 29 Impact over winlarge.png / loselarge.png; 0x482910 runs it). It does not
// stop the game; the reason is the text of World::UpdateWinningCriteria.
void ConquestMode::UpdateWinLose() {
    if (!mWinLose.active) return;
    const float t = mRealTime - mWinLose.shownAt;
    if (mWinLose.slams == 0 && t > 3.f) {
        GetAudio().PlaySound(kSlamSounds[0], 1.f);
        mWinLose.slams = 1;
        mShakeUntil = mRealTime + kShakeSeconds;
    }
    if (mWinLose.slams == 1 && t > 4.f) {
        GetAudio().PlaySound(kSlamSounds[1], 1.f);
        mWinLose.slams = 2;
        mShakeUntil = mRealTime + kShakeSeconds;
    }
    if (t > 4.f + kWinLoseSeconds) mWinLose.active = false;   // single player: gone 10 s after the second slam
}

void ConquestMode::UpdateShake(GameContext& ctx) {
    // gangland.exe shakes the camera with each slam (0x4827c0); Reborn: 0.4 s, up to 0.25 m, dying away
    const float left = mShakeUntil - mRealTime;
    if (left <= 0) return;   // TacticalMode::Update set it (T.6: a crash's shake, else none)
    const float amount = 0.25f * left / kShakeSeconds;
    ctx.camera.shake = Vec3(mRandom.Range(-amount, amount), mRandom.Range(-amount, amount) * 0.5f, mRandom.Range(-amount, amount));
}

void ConquestMode::DrawWinLose(GameContext& ctx) {
    if (!mWinLose.active) return;
    Ui& ui = ctx.ui;
    const float w = 512, x = (Ui::kCanvasWidth - w) * 0.5f, y = (Ui::kCanvasHeight - 141) * 0.5f;
    if (!mWinLose.reason.empty())
        ui.TextCentered(ui.Font("impact", 29), Tr(mWinLose.reason), x + w * 0.5f, y - 10, {0, 1, 1, 1});
    if (const UiImage* banner = ui.Image(mWinLose.won ? kWinBanner : kLoseBanner)) ui.Draw(banner, x, y + 45, 512, 128);
}

}  // namespace reborn

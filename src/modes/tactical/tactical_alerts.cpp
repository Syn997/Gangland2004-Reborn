// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_alerts.cpp - The alert history (milestone T.8, a part of TacticalMode)
// =====================================================================================================
//  The original shows an alert only as a pulsing ring on the minimap for a moment (the scripts' ui.addbluealert:
//  a business attacked, a building taken; the Chief of Police waiting in your safehouse), so one missed is gone.
//  Reborn keeps them: the last 20, newest first, with the time and the message shown with it.
//
//      ConquestMode::HostAlert / MinimapAlert  ->  RecordAlert(where)      the same place within 30 s: one line
//      Say / the scripts' messages             ->  NoteAlertText(text)     a message 3 s before or 2 s after names it
//      Reborn's own: a business of yours (owned or extorted) under attack - its store manager, its muscle, your
//      guards or your men in it hit by a man not of your family (World::onHit): "<business> is under attack!" on the
//      message line, a red ring on the minimap for 4 s after the last hit, a line in the list (the original has no
//      such alert: its scripts only mark the jobs' targets and the Chief of Police)
//      key L (Keys and mouse: "Alert history") or the button under the minimap: the list; a click on a line: the
//      camera goes there (the list stays open)
//
//  The list lives as long as the game runs (it is not saved: what it shows is about the last minutes).
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "core/localization.h"
#include "core/log.h"
#include "render/scene/camera.h"
#include "ui/ui.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <string>

namespace reborn {

using namespace tactical;

namespace {

constexpr size_t kAlertHistory = 20;
constexpr float kSamePlace = 25.f;       // metres: an alert this close to a recent one adds to its line ...
constexpr float kSameAlert = 30.f;       // ... if that one is at most this many seconds old
constexpr float kNoteBefore = 3.f;       // a message this many seconds before an alert names it ...
constexpr float kNoteAfter = 2.f;        // ... or one this many seconds after it
constexpr float kPlaceDistance = 40.f;   // "near <business>" within this many metres of its door
constexpr float kOwnAlertSeconds = 4.f;  // Reborn's own alert pulses on the minimap this long after the last hit

}  // namespace

void TacticalMode::RecordAlert(const Vec3& where, const std::string& text, bool own) {
    for (size_t i = 0; i < mAlertLog.size(); ++i) {
        AlertEntry& e = mAlertLog[i];
        if (mWorldTime - e.at > kSameAlert || DistanceXZ(e.position, where) > kSamePlace) continue;
        e.at = mWorldTime;   // the same alert again (the Chief of Police's every 2 s): one line, to the top
        e.position = where;
        if (e.text.empty()) e.text = text;
        std::rotate(mAlertLog.begin(), mAlertLog.begin() + (std::ptrdiff_t)i, mAlertLog.begin() + (std::ptrdiff_t)i + 1);
        return;
    }
    AlertEntry entry;
    entry.position = where;
    entry.at = mWorldTime;
    entry.own = own;
    entry.text = text;
    if (text.empty() && mWorldTime - mAlertNoteAt <= kNoteBefore) entry.text = mAlertNote;
    mAlertLog.insert(mAlertLog.begin(), entry);
    if (mAlertLog.size() > kAlertHistory) mAlertLog.resize(kAlertHistory);
    LogInfo("alert at %.0f, %.0f: %s", where.x, where.z, entry.text.empty() ? "-" : entry.text.c_str());
}

void TacticalMode::NoteAlertText(const std::string& text) {
    if (text.empty()) return;
    mAlertNote = text;
    mAlertNoteAt = mWorldTime;
    if (!mAlertLog.empty() && mAlertLog.front().text.empty() && mWorldTime - mAlertLog.front().at <= kNoteAfter)
        mAlertLog.front().text = text;
}

void TacticalMode::AlertIfBusinessAttacked(const Agent& victim, const Agent& attacker) {
    Economy* economy = ActiveEconomy();
    if (!economy || attacker.team == Team::Player || Economy::FamilyOf(attacker) == kPlayerFamily || !victim.alive) return;
    // the business: his own (store manager, muscle, your guard), else the one he stands in
    Business* b = economy->ManagedBy(victim.id);
    if (!b && victim.Muscle() && victim.muscleOf < (int)economy->Businesses().size()) b = &economy->Businesses()[(size_t)victim.muscleOf];
    if (!b && victim.guardOf >= 0 && victim.guardOf < (int)economy->Businesses().size()) b = &economy->Businesses()[(size_t)victim.guardOf];
    if (!b && victim.team == Team::Player) b = economy->At(victim.position);
    if (!b || b->destroyed || (b->owner != kPlayerFamily && b->extortioner != kPlayerFamily)) return;
    // a line of its own once in kSameAlert seconds (RecordAlert adds the further hits to it, without a message)
    const bool known = std::any_of(mAlertLog.begin(), mAlertLog.end(), [&](const AlertEntry& e) {
        return mWorldTime - e.at <= kSameAlert && DistanceXZ(e.position, b->entrance) <= kSamePlace;
    });
    const std::string text = TrF("%1 is under attack!", {Tr(b->Name())});
    RecordAlert(b->entrance, text, true);
    if (!known) Say(text);
}

void TacticalMode::AppendOwnAlerts(std::vector<Minimap::Marker>& markers) const {
    for (const AlertEntry& e : mAlertLog)
        if (e.own && mWorldTime - e.at < kOwnAlertSeconds) markers.push_back({e.position, Minimap::MarkerKind::Alert});
}

std::string TacticalMode::AlertPlace(const Vec3& where) {
    Economy* economy = ActiveEconomy();
    if (!economy) return "";
    const Business* best = nullptr;
    float bestDistance = kPlaceDistance;
    for (const Business& b : economy->Businesses())
        if (const float d = DistanceXZ(b.entrance, where); d < bestDistance) {
            bestDistance = d;
            best = &b;
        }
    return best ? Tr(best->Name()) : std::string();
}

void TacticalMode::DrawAlertHistory(GameContext& ctx) {
    Ui& ui = ctx.ui;
    // right under the minimap, its right edge at the button's (the goods' column stays free)
    const HudLayout::CanvasRect button = mHud.Layout().ToCanvas(mHud.Layout().Box("AlertButton"));
    const float rowHeight = 20.f, w = 460.f;
    const size_t rows = std::max<size_t>(1, mAlertLog.size());
    const float h = std::max(104.f, 64.f + rowHeight * (float)rows);   // the window's top and bottom pieces are 40 each
    const float x = std::max(ui.VisibleLeft() + 4.f, button.x + button.w - w);
    const float y = std::min(button.y + button.h + 6.f, ui.VisibleTop() + ui.VisibleHeight() - h - 4.f);
    mAlertRect = {x, y, w, h};
    // the original's window pieces (stats/, as the man's info window)
    const std::string stats = "data/user_interface/stats/";
    const float u = w / 1024.f;
    ui.Draw(ui.Image(stats + "top_window.png"), x, y, w, 40, {}, 0, 0, u, 40.f / 64.f);
    ui.Draw(ui.Image(stats + "middle_window.png"), x, y + 40, w, h - 80, {}, 0, 0, u, 1);
    ui.Draw(ui.Image(stats + "bottom_window.png"), x, y + h - 40, w, 40, {}, 0, 0, u, 40.f / 64.f);
    const UiFont* title = ui.Font("impact", 22);
    const UiFont* font = ui.Font("impact", 17);
    const UiColor gold{1, 0.82f, 0.35f, 1}, white{0.95f, 0.93f, 0.88f, 1}, dim{0.7f, 0.75f, 0.78f, 1};
    ui.Text(title, "The last alerts", x + 18, y + 9, gold);
    const float cx = x + w - 32, cy = y + 12;   // close (profileclosewindow2.png)
    const bool closeHover = ui.Pressable(cx - 4, cy - 4, 24, 24);
    ui.Draw(ui.Image("data/user_interface/preplay/profileview/profileclosewindow2.png"), cx, cy, 16, 16,
            closeHover ? UiColor{1, 1, 1, 1} : UiColor{0.8f, 0.8f, 0.8f, 1});
    if (closeHover && ui.Clicked()) mAlertListOpen = false;
    if (mAlertLog.empty()) {
        ui.Text(font, "No alerts yet", x + 18, y + 46, dim);
        return;
    }
    const float timeWidth = 58.f, textX = x + 18 + timeWidth, textWidth = w - 36 - timeWidth;
    float row = y + 44;
    for (const AlertEntry& e : mAlertLog) {
        const bool hover = ui.Pressable(x + 10, row, w - 20, rowHeight);
        if (hover) ui.Rect(x + 10, row, w - 20, rowHeight, {1, 0.82f, 0.35f, 0.18f});
        if (hover && ui.Clicked()) {
            ctx.camera.LookAtMan(e.position);
            mMarker = e.position;   // the order marker shows the place for a moment
            mMarkerTime = mTime;
            mMarkerTint = Vec3(1.f, 0.35f, 0.3f);
        }
        // how long ago (world time: it stands still while the game is paused)
        const int ago = std::max(0, (int)(mWorldTime - e.at));
        char when[32];
        std::snprintf(when, sizeof when, "%d:%02d", ago / 60, ago % 60);
        ui.TextRaw(font, when, x + 18, row + 1, dim);
        std::string text = e.text.empty() ? Tr("Alert") : Tr(e.text);
        if (const std::string place = AlertPlace(e.position); !place.empty() && text.find(place) == std::string::npos)
            text += "  -  " + TrF("near %1", {place});
        if (ui.TextWidthRaw(font, text) > textWidth) {   // cut to the line
            while (text.size() > 1 && ui.TextWidthRaw(font, text + "...") > textWidth) text.pop_back();
            text += "...";
        }
        ui.TextRaw(font, text, textX, row + 1, hover ? gold : white);
        row += rowHeight;
    }
}

}  // namespace reborn

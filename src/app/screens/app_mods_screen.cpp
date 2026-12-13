// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_mods_screen.cpp - the MODS screen and the host of the mods' scripts (milestone T.7, see app.h)
//
// The MODS screen lists the mods in Reborn/mods in their load order (the lower one wins when two change the same
// file). A mod is switched on or off and moved up or down here - both take effect after a restart, because the
// files are mounted at the start - and its options (mod.ini [Option.<name>]) are chosen for the next game. The
// choices go to Reborn/mods/enabled.ini (core/mod_manager.h). A mod whose script failed shows the error.
//
// The rest of the file is the App's side of script/mod_scripts.h: what a script may do in the running game.
#include "app/app.h"
#include "app/screens/menu_layout.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"

#include <algorithm>

namespace reborn {

namespace {

const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kText{0.92f, 0.9f, 0.86f, 1.f};
const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};
const UiColor kRed{1.f, 0.4f, 0.3f, 1.f};
const UiColor kGreen{0.45f, 0.9f, 0.45f, 1.f};
const char* const kFont = "impact";

/// Moves mods[index] one place up (-1) or down (+1) in the load order; the priorities become 10, 20, 30 ...
void MoveMod(std::vector<ModInfo>& mods, int index, int step) {
    const int other = index + step;
    if (index < 0 || other < 0 || index >= (int)mods.size() || other >= (int)mods.size()) return;
    std::swap(mods[(size_t)index], mods[(size_t)other]);
    for (size_t i = 0; i < mods.size(); ++i) mods[i].priority = (int)(i + 1) * 10;
}

}  // namespace

void App::DrawMods() {
    // the top bar's MODS (milestone X): the list in one panel, the chosen mod in the other
    using namespace menu;
    DrawMenuShell(MenuTab::Mods, "MODS", {"INSTALLED"}, 0);
    const UiFont* small = mUi->Font(kFont, 17);
    const UiFont* body = mUi->Font(kFont, 20);
    const UiFont* heading = mUi->Font(kFont, 28);
    mUi->TextBox(small, "The mods in Reborn/mods, in their load order: the lower one wins when two change the same file.", kLeft,
                 kHelpY - 2, kWidth, kDim);

    std::vector<ModInfo> empty;
    std::vector<ModInfo>& mods = mModManager ? mModManager->Mods() : empty;
    bool changed = false;

    // --- list (left)
    const float listX = kLeft + 8, listY = kPanelTop + 10, listW = 284, rowH = 26;
    const int visibleRows = (int)((kPanelBottom - kPanelTop - 20) / rowH);
    mUi->Frame(kLeft, kPanelTop, 300, kPanelBottom - kPanelTop);
    if (mUi->Hover(listX, listY, listW, visibleRows * rowH)) mScroll -= (int)mWheel;
    mScroll = std::clamp(mScroll, 0, std::max(0, (int)mods.size() - visibleRows));
    mModSelected = std::clamp(mModSelected, 0, std::max(0, (int)mods.size() - 1));
    for (int row = 0; row < visibleRows && mScroll + row < (int)mods.size(); ++row) {
        const int index = mScroll + row;
        const ModInfo& mod = mods[(size_t)index];
        const float y = listY + row * rowH;
        if (mUi->ListItem(mod.name, listX, y, listW, rowH - 2, index == mModSelected)) mModSelected = index;
        const std::string state = !mod.error.empty() ? "ERROR" : mod.enabled ? "ON" : "OFF";
        const UiColor color = !mod.error.empty() ? kRed : mod.enabled ? kGreen : kDim;
        mUi->Text(small, state, listX + listW - 12 - mUi->TextWidth(small, state), y + 3, color);
    }
    if (mods.empty())
        mUi->TextBox(small, "No mods found. A mod is a folder in Reborn/mods with a mod.ini - see docs/modding.md.",
                     listX + 10, listY + 10, listW - 20, kText);

    // --- the chosen mod (right)
    const float px = kLeft + 314, py = kPanelTop, pw = kRight - px, ph = kPanelBottom - kPanelTop;
    mUi->Frame(px, py, pw, ph);
    if (!mods.empty()) {
        ModInfo& mod = mods[(size_t)mModSelected];
        float y = py + 12;
        mUi->Text(heading, mod.name, px + 16, y, kGold);
        y += 38;
        std::string by;
        if (!mod.author.empty()) by = TrF("by %1", {mod.author});
        if (!mod.version.empty()) by += (by.empty() ? "" : "  -  ") + TrF("version %1", {mod.version});
        if (!by.empty()) {
            mUi->TextRaw(small, by, px + 16, y, kDim);
            y += 26;
        }
        if (!mod.description.empty()) y += mUi->TextBox(body, mod.description, px + 16, y, pw - 32, kText, 0.85f, 0, 4) + 8;
        if (!mod.error.empty()) {
            mUi->Text(small, "Its script stopped with an error:", px + 16, y, kRed);
            y += 22;
            y += mUi->TextBox(small, mod.error, px + 16, y, pw - 32, kRed, 1.f) + 8;   // Lua's message, as it is
        }
        if (mod.enabled != mod.enabledAtStart || mModsChanged) {
            mUi->Text(small, "Takes effect after a restart.", px + 16, y, kGold);
            y += 26;
        }

        // the options, for the next game
        for (ModOption& option : mod.options) {
            const auto at = std::find(option.values.begin(), option.values.end(), option.value);
            const int current = at == option.values.end() ? 0 : (int)(at - option.values.begin());
            if (y > py + ph - 100) break;   // (more options than room: X.B.5 scrolls them)
            const int step = mUi->Selector(option.label, option.value, px + 16, y, pw - 32, 30);
            if (step != 0) {
                const int count = (int)option.values.size();
                option.value = option.values[(size_t)((current + step + count) % count)];
                changed = true;
            }
            y += 34;
        }

        // switching and moving
        const float by0 = py + ph - 56, bw = 132;
        if (mUi->Button(mod.enabled ? "DISABLE" : "ENABLE", px + 16, by0, bw, 40)) {
            mod.enabled = !mod.enabled;
            changed = true;
        }
        if (mUi->Button("MOVE UP", px + 16 + bw + 10, by0, bw, 40, mModSelected > 0)) {
            MoveMod(mods, mModSelected, -1);
            --mModSelected;
            mModsChanged = changed = true;
        }
        if (mUi->Button("MOVE DOWN", px + 16 + 2 * (bw + 10), by0, bw, 40, mModSelected + 1 < (int)mods.size())) {
            MoveMod(mods, mModSelected, +1);
            ++mModSelected;
            mModsChanged = changed = true;
        }
    }
    if (changed && mModManager) mModManager->SaveChoices();
}

// ------------------------------------------------------------------------------------------ the scripts' host

int App::ModMoney() {
    return mMode ? mMode->ModMoney() : 0;
}

bool App::ModAddMoney(int amount) {
    return mMode && mMode->ModAddMoney(amount);
}

int App::ModHealAll() {
    return mMode ? mMode->ModHealAll() : 0;
}

int App::ModSpawnMan(const std::string& type) {
    if (!mMode) return 0;
    GameContext ctx = Context();
    return mMode->ModSpawnMan(ctx, type);
}

bool App::ModSpawnCar(const std::string& type) {
    if (!mMode) return false;
    GameContext ctx = Context();
    return mMode->ModSpawnCar(ctx, type);
}

void App::ModMessage(const std::string& text) {
    if (mMode && mMode->OwnsHud()) mMode->ModMessage(text);
    else Toast(text);
}

void App::ModSetWeather(const std::string& kind) {
    const std::string k = ToLower(kind);
    if (k == "auto" || k == "clear" || k == "fog" || k == "rain" || k == "snow") mModWeather = k;
    else LogWarn("mods: world.setweather(\"%s\"): auto, clear, fog, rain or snow", kind.c_str());
}

void App::ModSetHour(float hour) {
    mClock.hour = WrapHour(hour);
}

}  // namespace reborn

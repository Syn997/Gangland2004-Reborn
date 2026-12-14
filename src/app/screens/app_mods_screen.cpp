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

// --- the mods' widgets (script/mod_scripts.h)

struct WidgetBox {
    float x = 0, y = 0, w = 0, h = 0;
    bool shown = false;   // it and every panel it is on are visible
    bool Contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

/// Where every widget is on the canvas this frame. The anchor names the point of the area (the visible screen, or
/// the parent) and of the widget that x, y measure from: "bottomright" with x = -10 is 10 units in from the right,
/// on any aspect ratio. A parent comes before its widgets (ModScripts makes sure), so one pass does.
std::vector<WidgetBox> LayOutWidgets(const Ui& ui, const ModScripts& scripts) {
    const std::vector<ModScripts::Widget>& widgets = scripts.Widgets();
    std::vector<WidgetBox> boxes(widgets.size());
    const WidgetBox screen{ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), true};
    for (size_t i = 0; i < widgets.size(); ++i) {
        const ModScripts::Widget& w = widgets[i];
        const int parent = scripts.ParentIndex(i);
        const WidgetBox& area = parent >= 0 ? boxes[(size_t)parent] : screen;
        WidgetBox& b = boxes[i];
        b.w = w.w;
        b.h = w.h;
        b.x = area.x + (area.w - b.w) * 0.5f * (float)w.anchorX + w.x;
        b.y = area.y + (area.h - b.h) * 0.5f * (float)w.anchorY + w.y;
        b.shown = area.shown && w.visible;
    }
    return boxes;
}

/// Panels and buttons keep their clicks from the world; a label only when it has an onclick.
bool TakesClicks(const ModScripts::Widget& w, const WidgetBox& box) {
    return box.shown && (w.kind != ModScripts::WidgetKind::Label || w.clickable);
}

UiColor ToUi(const ModScripts::Color& c) {
    return {c.r, c.g, c.b, c.a};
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

bool App::OverModWidget(float canvasX, float canvasY) const {
    if (mScreen != Screen::InGame || !mUi) return false;
    const std::vector<ModScripts::Widget>& widgets = mModScripts.Widgets();
    const std::vector<WidgetBox> boxes = LayOutWidgets(*mUi, mModScripts);
    for (size_t i = 0; i < widgets.size(); ++i)
        if (TakesClicks(widgets[i], boxes[i]) && boxes[i].Contains(canvasX, canvasY)) return true;
    return false;
}

void App::DrawModWidgets() {
    const std::vector<ModScripts::Widget>& widgets = mModScripts.Widgets();
    if (mScreen != Screen::InGame || widgets.empty()) return;
    const std::vector<WidgetBox> boxes = LayOutWidgets(*mUi, mModScripts);
    // the topmost widget under the mouse that takes clicks: it alone lights up and gets the click
    int over = -1;
    for (size_t i = 0; i < widgets.size(); ++i)
        if (TakesClicks(widgets[i], boxes[i]) && mUi->Hover(boxes[i].x, boxes[i].y, boxes[i].w, boxes[i].h)) over = (int)i;
    for (size_t i = 0; i < widgets.size(); ++i) {
        const ModScripts::Widget& w = widgets[i];
        const WidgetBox& b = boxes[i];
        if (!b.shown) continue;
        const bool lit = (int)i == over && (w.kind == ModScripts::WidgetKind::Button || w.clickable) &&
                         mUi->Pressable(b.x, b.y, b.w, b.h);   // (the buttons' sounds)
        const ModScripts::Color back = lit && w.hoverColor.a > 0 ? w.hoverColor : w.color;
        if (back.a > 0) mUi->RoundRect(b.x, b.y, b.w, b.h, w.radius, ToUi(back));
        if (!w.image.empty())
            if (const UiImage* image = mUi->Image(w.image)) mUi->Draw(image, b.x, b.y, b.w, b.h);   // (a missing one: logged once)
        if (w.border.a > 0 && w.borderWidth > 0) mUi->RoundFrame(b.x, b.y, b.w, b.h, w.radius, w.borderWidth, ToUi(w.border));
        if (!w.text.empty() && w.textColor.a > 0) {   // one line, centred in the height, shrunk to the width
            const UiFont* font = mUi->Font(kFont, w.fontSize);
            if (!font) continue;
            const float pad = std::min(6.f, b.w * 0.1f), room = b.w - 2 * pad, ty = b.y + (b.h - font->size) * 0.5f;
            const float width = mUi->TextWidthRaw(font, w.text);
            if (w.align == 2 && width < room) mUi->TextRaw(font, w.text, b.x + pad + room - width, ty, ToUi(w.textColor));
            else mUi->TextFitRaw(font, w.text, b.x + pad, ty, room, ToUi(w.textColor), 1.f, w.align == 1);
        }
    }
    // after drawing: the click function may make, change or remove widgets
    if (over >= 0 && widgets[(size_t)over].clickable && mUi->Clicked()) mModScripts.WidgetClick((size_t)over);
}

int App::ModHealAll() {
    return mMode ? mMode->ModHealAll() : 0;
}

void App::ModSetGodMode(bool on) {
    if (mMode) mMode->ModSetGodMode(on);
}

void App::ModSetInfiniteAmmo(bool on) {
    if (mMode) mMode->ModSetInfiniteAmmo(on);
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

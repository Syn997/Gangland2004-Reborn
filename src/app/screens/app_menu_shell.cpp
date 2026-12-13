// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_menu_shell.cpp - the main menu's frame (milestone X, see app.h and screens/menu_layout.h)
//
// The original's menus put the section on a stage: the city behind, a band between two rails with the green
// title on the top rail, and a strip of cards below. Reborn keeps that and adds a top bar with the four sections as
// tabs (PROFILE, CAMPAIGN, FREE MODE, SCENARIOS) and MODS / SETTINGS / QUIT; every menu screen calls DrawMenuShell
// first and then draws its panels (docs/design/main_menu_mockup.html is the picture). Artwork of the original:
//   data/user_interface/menu/bg.png                    the city (drifting, App::DrawMenuBackground)
//   data/user_interface/preplay/bg-green.png           the band with its rails (8 x 512: rails in rows 0 - 6 and
//                                                      319 - 327, the band's tint between)
//   data/user_interface/preplay/bg-blue.png            the strip with its rails (8 x 256: 0 - 6, band, 137 - 145)
//   data/user_interface/preplay/main_button_*.png      the tabs (UiTheme)
#include "app/app.h"
#include "app/screens/menu_layout.h"

#include "audio/audio.h"
#include "core/localization.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

const UiColor kCyan{0.15f, 0.77f, 1.f, 1.f};
const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kHot{1.f, 0.35f, 0.12f, 1.f};
const UiColor kFooterText{0.44f, 0.48f, 0.5f, 1.f};
const UiColor kTitleGreen{0.22f, 1.f, 0.18f, 1.f};
const UiColor kTitleOutline{0.02f, 0.19f, 0.04f, 1.f};
const UiColor kBand{0.02f, 0.08f, 0.10f, 0.66f};

const char* const kFont = "impact";
const char* const kBandArt = "data/user_interface/preplay/bg-green.png";
const char* const kStripArt = "data/user_interface/preplay/bg-blue.png";

/// A rail in Rects (when the art is missing): 2 light rows, 3 dark, 1 light.
void RailRects(Ui& ui, float left, float width, float y) {
    ui.Rect(left, y, width, 2, {0.60f, 0.65f, 0.69f, 0.9f});
    ui.Rect(left, y + 2, width, 3, {0.11f, 0.14f, 0.16f, 1});
    ui.Rect(left, y + 5, width, 1, {0.78f, 0.82f, 0.85f, 0.5f});
}

/// A band between two rails from the original's art (rows: top rail 0 .. topRows, the band, bottom rail .. endRow of
/// a picture `rows` high): the rails at their own height, the band stretched from `top` to `bottom`, where the
/// bottom rail begins. The guide's dark tint goes under the original's light one so text stays readable.
void Band(Ui& ui, const char* art, float rows, float topRows, float bandEnd, float endRow, float left, float width,
          float top, float bottom, float tint) {
    const UiImage* image = ui.Image(art);
    const float topRail = topRows, bottomRail = endRow - bandEnd;
    ui.Rect(left, top + topRail, width, bottom - top - topRail, {kBand.r, kBand.g, kBand.b, tint});
    if (!image) {
        RailRects(ui, left, width, top);
        RailRects(ui, left, width, bottom);
        return;
    }
    // half a texel in from each cut, so the rails do not bleed into the band
    ui.Draw(image, left, top, width, topRail, {}, 0, 0, 1, (topRows - 0.5f) / rows);
    ui.Draw(image, left, top + topRail, width, bottom - top - topRail, {}, 0, (topRows + 0.5f) / rows, 1, (bandEnd - 0.5f) / rows);
    ui.Draw(image, left, bottom, width, bottomRail, {}, 0, (bandEnd + 0.5f) / rows, 1, endRow / rows);
}

}  // namespace

App::Screen App::LandingScreen() {
    if (!ActiveProfile()) return Screen::PlayerSelect;
    const std::string& tab = mProfiles.LastTab();
    if (tab == "player") return Screen::PlayerSelect;
    if (tab == "skirmish") return Screen::Skirmish;
    if (tab == "scenarios") return Screen::Scenarios;
    if (tab == "freeroam") return Screen::FreeRoam;
    return Screen::Campaign;
}

void App::OpenTab(MenuTab tab) {
    switch (tab) {
    case MenuTab::Profile: GoTo(Screen::PlayerSelect); break;
    case MenuTab::Campaign: GoTo(Screen::Campaign); break;
    case MenuTab::FreeMode: OpenSkirmish(); break;
    case MenuTab::Scenarios: GoTo(Screen::Scenarios); break;
    case MenuTab::Mods:
        mModSelected = mScroll = 0;
        GoTo(Screen::Mods);
        break;
    case MenuTab::Settings:
        mSettingsPage = 0;
        GoTo(Screen::Settings);
        break;
    }
}

bool App::MenuKey(SDL_Keycode key) {
    // the menu's keyboard (milestone X): 1 - 4 a tab, Q / E the tab to the left / right, Tab the next sub-tab,
    // Enter the primary action; not over the paused game, where the shell has no tabs
    static const Screen kTabScreens[4] = {Screen::PlayerSelect, Screen::Campaign, Screen::Skirmish, Screen::Scenarios};
    static const MenuTab kTabIds[4] = {MenuTab::Profile, MenuTab::Campaign, MenuTab::FreeMode, MenuTab::Scenarios};
    const bool menu = mScreen == Screen::PlayerSelect || mScreen == Screen::Campaign || mScreen == Screen::Skirmish ||
                      mScreen == Screen::Scenarios || mScreen == Screen::FreeRoam || mScreen == Screen::Mods ||
                      mScreen == Screen::Settings || mScreen == Screen::Controls || mScreen == Screen::LoadGame;
    if (!menu) return false;
    if (key == SDLK_TAB) {
        mMenuKeySubTab = true;
        return true;
    }
    if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
        mMenuKeyPrimary = true;
        return true;
    }
    if (WorldVisible()) return false;
    int current = -1;
    for (int i = 0; i < 4; ++i)
        if (mScreen == kTabScreens[i]) current = i;
    if (mScreen == Screen::FreeRoam) current = 3;
    int pick = -1;
    if (key >= SDLK_1 && key <= SDLK_4) pick = key - SDLK_1;
    else if (key >= SDLK_KP_1 && key <= SDLK_KP_4) pick = key - SDLK_KP_1;
    else if (key == SDLK_q && current >= 0) pick = (current + 3) % 4;
    else if (key == SDLK_e && current >= 0) pick = (current + 1) % 4;
    else return false;
    if (pick != current) OpenTab(kTabIds[pick]);
    return true;
}

void App::AskQuit() {
    Confirm("Quit Gangland Reborn?", [this] {
        GetAudio().PlaySound("data/sound/ui/outro_logo.wav");   // the original's good-bye (Launcher 0x485510)
        SDL_Delay(400);
        mRunning = false;
    });
}

int App::DrawMenuShell(MenuTab tab, const std::string& title, const std::vector<std::string>& subTabs, int selectedSub,
                       bool back, unsigned disabledSubs) {
    using namespace menu;
    Ui& ui = *mUi;
    const bool fromPause = WorldVisible();   // Settings, Controls, LoadGame over the paused game
    const float left = ui.VisibleLeft(), width = ui.VisibleWidth(), right = left + width;

    // --- the city behind (or the paused game, darkened) and the stage: the strip first, so that the band's bottom
    // rail lies over the strip's top rail (the double rail)
    if (fromPause) ui.Rect(left, ui.VisibleTop(), width, ui.VisibleHeight(), {0, 0, 0, 0.6f});
    else DrawMenuBackground(0.1f);
    Band(ui, kStripArt, 256, 7, 137, 146, left, width, kStripRail, kStripBottom, 0.78f);
    Band(ui, kBandArt, 512, 7, 319, 328, left, width, kTopRail, kBandBottom, 0.66f);

    // --- the top bar: brand, tabs, tools
    ui.Rect(left, ui.VisibleTop(), width, kBarHeight - ui.VisibleTop(), {0, 0, 0, 0.94f});
    ui.Rect(left, kBarHeight - 1, width, 1, {kCyan.r, kCyan.g, kCyan.b, 0.35f});
    const float brandX = left + kBarMargin;
    ui.TextRaw(ui.Font(kFont, 22), "GANGLAND", brandX, 7, {0.91f, 0.89f, 0.82f, 1});
    ui.TextRaw(ui.Font(kFont, 13), "R E B O R N", brandX + 1, 30, kHot);
    if (!fromPause) {
        static const char* const kTabs[4] = {"PROFILE", "CAMPAIGN", "FREE MODE", "SCENARIOS"};
        static const MenuTab kTabIds[4] = {MenuTab::Profile, MenuTab::Campaign, MenuTab::FreeMode, MenuTab::Scenarios};
        int clicked = -1;
        for (int i = 0; i < 4; ++i)
            if (ui.Tab(kTabs[i], kTabX + i * kTabStep, kTabY, kTabW, kTabH, tab == kTabIds[i]) && tab != kTabIds[i]) clicked = i;
        // the active tab's underline glides to a new tab in 0.12 s
        const int active = (int)tab < 4 ? (int)tab : -1;
        if (active >= 0) {
            const float target = kTabX + active * kTabStep;
            const float t = std::clamp((mTime - mTabGlideStart) / 0.12f, 0.f, 1.f);
            const float shown = mTabGlideFrom < 0 ? target : mTabGlideFrom + (mTabGlideTo - mTabGlideFrom) * t * t * (3 - 2 * t);
            if (target != mTabGlideTo) {
                mTabGlideFrom = mTabGlideTo < 0 ? target : shown;
                mTabGlideTo = target;
                mTabGlideStart = mTime;
            }
            const float x = shown + 14, w = kTabW - 28, y = kBarHeight - 3;
            ui.SetAdditive(true);
            ui.Rect(x - 4, y - 3, w + 8, 7, {kCyan.r, kCyan.g, kCyan.b, 0.25f});
            ui.SetAdditive(false);
            ui.Rect(x, y, w, 3, kCyan);
        } else {
            mTabGlideFrom = mTabGlideTo = -1;   // the next tab's underline appears where it is
        }

        // MODS / SETTINGS / QUIT, ending at the window's right edge; German labels widen them a little
        const UiFont* toolFont = ui.Font(kFont, 14);
        auto toolWidth = [&](const char* label, float base) {
            return std::clamp(ui.TextWidth(toolFont, label) + 14, base, base * 1.2f);
        };
        const float quitW = toolWidth("QUIT", kToolQuitW), settingsW = toolWidth("SETTINGS", kToolSettingsW);
        const float modsW = toolWidth("MODS", kToolModsW);
        const float quitX = right - kBarMargin - quitW, settingsX = quitX - kToolGap - settingsW;
        const float modsX = settingsX - kToolGap - modsW;
        const bool mods = ui.ToolButton("MODS", modsX, kToolY, modsW, kToolH, tab == MenuTab::Mods, kGold);
        const bool settings = ui.ToolButton("SETTINGS", settingsX, kToolY, settingsW, kToolH, tab == MenuTab::Settings, kGold);
        const bool quit = ui.ToolButton("QUIT", quitX, kToolY, quitW, kToolH, false, kHot);
        if (mods && tab != MenuTab::Mods) OpenTab(MenuTab::Mods);
        else if (settings && tab != MenuTab::Settings) OpenTab(MenuTab::Settings);
        else if (quit) AskQuit();
        else if (clicked >= 0) OpenTab(kTabIds[clicked]);
    }

    // --- the section title on the top rail, right; the sub-tabs on the rail from the left, given what is left
    const UiFont* titleFont = ui.Font(kFont, (int)kTitleSize);
    const UiFont* subFont = ui.Font(kFont, 14);
    float subNatural = 0;
    std::vector<float> subWidths;
    for (const std::string& label : subTabs) {
        subWidths.push_back(ui.TextWidth(subFont, label) + 2 * kSubTabPad);
        subNatural += subWidths.back() + kSubTabGap;
    }
    float titleScale = kTitleScale;
    float titleW = ui.TextWidth(titleFont, title, titleScale);
    const float roomForTabs = kWidth - 24 - subNatural;
    if (!subTabs.empty() && titleW > roomForTabs)   // a long (German) title gives way, down to 0.8
        titleScale = std::max(0.8f, titleScale * roomForTabs / std::max(1.f, titleW));
    titleW = ui.TextWidth(titleFont, title, titleScale);
    if (titleFont) {
        const float ascent = (titleFont->trueType ? titleFont->baseline : titleFont->size * 0.8f) * titleScale;
        const float x = kRight - titleW, y = kTitleBaseline - ascent;
        for (const auto& [dx, dy] : {std::pair{-2.f, 0.f}, {2.f, 0.f}, {0.f, -2.f}, {0.f, 2.f}})   // the outline
            ui.Text(titleFont, title, x + dx, y + dy, kTitleOutline, titleScale);
        ui.Text(titleFont, title, x, y, kTitleGreen, titleScale);
    }
    int subClicked = -1;
    if (mMenuKeySubTab && !subTabs.empty()) {   // the Tab key: the next sub-tab that is enabled
        for (size_t step = 1; step < subTabs.size(); ++step) {
            const int next = (std::max(0, selectedSub) + (int)step) % (int)subTabs.size();
            if (!(disabledSubs & (1u << next))) {
                subClicked = next;
                break;
            }
        }
    }
    mMenuKeySubTab = false;
    if (mMenuKeyPrimary) ui.PressPrimary();   // Enter: the screen's primary action (PLAY, START ...)
    mMenuKeyPrimary = false;
    if (!subTabs.empty()) {
        const float room = kWidth - titleW - 20;
        const float fit = std::min(1.f, room / std::max(1.f, subNatural));
        float x = kLeft;
        for (size_t i = 0; i < subTabs.size(); ++i) {
            const float w = (subWidths[i] + kSubTabGap) * fit - kSubTabGap;
            const bool enabled = !(disabledSubs & (1u << i));
            if (ui.SubTab(subTabs[i], x, kSubTabY, w, kSubTabH, (int)i == selectedSub, enabled)) subClicked = (int)i;
            x += w + kSubTabGap;
        }
    }

    // --- BACK (sub-screens, and every screen over the paused game)
    if ((back || fromPause) && ui.Button("BACK", kLeft, kButtonY, 144, kButtonH)) GoBack();

    // --- the footer: what runs, the mods, and the status / error line above it
    ui.Rect(left, kFooterTop, width, ui.VisibleTop() + ui.VisibleHeight() - kFooterTop, {0, 0, 0, 0.94f});
    ui.Rect(left, kFooterTop, width, 1, {kCyan.r, kCyan.g, kCyan.b, 0.2f});
    const UiFont* small = ui.Font(kFont, 14);
    std::string footer = Tr("GANGLAND REBORN  -  new engine, original game data");
    if (mActiveMods > 0) footer += "  -  " + TrF(mActiveMods == 1 ? "%1 mod active" : "%1 mods active", {std::to_string(mActiveMods)});
    ui.TextRaw(small, footer, left + kBarMargin, 734, kFooterText);
    const std::string requirement = Tr("requires the original Gangland installation");
    ui.TextRaw(small, requirement, right - kBarMargin - ui.TextWidthRaw(small, requirement), 734, kFooterText);
    if (!mStatus.empty()) ui.TextCentered(ui.Font(kFont, 17), mStatus, 512, 690, {1, 0.4f, 0.3f, 1});

    // --- what the screen draws now fades in over 0.14 s, rising 6 units, when the tab or its sub-tab changed
    if (mPanelFadeScreen != mScreen || mPanelFadeSub != selectedSub) {
        mPanelFadeScreen = mScreen;
        mPanelFadeSub = selectedSub;
        mPanelFadeStart = mTime;
    }
    const float t = mOptions.AutomatedTest() ? 1.f : std::clamp((mTime - mPanelFadeStart) / 0.14f, 0.f, 1.f);
    const float eased = t * (2 - t);
    ui.SetFade(eased, 6 * (1 - eased));
    return subClicked;
}

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  app/screens/menu_layout.h - Where the main menu's parts sit (milestone X)
// =====================================================================================================
//  In the 1024 x 768 canvas units of ui/ui.h; docs/design/main_menu_mockup.html is the picture of it:
//
//      y   0 -  52   top bar (black): brand left, four tabs centred, MODS / SETTINGS / QUIT right
//      y  52 - 716   the city backdrop (menu/bg.png)
//      y 150         top rail; the sub-tabs sit on it from x 122, the section title on it ends at x 902
//      y 156 - 546   the band: the section's panels, x 122 - 902
//      y 546 - 558   double rail
//      y 558 - 672   the strip: cards and the one primary action (PLAY / START), ending at x 902
//      y 672         bottom rail
//      y 716 - 768   footer (black): version, mods, the status / error line
//
//  Only the bands, rails, bars and the bar's two ends follow the window's width; the content stays in x 122 - 902.
// =====================================================================================================
#pragma once

namespace reborn::menu {

// the bars
constexpr float kBarHeight = 52, kFooterTop = 716;
constexpr float kBarMargin = 20;                       // brand and tools from the window's edges
constexpr float kTabX = 263, kTabStep = 126, kTabY = 10, kTabW = 120, kTabH = 30;
constexpr float kToolY = 13, kToolH = 26, kToolGap = 6;
constexpr float kToolModsW = 64, kToolSettingsW = 88, kToolQuitW = 50;

// the stage
constexpr float kLeft = 122, kRight = 902, kWidth = kRight - kLeft;
constexpr float kTopRail = 150, kBandBottom = 546, kStripRail = 551, kStripBottom = 672;
constexpr float kSubTabY = 138, kSubTabH = 26, kSubTabGap = 6, kSubTabPad = 16;
constexpr float kTitleBaseline = 160;                  // the section title stands on the top rail
constexpr float kTitleSize = 50, kTitleScale = 1.1f;   // Impact 50 scaled 1.1

// panels in the band and cards in the strip
constexpr float kPanelTop = 186, kPanelBottom = 524;
constexpr float kCardY = 570, kCardH = 88;
constexpr float kPrimaryX = 758, kPrimaryY = 584, kPrimaryW = 144, kPrimaryH = 60;
constexpr float kButtonY = 592, kButtonH = 44;         // the strip's other buttons (LOAD GAME, BACK)
constexpr float kHelpY = 604;                          // a help line in the strip

}  // namespace reborn::menu

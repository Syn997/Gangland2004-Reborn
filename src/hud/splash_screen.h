// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  hud/splash_screen.h - The original's splash screen: before a level and between a chapter's parts
// =====================================================================================================
//  The original (gangland.exe SplashScreen; the level ini's [Startup] SplashImage / SplashHeadline /
//  SplashText, the mission scripts' splash pictures in data/user_interface/splashscreens/) fills the
//  screen with a 1024 x 1024 picture whose upper 1024 x 768 holds the scene between black bars, and
//  writes on it, measured at 1600 x 1200:
//
//      headline   orange (255, 150, 0), fonts.ini [SplashScreen] Headline (26 Impact), at x 170, 20 px above the text
//      text       cream (255, 254, 207), [SplashScreen] Text (21 Impact), at x 170, lines 21 px apart, wrapped at
//                 1300 px; the block's top at (618 - its height) x 1200 / 768, so it ends at the same place
//                 (gangland.exe 0x47ca1d; 3 lines start at y 867, 2 at 900)
//      START      (GO ON! for the splashes during a level, text::kGoOn) preplay/Main_Button_Normal.png, 128 x 32 at 140 / 40 px from the right / bottom edge
//                 (gangland.exe 0x47c270), PrePlayMenu*Buttons; "LOADING..." in its place while the level loads
//
//      SplashScreen s{picture, Tr(headline), Tr(text), levelLoaded};
//      if (DrawSplashScreen(ui, s)) start();
// =====================================================================================================
#pragma once

#include "ui/ui.h"

#include <string>

namespace reborn {

struct SplashScreen {
    std::string image;      // VFS path; empty = draw on what is there
    std::string headline, text;
    bool ready = true;      // false: "LOADING..." instead of START
    std::string button;     // the button's label; empty = START (before a level); GO ON! between a chapter's parts
};

/// Only the picture, fitted as DrawSplashScreen fits it (milestone Q.5: the mission end screen on wide screens);
/// returns its scale (1 at 4:3).
float DrawSplashPicture(Ui& ui, const std::string& image, UiColor background = {0, 0, 0, 1});

/// Draws the whole screen (canvas units); true when START was clicked.
bool DrawSplashScreen(Ui& ui, const SplashScreen& splash);

}  // namespace reborn

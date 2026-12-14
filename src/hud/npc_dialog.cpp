// SPDX-License-Identifier: GPL-3.0-or-later
// hud/npc_dialog.cpp - see npc_dialog.h
#include "hud/npc_dialog.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

const char* const kPanel = "data/user_interface/telephoneview/dialogbackgroundnew_bg.png";
const char* const kWindows = "data/user_interface/telephoneview/dialogbackgroundnew_windows.png";
const char* const kButton = "data/user_interface/telephoneview/buttonnew.png";

// Inside the 512 x 256 dialog, from its constructor (gangland.exe 0x441ad0, "InformationDialog"):
//   the speaker's character render window   178 x 186 at (13, 23)   (in front of the windows' office backdrop)
//   his name (InformationDialog*Headlines)  at (13, 210), as wide as the portrait
//   buttons (buttonnew.png, 127 x 25: globals 0x685d6c / 0x685d70, margin 0x685d74 = 20) at y 200:
//   the first at x 500 - 20 - 127 = 353, the second at x 20 + 200 = 220; their text green (0, 255, 0)
// The text window's text is placed by the text itself (not in the constructor): measured from screenshots.
constexpr float kPortraitX = 13, kPortraitY = 23, kPortraitW = 178, kPortraitH = 186;
constexpr float kNameX = 13, kNameY = 210, kNameH = 25;
constexpr float kTextX = 222, kTextY = 36, kTextW = 266;
constexpr float kButtonX[2] = {353, 220};
constexpr float kButtonY = 200, kButtonW = 127, kButtonH = 25;
// buttonnew.png is 256 x 32 with the pill in its top left 139 x 28: only that part fills the button (drawn whole,
// the pill was half as wide as the button and its text stood outside it)
constexpr float kButtonArtU = 139.f / 256.f, kButtonArtV = 28.f / 32.f;

// fonts.ini's sizes are the original's font files; text measured on its screen is a little smaller
constexpr float kFontShrink = 0.87f;
constexpr float kLineSpacing = 17.f / 15.f;   // 17 px between lines

// the text cream (230, 235, 200) as in the original's screenshot of a mission talk (its colour 0x6a8658; campaign
// review 2.5)
const UiColor kTextColor{230.f / 255.f, 235.f / 255.f, 200.f / 255.f, 1};
const UiColor kGreen{0.35f, 1.f, 0.3f, 1};

}  // namespace

int DrawNpcDialog(HudLayout& layout, const NpcDialog& dialog) {
    const HudBox box = layout.Box("NpcDialog");
    auto inside = [&](float x, float y, float w, float h) {
        HudBox b = box.Moved(x, y);
        b.w = w;
        b.h = h;
        return b;
    };
    layout.Image(kPanel, box);
    layout.Image(kWindows, box);
    // the speaker in front of the backdrop
    const HudBox portrait = inside(kPortraitX, kPortraitY, kPortraitW, kPortraitH);
    if (dialog.portraitTexture) {
        layout.Texture(dialog.portraitTexture, portrait, true);
    } else if (!dialog.portraitImage.empty()) {
        layout.Image(dialog.portraitImage, portrait);
    }

    auto shrunk = [](FontSpec font) {
        font.size = (int)std::lround(font.size * kFontShrink);
        return font;
    };
    const FontTable& fonts = GetFontTable();
    const FontSpec headline = shrunk(fonts.Get("InformationDialog", "Headlines"));
    const FontSpec text = shrunk(fonts.Get("InformationDialog", "MainText"));
    const FontSpec buttons = shrunk(fonts.Get("InformationDialog", "Buttons"));
    layout.Text(headline, dialog.name, inside(kNameX + kPortraitW * 0.5f, kNameY + (kNameH - headline.size) * 0.5f, 0, 0),
                HudAlign::Centre, kTextColor);
    layout.TextBox(text, dialog.text, inside(kTextX, kTextY, kTextW, 0), kTextColor, kLineSpacing);

    int clicked = -1;
    for (size_t i = 0; i < dialog.buttons.size() && i < 2; ++i) {
        const HudBox b = inside(kButtonX[i], kButtonY, kButtonW, kButtonH);
        const bool hover = layout.Pressable(b);
        layout.Image(kButton, b, hover ? UiColor{0.75f, 1, 0.7f, 1} : UiColor{0.5f, 1, 0.45f, 1}, 0, 0, kButtonArtU,
                     kButtonArtV);
        layout.Text(buttons, dialog.buttons[i],
                    inside(kButtonX[i] + kButtonW * 0.5f, kButtonY + (kButtonH - buttons.size) * 0.5f, 0, 0),
                    HudAlign::Centre, hover ? UiColor{0.8f, 1, 0.7f, 1} : kGreen);
        if (layout.Clicked(b)) clicked = (int)i;
    }
    return clicked;
}

}  // namespace reborn

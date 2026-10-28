// ui/hud/npc_dialog.cpp - see npc_dialog.h
#include "ui/hud/npc_dialog.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

const char* const kPanel = "data/user_interface/telephoneview/dialogbackgroundnew_bg.png";
const char* const kWindows = "data/user_interface/telephoneview/dialogbackgroundnew_windows.png";
const char* const kButton = "data/user_interface/telephoneview/buttonnew.png";

// the windows inside the 512 x 256 picture (pixels of dialogbackgroundnew_windows.png)
// the left window holds an office backdrop (y 22..208) and a black strip for the name (y 210..234)
constexpr float kPortraitX = 18, kPortraitY = 26, kPortraitW = 168, kPortraitH = 182;
constexpr float kNameY = 222;                     // middle of the name strip
constexpr float kTextX = 222, kTextY = 36, kTextW = 266;
constexpr float kButtonRight = 488, kButtonY = 202, kButtonW = 124, kButtonH = 24, kButtonGap = 8;

constexpr float kTextShrink = 0.78f, kNameShrink = 0.9f;
constexpr float kLineSpacing = 17.f / 15.f;   // 17 px between lines

const UiColor kTextColor{0.96f, 0.96f, 0.96f, 1};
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

    // fonts.ini's sizes are the original's font files; its text measured on screen is 3/4 of that size
    FontSpec texts = GetFontTable().Get("NPCDialog", "Texts"), buttons = GetFontTable().Get("NPCDialog", "Buttons");
    texts.size = (int)std::lround(texts.size * kTextShrink);
    buttons.size = (int)std::lround(buttons.size * kNameShrink);
    layout.Text(buttons, dialog.name, inside(kPortraitX + kPortraitW * 0.5f, kNameY - buttons.size * 0.5f, 0, 0),
                HudAlign::Centre, kTextColor);
    layout.TextBox(texts, dialog.text, inside(kTextX, kTextY, kTextW, 0), kTextColor, kLineSpacing);

    int clicked = -1;
    float right = kButtonRight;
    for (size_t i = 0; i < dialog.buttons.size(); ++i) {
        const float w = std::max(kButtonW, layout.TextWidth(texts, dialog.buttons[i]) + 24);
        const HudBox b = inside(right - w, kButtonY, w, kButtonH);
        const bool hover = layout.Hover(b);
        layout.Image(kButton, b, hover ? UiColor{0.75f, 1, 0.7f, 1} : UiColor{0.5f, 1, 0.45f, 1});
        layout.Text(texts, dialog.buttons[i], inside(right - w * 0.5f, kButtonY + (kButtonH - texts.size) * 0.5f, 0, 0),
                    HudAlign::Centre, hover ? UiColor{0.8f, 1, 0.7f, 1} : kGreen);
        if (layout.Clicked(b)) clicked = (int)i;
        right -= w + kButtonGap;
    }
    return clicked;
}

}  // namespace reborn

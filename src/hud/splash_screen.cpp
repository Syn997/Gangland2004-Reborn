// SPDX-License-Identifier: GPL-3.0-or-later
// hud/splash_screen.cpp - see splash_screen.h
#include "hud/splash_screen.h"

#include "core/localization.h"
#include "ui/font_table.h"

#include <algorithm>

namespace reborn {

namespace {

constexpr float kToCanvas = Ui::kCanvasWidth / 1600.f;   // the original's 1600 x 1200 -> the Ui's canvas
// campaign review 2.7, measured on the original's "KONKURRENZ IM NORDOSTEN!" at 1600 x 1200: headline (255, 150, 0),
// text cream (255, 254, 207), not white
const UiColor kHeadlineColour{1, 150.f / 255.f, 0, 1};
const UiColor kTextColour{1, 254.f / 255.f, 207.f / 255.f, 1};
const UiColor kStartColour{0.3f, 0.65f, 0.9f, 1}, kStartHover{0.6f, 0.9f, 1, 1};

/// The Ui text scale that gives `pixels` (at 1600 x 1200) for a font (drawn at scale s it is s x its nominal size).
float ScaleFor(const UiFont* font, float pixels) {
    return font && font->nominal > 0 ? pixels * kToCanvas / (float)font->nominal : 1.f;
}

}  // namespace

namespace {
float SplashScale(const Ui& ui) {
    constexpr float kBandTop = 101.f, kBandBottom = 667.f;
    return std::max(1.f, std::min(ui.VisibleWidth() / Ui::kCanvasWidth, ui.VisibleHeight() / (kBandBottom - kBandTop)));
}
}  // namespace

float DrawSplashPicture(Ui& ui, const std::string& path, UiColor background) {
    const float scale = SplashScale(ui);
    ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), background);
    if (const UiImage* image = path.empty() ? nullptr : ui.Image(path))
        ui.Draw(image, Ui::kCanvasWidth * 0.5f * (1.f - scale), Ui::kCanvasHeight * 0.5f * (1.f - scale),
                Ui::kCanvasWidth * scale, Ui::kCanvasHeight * scale, {}, 0, 0, 1, 768.f / 1024.f);
    return scale;
}

bool DrawSplashScreen(Ui& ui, const SplashScreen& splash) {
    // The picture's scene is the band of rows 101 - 666 of its upper 1024 x 768 (black above and below, centred on
    // row 384). At 4:3 the original shows that block as it is; on wider screens it fills the width with the band
    // (bars above and below only) and writes on it at the same place, larger with it. Very wide screens fit the band
    // to the height instead, so nothing of the scene is cut off.
    const float scale = SplashScale(ui);
    const float frameX = Ui::kCanvasWidth * 0.5f * (1.f - scale), frameY = Ui::kCanvasHeight * 0.5f * (1.f - scale);
    // the original's 1600 x 1200 layout -> canvas, on the picture
    auto px = [&](float x) { return frameX + x * kToCanvas * scale; };
    auto py = [&](float y) { return frameY + y * kToCanvas * scale; };

    if (!splash.image.empty()) DrawSplashPicture(ui, splash.image);

    const FontTable& fonts = GetFontTable();
    const UiFont* headlineFont = ui.Font(fonts.Get("SplashScreen", "Headline"));
    const UiFont* textFont = ui.Font(fonts.Get("SplashScreen", "Text"));
    const UiFont* statusFont = ui.Font(fonts.Get("SplashScreen", "StatusText"));
    // milestone Q.11 / campaign review 2.7, measured against the original at 1600 x 1200: the text starts at x 170, its
    // letters as wide as the original's (21.15 px), the lines 21 pixels apart, every letter in a black outline.
    // The original (0x47c9cb - 0x47ca7c) sets the text box 0.85 x the screen wide and puts its top at
    // (618 - the text's height) x screen height / 768, so the text ENDS at the same place whatever its length; the
    // headline goes 20 px above the text's top. Reborn wraps at 1300 px (the original breaks its lines there; its box
    // is 1360 wide) and counts the lines to place the block.
    const float x = px(170), headlineScale = ScaleFor(headlineFont, 26) * scale;
    const float textScale = ScaleFor(textFont, 21.15f) * scale, lineHeight = 21.f * kToCanvas * scale;
    const float width = 1300 * kToCanvas * scale, o = std::max(0.6f, kToCanvas * scale);
    const size_t lines = std::max<size_t>(1, ui.WrapText(textFont, splash.text, width, textScale).size());
    const float textTop = (618.f - 21.f * (float)lines) * 1200.f / 768.f;   // 1600 x 1200 pixels
    const float headlineTop = textTop - 44.f;
    const UiColor shadow{0, 0, 0, 0.85f};
    for (const auto& d : {std::pair{-o, 0.f}, {o, 0.f}, {0.f, -o}, {0.f, o}, {o, o}}) {
        ui.Text(headlineFont, splash.headline, x + d.first, py(headlineTop) + d.second, shadow, headlineScale);
        ui.TextBox(textFont, splash.text, x + d.first, py(textTop) + d.second, width, shadow, textScale, lineHeight);
    }
    ui.Text(headlineFont, splash.headline, x, py(headlineTop), kHeadlineColour, headlineScale);
    ui.TextBox(textFont, splash.text, x, py(textTop), width, kTextColour, textScale, lineHeight);

    // START (gangland.exe 0x47c270): preplay/Main_Button_Normal.png (Over while pointed at), 128 x 32 at 140 / 40
    // pixels from the right / bottom edge of the screen, PrePlayMenu*Buttons
    const float bx = ui.VisibleLeft() + ui.VisibleWidth() - 140 * kToCanvas;
    const float by = ui.VisibleTop() + ui.VisibleHeight() - 40 * kToCanvas, bw = 128 * kToCanvas, bh = 32 * kToCanvas;
    const float statusScale = ScaleFor(statusFont, 17);
    if (!splash.ready) {
        ui.TextCentered(statusFont, Tr("LOADING..."), bx + bw * 0.5f, by + 5 * kToCanvas, kStartColour, statusScale);
        return false;
    }
    const bool hover = ui.Pressable(bx, by, bw, bh);
    ui.Draw(ui.Image(hover ? "data/user_interface/preplay/main_button_over.png"
                           : "data/user_interface/preplay/main_button_normal.png"),
            bx, by, bw, bh);
    const UiFont* buttonFont = ui.Font(fonts.Get("PrePlayMenu", "Buttons"));
    ui.TextCentered(buttonFont, splash.button.empty() ? std::string("START") : splash.button, bx + bw * 0.5f,
                    by + 6 * kToCanvas, hover ? kStartHover : kStartColour, ScaleFor(buttonFont, 17));
    return hover && ui.Clicked();
}

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// ui/hud/splash_screen.cpp - see splash_screen.h
#include "ui/hud/splash_screen.h"

#include "core/localization.h"
#include "ui/font_table.h"

#include <algorithm>

namespace reborn {

namespace {

constexpr float kToCanvas = Ui::kCanvasWidth / 1600.f;   // the original's 1600 x 1200 -> the Ui's canvas
const UiColor kHeadlineColour{1, 0.55f, 0.08f, 1};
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
    // milestone Q.11, measured against the original's chapter 1 splash at 1600 x 1200: the text starts at x 170, its
    // letters are 3 % wider than Reborn's 21 pixels gave, the lines 21.5 pixels apart, every letter in a black outline
    const float x = px(170), headlineScale = ScaleFor(headlineFont, 26) * scale;
    const float textScale = ScaleFor(textFont, 21.65f) * scale, lineHeight = 21.5f * kToCanvas * scale;
    const float width = 1245 * kToCanvas * scale, o = std::max(0.6f, kToCanvas * scale);
    const UiColor shadow{0, 0, 0, 0.85f};
    for (const auto& d : {std::pair{-o, 0.f}, {o, 0.f}, {0.f, -o}, {0.f, o}, {o, o}}) {
        ui.Text(headlineFont, splash.headline, x + d.first, py(824) + d.second, shadow, headlineScale);
        ui.TextBox(textFont, splash.text, x + d.first, py(867) + d.second, width, shadow, textScale, lineHeight);
    }
    ui.Text(headlineFont, splash.headline, x, py(824), kHeadlineColour, headlineScale);
    ui.TextBox(textFont, splash.text, x, py(867), width, {1, 1, 1, 1}, textScale, lineHeight);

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

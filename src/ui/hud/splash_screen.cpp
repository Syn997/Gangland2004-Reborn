// ui/hud/splash_screen.cpp - see splash_screen.h
#include "ui/hud/splash_screen.h"

#include "core/localization.h"
#include "ui/font_table.h"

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

bool DrawSplashScreen(Ui& ui, const SplashScreen& splash) {
    if (const UiImage* image = splash.image.empty() ? nullptr : ui.Image(splash.image)) {
        ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), {0, 0, 0, 1});
        ui.Draw(image, 0, 0, Ui::kCanvasWidth, Ui::kCanvasHeight, {}, 0, 0, 1, 768.f / 1024.f);
    }

    const FontTable& fonts = GetFontTable();
    const UiFont* headlineFont = ui.Font(fonts.Get("SplashScreen", "Headline"));
    const UiFont* textFont = ui.Font(fonts.Get("SplashScreen", "Text"));
    const UiFont* statusFont = ui.Font(fonts.Get("SplashScreen", "StatusText"));
    const float x = 173 * kToCanvas, headlineScale = ScaleFor(headlineFont, 26), textScale = ScaleFor(textFont, 21);
    const UiColor shadow{0, 0, 0, 0.85f};
    ui.Text(headlineFont, splash.headline, x + 1, 824 * kToCanvas + 1, shadow, headlineScale);
    ui.Text(headlineFont, splash.headline, x, 824 * kToCanvas, kHeadlineColour, headlineScale);
    ui.TextBox(textFont, splash.text, x + 1, 867 * kToCanvas + 1, 1230 * kToCanvas, shadow, textScale);
    ui.TextBox(textFont, splash.text, x, 867 * kToCanvas, 1230 * kToCanvas, {1, 1, 1, 1}, textScale);

    const float bx = 1462 * kToCanvas, by = 1161 * kToCanvas, bw = 126 * kToCanvas, bh = 27 * kToCanvas;
    const float statusScale = ScaleFor(statusFont, 17);
    if (!splash.ready) {
        ui.TextCentered(statusFont, Tr("LOADING..."), bx + bw * 0.5f, by + 3, kStartColour, statusScale);
        return false;
    }
    const bool hover = ui.Hover(bx, by, bw, bh);
    const UiColor rim = hover ? kStartHover : kStartColour;
    ui.Rect(bx, by, bw, bh, {0, 0, 0, 0.85f});
    ui.Rect(bx, by, bw, 1, rim);
    ui.Rect(bx, by + bh - 1, bw, 1, rim);
    ui.Rect(bx, by, 1, bh, rim);
    ui.Rect(bx + bw - 1, by, 1, bh, rim);
    ui.TextCentered(statusFont, "START", bx + bw * 0.5f, by + 3, rim, statusScale);
    return hover && ui.Clicked();
}

}  // namespace reborn

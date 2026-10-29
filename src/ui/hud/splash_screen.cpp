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

    // START (gangland.exe 0x47c270): preplay/Main_Button_Normal.png (Over while pointed at), 128 x 32 at 140 / 40
    // pixels from the right / bottom edge, PrePlayMenu*Buttons
    const float bx = (1600 - 140) * kToCanvas, by = (1200 - 40) * kToCanvas, bw = 128 * kToCanvas, bh = 32 * kToCanvas;
    const float statusScale = ScaleFor(statusFont, 17);
    if (!splash.ready) {
        ui.TextCentered(statusFont, Tr("LOADING..."), bx + bw * 0.5f, by + 5 * kToCanvas, kStartColour, statusScale);
        return false;
    }
    const bool hover = ui.Hover(bx, by, bw, bh);
    ui.Draw(ui.Image(hover ? "data/user_interface/preplay/main_button_over.png"
                           : "data/user_interface/preplay/main_button_normal.png"),
            bx, by, bw, bh);
    const UiFont* buttonFont = ui.Font(fonts.Get("PrePlayMenu", "Buttons"));
    ui.TextCentered(buttonFont, "START", bx + bw * 0.5f, by + 6 * kToCanvas, hover ? kStartHover : kStartColour,
                    ScaleFor(buttonFont, 17));
    return hover && ui.Clicked();
}

}  // namespace reborn

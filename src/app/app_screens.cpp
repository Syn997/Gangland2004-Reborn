// app/app_screens.cpp - the menus, loading screen and HUD bars of the App (see app.h)
//
// Everything is laid out on the 1024 x 768 canvas of ui/ui.h, using the original game's artwork:
//   data/user_interface/menu/bg.png              menu backdrop
//   data/user_interface/startup/gl-logo.png      logo, with gl-mask.png as alpha and glow
//   data/user_interface/preplay/main_button_*    buttons (see UiTheme)
#include "app/app.h"

#include "audio/audio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace reborn {

namespace {

const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kText{0.92f, 0.9f, 0.86f, 1.f};
const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};
const UiColor kPanel{0, 0, 0, 0.55f};

const char* const kHeadingFont = "impact";
const char* const kBodyFont = "palatinolinotype";

// main menu button column
constexpr float kButtonX = 362, kButtonWidth = 300, kButtonHeight = 56, kButtonGap = 68;

const char* OnOff(bool value) { return value ? "ON" : "OFF"; }

}  // namespace

void App::DrawMenuBackground(float dim) {
    // the backdrop uses the top 1024x768 of a 1024x1024 texture; stretch it over the whole window
    // (wider than the canvas on wide screens) and let it drift slowly
    const UiImage* backdrop = mUi->Image("data/user_interface/menu/bg.png");
    const float drift = std::sin(mTime * 0.05f) * 12.f;
    const float left = mUi->VisibleLeft(), width = mUi->VisibleWidth() + 40;
    const float height = width * 768.f / 1024.f;
    const float top = mUi->VisibleTop() - (height - mUi->VisibleHeight()) * 0.5f;
    mUi->Draw(backdrop, left - 20 + drift, top, width, height, {}, 0, 0, 1, 768.f / 1024.f);

    // darken towards the bottom
    for (int i = 0; i < 24; ++i)
        mUi->Rect(left, Ui::kCanvasHeight - 12.f * (i + 1), width, 12, {0, 0, 0, 0.15f * (1 - i / 24.f)});
    if (dim > 0) mUi->Rect(left, mUi->VisibleTop(), width, mUi->VisibleHeight(), {0, 0, 0, dim});
}

void App::DrawLogo(float y, float width) {
    // gl-logo.png is 512x512; the lettering sits in rows 150..376
    const UiImage* logo = mUi->ImageMasked("data/user_interface/startup/gl-logo.png", "data/user_interface/startup/gl-mask.png");
    const UiImage* glow = mUi->Image("data/user_interface/startup/gl-mask.png");
    const float v0 = 150.f / 512.f, v1 = 376.f / 512.f;
    const float height = width * (v1 - v0);
    const float x = (Ui::kCanvasWidth - width) * 0.5f;

    const float pulse = 0.22f + 0.08f * std::sin(mTime * 2.1f);
    mUi->SetAdditive(true);
    mUi->Draw(glow, x, y, width, height, {1.f, 0.45f, 0.12f, pulse}, 0, v0, 1, v1);
    mUi->SetAdditive(false);
    mUi->Draw(logo, x, y, width, height, {}, 0, v0, 1, v1);

    // "REBORN" in the game's Impact face with a flickering ember tint
    const UiFont* font = mUi->Font(kHeadingFont, 50);
    if (!font) return;
    const float flicker = 0.9f + 0.1f * std::sin(mTime * 7.3f) * std::sin(mTime * 3.1f);
    const float scale = width / 600.f * 0.95f;
    const float textY = y + height - 34 * scale;
    const float centre = Ui::kCanvasWidth * 0.5f;
    const std::string word = "R E B O R N";
    mUi->TextCentered(font, word, centre + 3, textY + 3, {0, 0, 0, 0.8f}, scale);                    // shadow
    mUi->TextCentered(font, word, centre, textY, {1.f, 0.42f * flicker + 0.1f, 0.08f, 1.f}, scale);  // ember
    mUi->TextCentered(font, word, centre, textY, {1.f, 0.85f, 0.4f, 0.35f * flicker}, scale);        // highlight
}

void App::DrawMainMenu() {
    DrawMenuBackground(0.15f);
    DrawLogo(20, 600);
    float y = 340;
    if (mUi->Button("SCENARIOS", kButtonX, y, kButtonWidth, kButtonHeight)) {
        mScreen = Screen::Scenarios;
        mSelected = mScroll = 0;
    }
    y += kButtonGap;
    if (mUi->Button("FREE ROAM", kButtonX, y, kButtonWidth, kButtonHeight)) {
        mScreen = Screen::FreeRoam;
        mSelected = mScroll = 0;
    }
    y += kButtonGap;
    if (mUi->Button("OPTIONS", kButtonX, y, kButtonWidth, kButtonHeight)) mScreen = Screen::Options;
    y += kButtonGap;
    if (mUi->Button("QUIT", kButtonX, y, kButtonWidth, kButtonHeight)) mRunning = false;

    const UiFont* small = mUi->Font(kHeadingFont, 17);
    std::string footer = "GANGLAND REBORN  -  new engine, original game data";
    if (mActiveMods > 0) footer += "  -  " + std::to_string(mActiveMods) + (mActiveMods == 1 ? " mod" : " mods") + " active";
    const std::string requirement = "requires the original Gangland installation";
    mUi->Text(small, footer, 20, 735, kDim);
    mUi->Text(small, requirement, 1004 - mUi->TextWidth(small, requirement), 735, kDim);
    if (!mStatus.empty()) mUi->TextCentered(small, mStatus, 512, 640, {1, 0.4f, 0.3f, 1});
}

void App::DrawScenarioList(bool freeRoam) {
    DrawMenuBackground(0.55f);
    std::vector<Scenario>& list = freeRoam ? mLevels : mScenarios;
    const UiFont* title = mUi->Font(kHeadingFont, 50);
    const UiFont* small = mUi->Font(kHeadingFont, 17);
    const UiFont* body = mUi->Font(kBodyFont, 20);

    mUi->Text(title, freeRoam ? "FREE ROAM" : "SCENARIOS", 60, 40, kGold, 0.9f);
    mUi->Text(small,
             freeRoam ? "Every map of the original game - fly around any district at any time of day."
                      : "Test scenarios for Gangland Reborn. Add your own in Reborn/scenarios or in a mod.",
             62, 100, kDim);

    // --- list (left)
    const float listX = 60, listY = 140, listW = 400, rowH = 34;
    const int visibleRows = 15;
    mUi->Rect(listX - 6, listY - 6, listW + 12, visibleRows * rowH + 12, kPanel);
    if (mUi->Hover(listX, listY, listW, visibleRows * rowH)) mScroll -= (int)mWheel;
    mScroll = std::clamp(mScroll, 0, std::max(0, (int)list.size() - visibleRows));
    for (int row = 0; row < visibleRows && mScroll + row < (int)list.size(); ++row) {
        const int index = mScroll + row;
        if (mUi->ListItem(list[index].name, listX, listY + row * rowH, listW, rowH - 2, index == mSelected))
            mSelected = index;
    }
    if (list.empty()) mUi->Text(small, "No scenarios found.", listX + 10, listY + 10, kText);

    // --- details (right): the level's lobby picture, name, description
    const float panelX = 500, panelY = 140, panelW = 470;
    mUi->Rect(panelX - 6, panelY - 6, panelW + 12, 520, kPanel);
    const bool hasSelection = mSelected < (int)list.size();
    if (hasSelection) {
        const Scenario& s = list[mSelected];
        IniFile levelIni;
        const std::string picture = levelIni.Load(s.level) ? levelIni.Get("lobby", "image") : "";
        if (!picture.empty())
            if (const UiImage* image = mUi->Image(picture)) mUi->Draw(image, panelX, panelY, 460, 230);
        mUi->Text(mUi->Font(kHeadingFont, 26), s.name, panelX, panelY + 268, kGold);
        std::string description = s.description;
        if (description.size() > 600) description = description.substr(0, 600) + "...";
        mUi->TextBox(body, description, panelX, panelY + 305, panelW - 10, kText, 0.85f);
        if (!freeRoam) mUi->Text(small, "Type: " + s.type + "   -   from " + s.source, panelX, panelY + 488, kDim);
    }
    if (mUi->Button("START", 690, 680, 200, 48, hasSelection)) StartScenario(list[mSelected]);
    if (mUi->Button("BACK", 60, 680, 200, 48)) mScreen = Screen::MainMenu;
}

void App::DrawOptions() {
    DrawMenuBackground(0.55f);
    mUi->Text(mUi->Font(kHeadingFont, 50), "OPTIONS", 60, 40, kGold, 0.9f);
    const float x = 300, w = 420, h = 50, gap = 64;
    float y = 200;

    if (mUi->Button(std::string("SHADOWS: ") + OnOff(mRenderSettings.shadows), x, y, w, h))
        mRenderSettings.shadows = !mRenderSettings.shadows;
    y += gap;
    if (mUi->Button(std::string("FULLSCREEN: ") + OnOff(mFullscreen), x, y, w, h)) {
        mFullscreen = !mFullscreen;
        SDL_SetWindowFullscreen(mWindow, mFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
    y += gap;

    Audio& audio = GetAudio();
    char volume[64];
    std::snprintf(volume, sizeof(volume), "MUSIC VOLUME: %d%%", (int)std::lround(audio.MusicVolume() * 100));
    const UiFont* font = mUi->Font(kHeadingFont, 21);
    mUi->TextCentered(font, volume, x + w * 0.5f, y + 12, kText);
    if (mUi->Button("-", x, y, 60, h)) audio.SetMusicVolume(audio.MusicVolume() - 0.1f);
    if (mUi->Button("+", x + w - 60, y, 60, h)) audio.SetMusicVolume(audio.MusicVolume() + 0.1f);
    y += gap;

    if (mUi->Button(std::string("BUILDING INTERIORS: ") + OnOff(mRenderSettings.showInteriors), x, y, w, h))
        mRenderSettings.showInteriors = !mRenderSettings.showInteriors;
    if (mUi->Button("BACK", 60, 680, 200, 48)) mScreen = Screen::MainMenu;
}

void App::DrawLoading() {
    // like the original: splash picture, headline and story text from the level's [Startup]
    IniFile ini;
    ini.Load(mScenario.level);
    const std::string splash = ini.Get("startup", "splashimage");
    if (const UiImage* image = splash.empty() ? nullptr : mUi->Image(splash))
        mUi->Draw(image, 0, 0, Ui::kCanvasWidth, Ui::kCanvasHeight, {}, 0, 0, 1, 768.f / 1024.f);
    else
        DrawMenuBackground(0.6f);

    // scenarios describe themselves; free roam shows the level's own text
    std::string headline = ini.Get("startup", "splashheadline", mScenario.name);
    std::string text = ini.Get("startup", "splashtext");
    if (!mScenario.IsFreeRoam() && !mScenario.description.empty()) {
        headline = mScenario.name;
        text = mScenario.description;
    }
    mUi->Rect(40, 470, 944, 250, {0, 0, 0, 0.6f});
    mUi->Text(mUi->Font(kHeadingFont, 29), headline, 64, 488, kGold);
    mUi->TextBox(mUi->Font(kBodyFont, 20), text, 64, 535, 896, kText, 0.95f);

    const float pulse = mLevelLoaded ? 0.6f + 0.4f * std::sin(mTime * 4) : 1.f;
    mUi->TextCentered(mUi->Font(kHeadingFont, 21), mLevelLoaded ? "CLICK TO CONTINUE" : "LOADING...", 512, 690,
                     {1, 0.85f, 0.4f, pulse});
}

void App::DrawHud() {
    const UiFont* font = mUi->Font(kHeadingFont, 19);
    const UiFont* small = mUi->Font(kHeadingFont, 17);
    const float left = mUi->VisibleLeft(), width = mUi->VisibleWidth();

    // top bar: scenario name and clock
    mUi->Rect(left, 0, width, 30, {0, 0, 0, 0.45f});
    const int hours = (int)mClock.hour, minutes = (int)((mClock.hour - hours) * 60);
    char clock[32];
    std::snprintf(clock, sizeof(clock), "%02d:%02d%s", hours, minutes, mClock.speed > 0 ? "  >>" : "");
    mUi->Text(font, mScenario.name, 12, 4, kGold);
    mUi->Text(font, clock, 1012 - mUi->TextWidth(font, clock), 4, kText);

    if (mMode) {
        GameContext ctx = Context();
        mMode->DrawHud(ctx);
    }

    // bottom bar: controls
    mUi->Rect(left, Ui::kCanvasHeight - 26, width, 26, {0, 0, 0, 0.45f});
    mUi->TextCentered(small, mMode ? mMode->HelpLine() : "", 512, Ui::kCanvasHeight - 23, kDim);
}

void App::DrawPause() {
    mUi->Rect(mUi->VisibleLeft(), 0, mUi->VisibleWidth(), Ui::kCanvasHeight, {0, 0, 0, 0.55f});
    DrawLogo(60, 420);
    float y = 330;
    if (mUi->Button("RESUME", kButtonX, y, kButtonWidth, kButtonHeight)) mScreen = Screen::InGame;
    y += kButtonGap;
    if (mUi->Button("RESTART SCENARIO", kButtonX, y, kButtonWidth, kButtonHeight)) {
        const Scenario restart = mScenario;   // StartScenario overwrites mScenario
        StartScenario(restart);
    }
    y += kButtonGap;
    if (mUi->Button("MAIN MENU", kButtonX, y, kButtonWidth, kButtonHeight)) ReturnToMenu();
    y += kButtonGap;
    if (mUi->Button("QUIT", kButtonX, y, kButtonWidth, kButtonHeight)) mRunning = false;
}

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_screens.cpp - main menu, scenario lists, loading screen, HUD, pause menu and the shared
// overlays (confirmation box, toast messages, FPS counter) of the App (see app.h)
//
// Everything is laid out on the 1024 x 768 canvas of ui/ui.h, using the original game's artwork:
//   data/user_interface/menu/bg.png              menu backdrop
//   data/user_interface/startup/gl-logo.png      logo, with gl-mask.png as alpha and glow
//   data/user_interface/preplay/main_button_*    buttons (see UiTheme)
//   data/user_interface/preplay/arrowleft.png / arrowright.png   the pause menu's hint pages
#include "app/app.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/strings.h"
#include "render/gpu.h"
#include "hud/splash_screen.h"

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
constexpr float kToastSeconds = 2.5f;
const char* const kBodyFont = "impact";   // fonts.ini [PrePlayMenu] Text = 20 Impact

// main menu / pause menu button column
constexpr float kButtonX = 362, kButtonWidth = 300, kButtonHeight = 46, kButtonGap = 55;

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

void App::DrawIntro(float dt) {
    // gangland.exe Launcher::Init (0x485510): MM_logo_Classic2.png fades in (100 ms), stays 6 s ([0x66f358]) and
    // fades out (200 ms); then, while it loads, the story line data/user_interface/startup/loaderpic.png (512 x 128,
    // centred, fading in; the locale file maps it to data/locale/loaderpic.png - the German text); after loading the 20 frames of data/user_interface/startup/gangland_logo/ burn in with
    // data/sound/fx/logofire.wav and data/sound/ui/intro_logo.wav, then the menu with the glowing logo.
    mIntroTime += dt;
    const float left = mUi->VisibleLeft(), top = mUi->VisibleTop();
    mUi->Rect(left, top, mUi->VisibleWidth(), mUi->VisibleHeight(), {0, 0, 0, 1});
    constexpr float kMmIn = 0.1f, kMmHold = 6.f, kMmOut = 0.2f, kGap = 0.4f, kFrame = 1.f / 12.f, kHoldLogo = 2.2f;
    // Reborn: the original shows the story line as long as it loads; here it fades in, stays and fades out
    constexpr float kStoryIn = 1.f, kStoryHold = 4.f, kStoryOut = 0.6f;
    const float mmEnd = kMmIn + kMmHold + kMmOut;
    const float storyStart = mmEnd + kGap, storyEnd = storyStart + kStoryIn + kStoryHold + kStoryOut;
    const float fireStart = storyEnd + kGap, fireEnd = fireStart + 20 * kFrame, end = fireEnd + kHoldLogo;
    if (mIntroTime >= end) {
        mIntroStage = -1;
        mScreen = Screen::MainMenu;
        GetAudio().PlayMusic("data/streams/theme.ogg");
        return;
    }
    if (mIntroTime < mmEnd) {
        const float alpha = mIntroTime < kMmIn ? mIntroTime / kMmIn : mIntroTime > kMmIn + kMmHold ? 1 - (mIntroTime - kMmIn - kMmHold) / kMmOut : 1.f;
        const float w = 1024, h = 512;
        mUi->Draw(mUi->Image("data/user_interface/startup/MM_logo_Classic2.png"), (Ui::kCanvasWidth - w) * 0.5f,
                  (Ui::kCanvasHeight - h) * 0.5f, w, h, {1, 1, 1, std::clamp(alpha, 0.f, 1.f)});
        return;
    }
    if (mIntroTime >= storyStart && mIntroTime < storyEnd) {
        const float t = mIntroTime - storyStart;
        const float alpha = t < kStoryIn ? t / kStoryIn : t > kStoryIn + kStoryHold ? 1 - (t - kStoryIn - kStoryHold) / kStoryOut : 1.f;
        const std::string story = Tr("data/user_interface/startup/loaderpic.png");   // the language's picture
        const float w = 512, h = 128;   // its own size, as at 1024 x 768
        mUi->Draw(mUi->Image(story), (Ui::kCanvasWidth - w) * 0.5f, (Ui::kCanvasHeight - h) * 0.5f, w, h,
                  {1, 1, 1, std::clamp(alpha, 0.f, 1.f)});
        return;
    }
    if (mIntroTime < fireStart) return;
    if (mIntroStage < 1) {
        mIntroStage = 1;
        GetAudio().PlaySound("data/sound/fx/logofire.wav");
        GetAudio().PlaySound("data/sound/ui/intro_logo.wav");
    }
    const int frame = std::clamp((int)((mIntroTime - fireStart) / kFrame), 0, 19);
    char path[96];
    std::snprintf(path, sizeof path, "data/user_interface/startup/gangland_logo/logo_%02d.png", frame + 1);
    const float w = 768, h = 192, x = (Ui::kCanvasWidth - w) * 0.5f, y = (Ui::kCanvasHeight - h) * 0.5f;
    const float fadeOut = std::clamp((end - mIntroTime) / 0.6f, 0.f, 1.f);
    if (mIntroTime > fireEnd) {   // the light effect (ShowLightEffect): the glow of gl-mask over the lettering
        mUi->SetAdditive(true);
        const float pulse = 0.35f * std::sin(std::min(1.f, (mIntroTime - fireEnd) / kHoldLogo) * 3.14159f);
        mUi->Draw(mUi->Image(path), x - 12, y - 4, w + 24, h + 8, {1.f, 0.55f, 0.2f, pulse * fadeOut});
        mUi->SetAdditive(false);
    }
    mUi->Draw(mUi->Image(path), x, y, w, h, {1, 1, 1, fadeOut});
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
    DrawLogo(14, 560);

    // the active player at the top right (click: change player)
    if (const Profile* profile = ActiveProfile()) {
        const float x = 760, y = 18, w = 244, h = 64;
        const bool hover = mUi->Pressable(x, y, w, h);
        mUi->Rect(x, y, w, h, hover ? UiColor{1, 1, 1, 0.12f} : UiColor{0, 0, 0, 0.45f});
        mUi->Draw(mUi->Image(PortraitImage(profile->portrait)), x + 6, y + 6, 52, 52);
        mUi->Text(mUi->Font(kHeadingFont, 21), profile->name, x + 68, y + 8, kGold);
        mUi->Text(mUi->Font(kHeadingFont, 15), TrF("%1  -  change player", {Tr(DifficultyName(profile->difficulty))}),
                  x + 68, y + 36, kDim);
        if (hover && mUi->Clicked()) GoTo(Screen::PlayerSelect);
    }

    // CONTINUE loads the newest save of the active player (mSaves is refreshed when the menu opens)
    const std::vector<SaveInfo>& saves = mSaves;
    constexpr float kTop = 290, kGap = 52;   // eight buttons (MODS since milestone T.7)
    float y = kTop;
    if (mUi->Button("CONTINUE", kButtonX, y, kButtonWidth, kButtonHeight, !saves.empty()))
        LoadSavedGame(saves.front().path);
    y += kGap;
    if (mUi->Button("SINGLE PLAYER", kButtonX, y, kButtonWidth, kButtonHeight)) GoTo(Screen::PlayerSelect);
    y += kGap;
    if (mUi->Button("LOAD GAME", kButtonX, y, kButtonWidth, kButtonHeight)) GoTo(Screen::LoadGame);
    y += kGap;
    if (mUi->Button("SCENARIOS", kButtonX, y, kButtonWidth, kButtonHeight)) GoTo(Screen::Scenarios);
    y += kGap;
    if (mUi->Button("FREE ROAM", kButtonX, y, kButtonWidth, kButtonHeight)) GoTo(Screen::FreeRoam);
    y += kGap;
    if (mUi->Button("MODS", kButtonX, y, kButtonWidth, kButtonHeight)) {
        mModSelected = mScroll = 0;
        GoTo(Screen::Mods);
    }
    y += kGap;
    if (mUi->Button("SETTINGS", kButtonX, y, kButtonWidth, kButtonHeight)) GoTo(Screen::Settings);
    y += kGap;
    if (mUi->Button("QUIT", kButtonX, y, kButtonWidth, kButtonHeight)) {
        GetAudio().PlaySound("data/sound/ui/outro_logo.wav");   // the original's good-bye (Launcher 0x485510)
        SDL_Delay(400);
        mRunning = false;
    }

    // what CONTINUE would load
    const UiFont* small = mUi->Font(kHeadingFont, 17);
    if (!saves.empty() && mUi->Hover(kButtonX, kTop, kButtonWidth, kButtonHeight))
        mUi->TextCentered(small, saves.front().title + "  -  " + saves.front().created.substr(0, 16), 512, kTop - 20, kText);

    std::string footer = Tr("GANGLAND REBORN  -  new engine, original game data");
    if (mActiveMods > 0) footer += "  -  " + TrF(mActiveMods == 1 ? "%1 mod active" : "%1 mods active", {std::to_string(mActiveMods)});
    const std::string requirement = "requires the original Gangland installation";
    mUi->Text(small, footer, 20, 740, kDim);
    mUi->Text(small, requirement, 1004 - mUi->TextWidth(small, requirement), 740, kDim);
    if (!mStatus.empty()) mUi->TextCentered(small, mStatus, 512, 716, {1, 0.4f, 0.3f, 1});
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
        if (!freeRoam) mUi->Text(small, TrF("Type: %1   -   from %2", {s.type, s.source}), panelX, panelY + 488, kDim);
    }
    if (mUi->Button("START", 690, 680, 200, 48, hasSelection)) {
        mCampaignMissionId.clear();
        StartScenario(list[mSelected]);
    }
    if (mUi->Button("BACK", 60, 680, 200, 48)) GoBack();
}

bool App::DrawLoading() {
    // the original's splash screen (hud/splash_screen.h) with the level's [Startup] picture and story for the
    // campaign (missions, chapters, free roam); Reborn's own scenarios describe themselves on the same picture
    IniFile ini;
    ini.Load(mScenario.level);
    SplashScreen splash;
    splash.image = ini.Get("startup", "splashimage");
    const bool campaignStory = mScenario.IsFreeRoam() || mScenario.type == "mission" || mScenario.type == "conquest" ||
                               mCampaign.Find(mCampaignMissionId);
    if (campaignStory) {
        splash.headline = Tr(ini.Get("startup", "splashheadline"));
        splash.text = Tr(ini.Get("startup", "splashtext"));
    }
    if (const CampaignMission* mission = mCampaign.Find(mCampaignMissionId); mission && splash.headline.empty()) {
        splash.headline = TrF("CONQUEST %1  -  %2", {std::to_string(mission->number), Tr(mission->area)});
        splash.text = mission->name + ".";
    } else if (splash.headline.empty()) {
        splash.headline = mScenario.name;
        splash.text = mScenario.description;
    }
    if (mRestorePending) {
        splash.headline = SaveValue(mRestoreData, "save", "title", splash.headline);
        splash.text = Tr("Loading your saved game.");
    }
    splash.ready = mLevelLoaded;
    if (splash.image.empty()) DrawMenuBackground(0.6f);
    return DrawSplashScreen(*mUi, splash);
}

void App::DrawHud() {
    const UiFont* font = mUi->Font(kHeadingFont, 19);
    const UiFont* small = mUi->Font(kHeadingFont, 17);
    const float left = mUi->VisibleLeft(), width = mUi->VisibleWidth();

    // Reborn's own bars (scenario name, clock, help line): modes with the original's HUD show them only with
    // the debug overlay (F11)
    const bool bars = !mMode || !mMode->OwnsHud() || mDebugOverlay;
    if (bars) {   // top bar: scenario name and clock
        mUi->Rect(left, 0, width, 30, {0, 0, 0, 0.45f});
        const int hours = (int)mClock.hour, minutes = (int)((mClock.hour - hours) * 60);
        char clock[32];
        std::snprintf(clock, sizeof(clock), "%02d:%02d%s", hours, minutes, mClock.speed > 0 ? "  >>" : "");
        mUi->Text(font, mScenario.name, 12, 4, kGold);
        mUi->Text(font, clock, 1012 - mUi->TextWidth(font, clock), 4, kText);
    }

    if (mMode) {
        GameContext ctx = Context();
        ctx.menuOpen = mScreen == Screen::Paused;
        mMode->DrawHud(ctx);
    }

    if (bars) {   // bottom bar: controls
        mUi->Rect(left, Ui::kCanvasHeight - 26, width, 26, {0, 0, 0, 0.45f});
        mUi->TextCentered(small, mMode ? mMode->HelpLine() : "", 512, Ui::kCanvasHeight - 23, kDim);
    }
}

void App::DrawPause() {
    mUi->Rect(mUi->VisibleLeft(), 0, mUi->VisibleWidth(), Ui::kCanvasHeight, {0, 0, 0, 0.55f});
    DrawLogo(30, 380);
    std::string reason;
    const bool canSave = mMode && mMode->CanSave(reason);
    float y = 290;
    if (mUi->Button("RESUME", kButtonX, y, kButtonWidth, kButtonHeight)) mScreen = Screen::InGame;
    y += kButtonGap;
    if (mUi->Button("SAVE GAME", kButtonX, y, kButtonWidth, kButtonHeight, canSave)) GoTo(Screen::SaveGame);
    if (!canSave && !reason.empty())
        mUi->Text(mUi->Font(kHeadingFont, 15), reason, kButtonX + kButtonWidth + 14, y + 14, kDim);
    y += kButtonGap;
    if (mUi->Button("LOAD GAME", kButtonX, y, kButtonWidth, kButtonHeight)) GoTo(Screen::LoadGame);
    y += kButtonGap;
    if (mUi->Button("SETTINGS", kButtonX, y, kButtonWidth, kButtonHeight)) GoTo(Screen::Settings);
    y += kButtonGap;
    if (mUi->Button("RESTART", kButtonX, y, kButtonWidth, kButtonHeight))
        Confirm("Restart from the beginning? Progress since your last save is lost.", [this] {
            const Scenario restart = mScenario;   // StartScenario overwrites mScenario
            StartScenario(restart);
        });
    y += kButtonGap;
    if (mUi->Button("MAIN MENU", kButtonX, y, kButtonWidth, kButtonHeight))
        Confirm("Leave to the main menu? Progress since your last save is lost.", [this] { ReturnToMenu(); });
    y += kButtonGap;
    if (mUi->Button("QUIT GAME", kButtonX, y, kButtonWidth, kButtonHeight))
        Confirm("Quit Gangland Reborn? Progress since your last save is lost.", [this] { mRunning = false; });
    mUi->TextCentered(mUi->Font(kHeadingFont, 15), "F6 quick save  -  F9 quick load", 512, y + 60, kDim);
    DrawPauseGoalAndHints(290, y + kButtonHeight);
}

void App::DrawPauseGoalAndHints(float top, float bottom) {
    // the original's in-game menu (InGameLobby, 0x443bb2 / 0x443d8c) shows "Objective:" with the current goal and
    // "Hints:" with one hint of the level's [Hints] File at a time ("N.  text", 0x444868), paged with the arrows
    // (0x444370: shown only with more than one hint, wrapping round). Reborn: a panel left of the buttons.
    const std::string objective = mMode ? Trim(mMode->ObjectiveText()) : std::string();
    if (objective.empty() && mHints.empty()) return;
    const float right = kButtonX - 24;
    const float left = std::max(mUi->VisibleLeft() + 24, right - 440);
    const float w = right - left, pad = 18;
    mUi->Panel(left, top, w, bottom - top);
    const UiFont* heading = mUi->Font(kHeadingFont, 22);
    const UiFont* body = mUi->Font(kBodyFont, 18);
    float y = top + 14;
    if (!objective.empty()) {
        mUi->Text(heading, "Objective:", left + pad, y, kGold);
        y += 32;
        y += mUi->TextBox(body, objective, left + pad, y, w - 2 * pad, kText) + 22;
    }
    if (mHints.empty()) return;
    mHintIndex = std::clamp(mHintIndex, 0, (int)mHints.size() - 1);
    const float arrowW = 18, arrowH = 36;   // the arrows are 32 x 64
    const float arrowsY = bottom - pad - arrowH;
    y = std::min(y, arrowsY - 150);   // a long objective leaves the hints their room
    mUi->Text(heading, "Hints:", left + pad, y, kGold);
    y += 32;
    // the number apart, so that the hint itself is translated (the .lcl's "hint" texts)
    const std::string number = std::to_string(mHintIndex + 1) + ".  ";
    const float indent = mUi->TextWidthRaw(body, number);
    mUi->TextRaw(body, number, left + pad, y, kText);
    mUi->TextBox(body, mHints[(size_t)mHintIndex], left + pad + indent, y, w - 2 * pad - indent, kText);
    if (mHints.size() < 2) return;
    const int count = (int)mHints.size();
    auto arrow = [&](const char* path, float x, int step) {
        const UiImage* image = mUi->Image(path);
        const bool hover = mUi->Pressable(x - 6, arrowsY, arrowW + 12, arrowH);
        const UiColor tint = hover ? kGold : UiColor{0.85f, 0.85f, 0.85f, 0.9f};
        if (image) mUi->Draw(image, x, arrowsY, arrowW, arrowH, tint);
        else mUi->TextCentered(mUi->Font(kHeadingFont, 26), step < 0 ? "<" : ">", x + arrowW * 0.5f, arrowsY, tint);
        if (hover && mUi->Clicked()) mHintIndex = (mHintIndex + step + count) % count;
    };
    arrow("data/user_interface/preplay/arrowleft.png", left + pad, -1);
    arrow("data/user_interface/preplay/arrowright.png", right - pad - arrowW, +1);
    char page[32];
    std::snprintf(page, sizeof(page), "%d / %d", mHintIndex + 1, count);
    mUi->TextCentered(mUi->Font(kHeadingFont, 16), page, (left + right) * 0.5f, arrowsY + 9, kDim);
}

// ------------------------------------------------------------------------------------------ overlays

void App::Confirm(const std::string& question, std::function<void()> onYes, std::function<void()> onNo) {
    mConfirmText = question;
    mConfirmYes = std::move(onYes);
    mConfirmNo = std::move(onNo);
}

void App::DrawConfirm() {
    mUi->Rect(mUi->VisibleLeft(), mUi->VisibleTop(), mUi->VisibleWidth(), mUi->VisibleHeight(), {0, 0, 0, 0.5f});
    const float w = 560, h = 200, x = (Ui::kCanvasWidth - w) * 0.5f, y = 270;
    mUi->Panel(x, y, w, h);
    std::string text = mConfirmText;
    if (mDisplayPending) {   // counting down to the automatic revert
        char seconds[64];
        std::snprintf(seconds, sizeof(seconds), "%d", (int)std::ceil(15.f - (mTime - mDisplayPendingTime)));
        text = Tr(text) + "  " + TrF("Reverting in %1 s.", {seconds});
    }
    mUi->TextBox(mUi->Font(kBodyFont, 20), text, x + 28, y + 30, w - 56, kText, 0.95f);
    const bool yes = mUi->Button(mDisplayPending ? "KEEP" : "YES", x + 60, y + h - 70, 200, 46);
    const bool no = mUi->Button(mDisplayPending ? "REVERT" : "NO", x + w - 260, y + h - 70, 200, 46);
    if (yes || no) {
        auto action = yes ? mConfirmYes : mConfirmNo;
        mConfirmText.clear();
        if (action) action();
    }
}

void App::DrawToastAndFps() {
    // toast: a short message ("Game saved") fading out at the top
    const float age = mTime - mToastTime;
    if (!mToast.empty() && age < kToastSeconds) {
        const float alpha = std::min(1.f, (kToastSeconds - age) / 0.5f);
        const UiFont* font = mUi->Font(kHeadingFont, 21);
        const float w = mUi->TextWidth(font, mToast) + 40;
        mUi->Rect(512 - w * 0.5f, 40, w, 34, {0, 0, 0, 0.7f * alpha});
        mUi->TextCentered(font, mToast, 512, 45, {1, 0.85f, 0.4f, alpha});
    }
    if (mHeldPause && mScreen == Screen::InGame) {
        const UiFont* font = mUi->Font(kHeadingFont, 30);
        mUi->TextCentered(font, Tr("PAUSED  -  P to go on"), 512, 300, {1, 0.85f, 0.4f, 0.6f + 0.4f * std::fabs(std::sin(mTime * 2.f))});
    }
    if (mSettings.showFps) {
        char fps[180];
        const char* api = gpu::ActiveApi() == gpu::Api::Vulkan ? "Vulkan" : "OpenGL";   // which renderer runs
        if (mScreen == Screen::InGame || mScreen == Screen::Paused)   // with the frame's times and the people drawn
            std::snprintf(fps, sizeof(fps), "%s   %d FPS   sim %.1f ms   draw %.1f ms   people %zu / %zu   calls %zu + %zu",
                          api, (int)std::lround(mFps.Fps()), mSimMs, mDrawMs, mRenderer->CharactersDrawn(),
                          mRenderer->CharactersDrawn() + mRenderer->CharactersCulled(), mRenderer->DrawCalls(), mUi->DrawCalls());
        else
            std::snprintf(fps, sizeof(fps), "%s   %d FPS", api, (int)std::lround(mFps.Fps()));
        const UiFont* font = mUi->Font(kHeadingFont, 17);
        // in the game at the top in the middle, clear of the minimap (top right) and the leader bar (top left)
        const bool game = mScreen == Screen::InGame || mScreen == Screen::Paused;
        const float x = game ? 512 - mUi->TextWidth(font, fps) * 0.5f : mUi->VisibleLeft() + mUi->VisibleWidth() - mUi->TextWidth(font, fps) - 12;
        mUi->Text(font, fps, x, 4, {0.5f, 1, 0.5f, 0.9f});
    }
}

}  // namespace reborn

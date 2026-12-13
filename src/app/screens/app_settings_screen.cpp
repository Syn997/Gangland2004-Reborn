// SPDX-License-Identifier: GPL-3.0-or-later
// app/screens/app_settings_screen.cpp - the settings screen (see app.h and app/settings.h)
//
// Pages on the menu's stage (milestone X: the sub-tabs of SETTINGS), every row a selector ("< value >") or a slider:
//   DISPLAY   display mode, resolution (the screen's own marked native), VSync, frame limit, FPS counter
//   GRAPHICS  the look (Classic / Modern, the film look), weather, HD textures, open building under cursor, render
//             scale - release polish: the effects are no longer switched one by one
//   INTERFACE HUD size, sharp text, language
//   AUDIO     music and effects volume
//   GAMEPLAY  balance, damage numbers, reinforcements
// and the Controls screen's two pages (milestone Q.10, the original's KEY CONFIG and mouse settings): KEYS - every
// general key of core/keys.h; a click on one waits for the new key (Esc keeps the old one) - and CONTROLS - the men's
// and the car's keys, car driving (click / W A S D), running over, drive-bys, and the mouse: border scroll, drag and
// turn speed, inverted drag and turn, and W A S D with men selected (scroll / turn them).
// Changes apply immediately. A new display mode or resolution has to be confirmed within 15 seconds,
// otherwise it is reverted (in case the screen went black). Settings are written when leaving.
#include "app/app.h"
#include "app/screens/menu_layout.h"
#include "game/world/balance.h"

#include "audio/audio.h"
#include "core/keys.h"
#include "core/localization.h"
#include "core/log.h"
#include "render/gpu.h"
#include "render/upscale/upscaler.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace reborn {

namespace {

const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};
const UiColor kCyan{0.35f, 0.9f, 1.f, 1.f};

const char* OnOff(bool value) { return value ? "On" : "Off"; }

constexpr int kFirstControlsPage = 5;   // SETTINGS' sub-tabs 5 and 6 are the Controls screen's KEYS and CONTROLS
// the pages' panel: a little taller than the other tabs' (the CONTROLS page's left column has 11 rows)
constexpr float kPageTop = 172, kPageHeight = 366;

/// SETTINGS' explanation of a row, shown in the strip while the mouse is over it (milestone X); null: none.
const char* RowHelp(const std::string& row) {
    static const std::pair<const char*, const char*> kHelp[] = {
        {"Display mode", "How the game uses the screen: in a window, full screen, or borderless over the whole desktop."},
        {"Resolution", "The size of the picture. Borderless always uses the desktop's size. A new one has to be confirmed within 15 seconds."},
        {"VSync", "Waits for the screen's refresh, so the picture does not tear. Adaptive lets a late frame through at once."},
        {"Frame limit", "The most frames per second the game draws; fewer save power and keep the card cooler."},
        {"Show FPS", "Shows the frames per second on the screen."},
        {"Renderer (after restart)", "Vulkan (the default) or OpenGL. Takes effect when the game starts the next time."},
        {"Look", "Classic draws the city as the original did; Modern adds Reborn's light, shadows and effects (it needs a newer graphics card)."},
        {"Film look", "A film-like colour grade over the modern look."},
        {"Smooth edges", "How the modern look smooths edges: over several frames, with a graphics card maker's upscaler, or by multisampling."},
        {"Ray tracing", "Shadows and reflections traced on a card with ray tracing; Full traces the ambient light too. Costs speed."},
        {"Weather", "Fog and rain, fog and snow (Winter), or always clear weather."},
        {"HD textures", "The HD texture pack, once it was made with UpscaleTextures.bat."},
        {"Smooth characters (after restart)", "Rounder people: their models are smoothed when they load. Takes effect after a restart."},
        {"Open building under cursor", "The building under the mouse is cut open, so you see who is inside."},
        {"Render scale", "Draws the world smaller and scales it up: faster on slower cards at high resolutions. Auto chooses for you."},
        {"Balance", "Reborn's fairer rules, or exactly the original's."},
        {"Damage numbers", "The damage of each hit rises over the man who took it."},
        {"Reinforcements", "In a fight at a guarded business, your idle men nearby run to help."},
        {"HUD size", "The size of the game's panels and buttons; Auto follows the screen's height."},
        {"Sharp text", "Draws the game's text from the system's fonts at the screen's resolution instead of the original's small bitmap fonts."},
        {"Language", "The language of your Gangland copy, or the original English."},
        {"Music volume", "How loud the music plays."},
        {"Effects volume", "How loud the sounds and voices play."},
        {"Car driving", "Drive a car with a right click on where it should go, or with W A S D like the original (the click works too)."},
        {"Run people over", "What a car you drive with the keys does to people in its way."},
        {"Drive-by shooting", "Your men in your cars shoot out of the windows."},
        {"W A S D with men selected", "With men selected, W A S D scroll the view, or turn the men like in the original."},
        {"Border scroll speed", "How fast the view scrolls when the mouse touches the edge of the screen."},
        {"Drag speed (Space)", "How fast the view moves while you hold Space and move the mouse."},
        {"Turn speed (Alt, right drag)", "How fast the view turns while you hold Alt or drag with the right mouse button."},
        {"Invert drag", "Dragging moves the view the other way."},
        {"Invert turning", "Turning goes the other way."}};
    for (const auto& [label, help] : kHelp)
        if (row == label) return help;
    return nullptr;
}

template <typename T>
T Cycle(T value, int step, int count) {
    return (T)(((int)value + step + count) % count);
}

}  // namespace

void App::ChangeDisplay(DisplayMode mode, const Resolution& resolution) {
    mSettings.displayMode = mode;
    mSettings.resolution = resolution;
    ApplyDisplayMode(mWindow, mode, resolution);
}

void App::DrawSettingsShell() {
    static const std::vector<std::string> kPages = {"DISPLAY", "GRAPHICS", "INTERFACE", "AUDIO", "GAMEPLAY", "KEYS", "CONTROLS"};
    const int page = DrawMenuShell(MenuTab::Settings, "SETTINGS", kPages, mSettingsPage);
    if (page < 0 || page == mSettingsPage) return;
    mSettingsPage = page;
    mRebinding = -1;
    if (page >= kFirstControlsPage && mScreen != Screen::Controls) GoTo(Screen::Controls);
    else if (page < kFirstControlsPage && mScreen != Screen::Settings) GoTo(Screen::Settings);
}

void App::DrawSettings() {
    using namespace menu;
    DrawSettingsShell();
    mSettingsPage = std::clamp(mSettingsPage, 0, kFirstControlsPage - 1);
    mUi->Frame(kLeft, kPageTop, kWidth, kPageHeight);

    // one column in the middle; GRAPHICS has up to ten rows: two columns
    const bool twoColumns = mSettingsPage == 1;
    const float w = twoColumns ? (kWidth - 60) / 2 : 560, rowH = 36, gap = 4;
    float x = twoColumns ? kLeft + 20 : kLeft + (kWidth - w) * 0.5f;
    float y = kPageTop + 18;
    auto row = [&] {
        y += rowH + gap;
        if (twoColumns && y + rowH > kPageTop + kPageHeight - 14 && x < kLeft + 100) {   // on in the second column
            x += w + 20;
            y = kPageTop + 18;
        }
    };
    auto show = [&](int page) { return mSettingsPage == page; };

    // --- display
    const DisplayMode oldMode = mSettings.displayMode;
    const Resolution oldResolution = mSettings.resolution;
    bool displayChanged = false;
    if (show(0)) {
    if (int step = mUi->Selector("Display mode", DisplayModeName(mSettings.displayMode), x, y, w, rowH)) {
        ChangeDisplay(Cycle(mSettings.displayMode, step, 3), mSettings.resolution);
        displayChanged = true;
    }
    row();

    const bool borderless = mSettings.displayMode == DisplayMode::Borderless;
    const std::vector<Resolution> resolutions = AvailableResolutions(mWindow);
    char resolutionText[32];
    std::snprintf(resolutionText, sizeof(resolutionText), "%d x %d", mSettings.resolution.width, mSettings.resolution.height);
    const Resolution desktop = DesktopResolution(mWindow);
    std::string resolutionValue = resolutionText;
    if (mSettings.resolution == desktop) resolutionValue += Tr(" (native)");
    if (borderless && desktop.width > 0) {   // borderless always shows the desktop's own size
        std::snprintf(resolutionText, sizeof(resolutionText), "%d x %d", desktop.width, desktop.height);
        resolutionValue = Tr("Desktop") + " " + resolutionText;
    }
    if (int step = mUi->Selector("Resolution", resolutionValue, x, y, w, rowH, !borderless)) {
        // largest first in the list, so "right" goes to the next smaller one
        auto it = std::find(resolutions.begin(), resolutions.end(), mSettings.resolution);
        int index = it == resolutions.end() ? 0 : (int)(it - resolutions.begin());
        index = (index + step + (int)resolutions.size()) % (int)resolutions.size();
        ChangeDisplay(mSettings.displayMode, resolutions[index]);
        displayChanged = true;
    }
    row();

    std::string vsync = VSyncName(mSettings.vsync);
    if (mSettings.vsync == VSyncMode::Adaptive && mActiveVSync != VSyncMode::Adaptive) vsync = Tr(vsync) + Tr(" (not supported: On)");
    if (int step = mUi->Selector("VSync", vsync, x, y, w, rowH)) {
        mSettings.vsync = Cycle(mSettings.vsync, step, 3);
        mActiveVSync = ApplyVSync(mSettings.vsync);
    }
    row();

    const std::vector<int>& limits = FrameLimitChoices();
    if (int step = mUi->Selector("Frame limit", FrameLimitName(mSettings.frameLimit), x, y, w, rowH)) {
        auto it = std::find(limits.begin(), limits.end(), mSettings.frameLimit);
        int index = it == limits.end() ? 0 : (int)(it - limits.begin());
        mSettings.frameLimit = limits[(index + step + (int)limits.size()) % (int)limits.size()];
    }
    row();
    if (mUi->Selector("Show FPS", OnOff(mSettings.showFps), x, y, w, rowH)) mSettings.showFps = !mSettings.showFps;
    row();
    }

    // --- graphics
    if (show(1)) {
    {   // Vulkan (the default) or OpenGL; the window and the device are made at start, so from the next one
        std::string value = mSettings.vulkan ? "Vulkan" : "OpenGL";
        if (mSettings.vulkan && gpu::ActiveApi() != gpu::Api::Vulkan) value += Tr(" (not available: OpenGL)");
        if (mUi->Selector("Renderer (after restart)", value, x, y, w, rowH)) mSettings.vulkan = !mSettings.vulkan;
        row();
    }
    // release polish: the look is one switch - Classic (the original's renderer) or Modern (everything Reborn adds);
    // the modern look needs OpenGL 4.5, older cards keep the classic one
    const bool canModern = mRenderer->RemasterSupported();
    const bool modern = canModern && mSettings.modernLook;
    if (mUi->Selector("Look", modern ? "Modern" : "Classic", x, y, w, rowH, canModern) && canModern) {
        mSettings.modernLook = !mSettings.modernLook;
        ApplyLook();
    }
    row();
    if (modern) {   // the modern look's options: a film grade, and how it smooths edges (milestone S.2)
        if (mUi->Selector("Film look", OnOff(mSettings.filmLook), x, y, w, rowH)) {
            mSettings.filmLook = !mSettings.filmLook;
            ApplyLook();
        }
        row();
        // milestone S.4: Reborn's TAA, the GPU makers' upscalers whose library is there (Vulkan), 4x multisampling
        {
            int choices[5], count = 0, current = 0;   // -1 multisample, else upscale::Kind
            for (int kind : {0, 1, 2, 3})
                if (kind == 0 || upscale::Available((upscale::Kind)kind)) choices[count++] = kind;
            choices[count++] = -1;
            const int now = mSettings.temporalAa ? mSettings.upscaler : -1;
            for (int i = 0; i < count; ++i)
                if (choices[i] == now) current = i;
            const char* value = now < 0 ? "Multisample" : now == 0 ? "Temporal" : upscale::Name((upscale::Kind)now);
            if (int step = mUi->Selector("Smooth edges", value, x, y, w, rowH)) {
                const int next = choices[(current + (step > 0 ? 1 : count - 1)) % count];
                mSettings.temporalAa = next >= 0;
                mSettings.upscaler = std::max(0, next);
                ApplyLook();
            }
        }
        row();
        // milestone S.5: the sun's and the lamps' shadows and the reflections traced (Vulkan, a card with ray tracing);
        // Full: the ambient light too (global illumination)
        if (mRenderer->RayTracingSupported()) {
            const char* value = mSettings.rayTracing == 0 ? "Off" : mSettings.rayTracing == 1 ? "On" : "Full";
            if (int step = mUi->Selector("Ray tracing", value, x, y, w, rowH)) {
                mSettings.rayTracing = (mSettings.rayTracing + (step > 0 ? 1 : 2)) % 3;
                ApplyLook();
            }
            row();
        }
    }
    // milestone G.10 / G.11: Off, On (fog and rain), Winter (fog and snow)
    if (mUi->Selector("Weather", mSettings.weather == 2 ? "Winter" : OnOff(mSettings.weather != 0), x, y, w, rowH))
        mSettings.weather = (mSettings.weather + 1) % 3;
    row();
    // milestone M.1: the HD texture pack, once made with UpscaleTextures.bat
    if (mUi->Selector("HD textures", mTexturePack ? OnOff(mSettings.hdTextures) : "Not made yet", x, y, w, rowH,
                      mTexturePack != nullptr) && mTexturePack) {
        mSettings.hdTextures = !mSettings.hdTextures;
        mRenderer->Textures().SetHd(mSettings.hdTextures);
    }
    row();
    // rounder people (game/characters/character_smooth.h): the meshes are made when a type loads, so from the next start
    if (mUi->Selector("Smooth characters (after restart)", OnOff(mSettings.smoothCharacters), x, y, w, rowH))
        mSettings.smoothCharacters = !mSettings.smoothCharacters;
    row();
    if (mUi->Selector("Open building under cursor", OnOff(mSettings.cursorOpens), x, y, w, rowH))
        mSettings.cursorOpens = !mSettings.cursorOpens;
    row();
    // milestone G.8: the world drawn smaller and upscaled with AMD FSR 1 (for slower cards at 4K; modern look) - or
    // with the upscaler chosen under Smooth edges (milestone S.4)
    if (modern && mRenderer->UpscalingSupported()) {
        static const int kScales[] = {0, 100, 77, 67, 59, 50};
        int index = 0;
        for (int i = 0; i < 6; ++i)
            if (kScales[i] == mSettings.renderScale) index = i;
        const std::string value = mSettings.renderScale == 0 ? Tr("Auto") : std::to_string(mSettings.renderScale) + "%";
        if (int step = mUi->Selector("Render scale", value, x, y, w, rowH)) {
            index = (index + (step > 0 ? 1 : 5)) % 6;
            mSettings.renderScale = kScales[index];
            mRenderSettings.renderScale = mSettings.renderScale > 0 ? mSettings.renderScale / 100.f : mAutoRenderScale;
        }
        row();
    }
    }
    // --- gameplay
    if (show(4)) {
    // milestone T.5: Reborn's fairer rules or the original's (game/world/balance.h)
    if (mUi->Selector("Balance", mSettings.rebornBalance ? "Reborn" : "Original", x, y, w, rowH)) {
        mSettings.rebornBalance = !mSettings.rebornBalance;
        SetRebornBalance(mSettings.rebornBalance);
    }
    row();
    if (mUi->Selector("Damage numbers", OnOff(mSettings.damageNumbers), x, y, w, rowH))
        mSettings.damageNumbers = !mSettings.damageNumbers;
    row();
    if (mUi->Selector("Reinforcements", OnOff(mSettings.reinforce), x, y, w, rowH))   // T.2
        mSettings.reinforce = !mSettings.reinforce;
    row();
    }
    // --- interface
    if (show(2)) {
    // milestone Q.5: the HUD always follows the screen height (the original's size at 1200 lines); 100 % shows as Auto
    char hudSize[16];
    std::snprintf(hudSize, sizeof hudSize, "%d%%", (int)std::lround(mSettings.hudScale * 100));
    if (std::fabs(mSettings.hudScale - 1.f) < 0.01f) std::snprintf(hudSize, sizeof hudSize, "Auto");
    if (int step = mUi->Selector("HUD size", hudSize, x, y, w, rowH))   // 75% .. 200% in steps of 25%
        mSettings.hudScale = std::clamp(std::round(mSettings.hudScale * 4 + step) / 4.f, 0.75f, 2.f);
    row();
    // milestone R: the game's bitmap fonts redrawn from the system's TrueType fonts at the screen's resolution
    if (mUi->Selector("Sharp text", OnOff(mSettings.sharpText), x, y, w, rowH)) {
        mSettings.sharpText = !mSettings.sharpText;
        mUi->SetSharpText(mSettings.sharpText);
    }
    row();
    // the language of your game copy (core/localization.h) or the original English
    Localization& language = GetLocalization();
    if (language.HasTranslation()) {
        const std::string name = mSettings.language == "english" ? std::string("English") : language.CopyLanguage();
        if (mUi->Selector("Language", name, x, y, w, rowH)) {
            mSettings.language = mSettings.language == "english" ? "auto" : "english";
            language.Select(mSettings.language);
            mUi->ForgetImages();   // pictures with text in them come from the copy's language
        }
        row();
    }
    }

    // --- audio
    if (show(3)) {
    if (mUi->Slider("Music volume", mSettings.musicVolume, x, y, w, rowH)) GetAudio().SetMusicVolume(mSettings.musicVolume);
    row();
    if (mUi->Slider("Effects volume", mSettings.effectsVolume, x, y, w, rowH)) {
        GetAudio().SetSoundVolume(mSettings.effectsVolume);
    }
    row();
    }

    if (displayChanged && !mDisplayPending) {
        mDisplayPending = true;
        mDisplayPendingTime = mTime;
        mPreviousDisplayMode = oldMode;
        mPreviousResolution = oldResolution;
        Confirm("Keep these display settings?", [this] { mDisplayPending = false; }, [this] {
            mDisplayPending = false;
            ChangeDisplay(mPreviousDisplayMode, mPreviousResolution);
        });
    }

    if (mUi->Button("DEFAULTS", kRight - 144, kButtonY, 144, kButtonH))
        Confirm("Reset all settings to their defaults?", [this] {
            mSettings = Settings();
            ResetKeys();
            UseDesktopDisplay(mSettings);
            ApplySettings(true);
        });
    DrawSettingsHelp();
}

void App::DrawSettingsHelp() {
    // the strip's help line: the hovered row's explanation, else where the settings go
    using namespace menu;
    const char* help = RowHelp(mUi->HoveredRow());
    const bool row = help != nullptr;
    const float x = WorldVisible() ? kLeft + 160 : kLeft;   // (over the paused game BACK is there)
    mUi->TextBox(mUi->Font("impact", row ? 16 : 15), row ? help : "Changes apply immediately. Saved in Reborn/settings.ini", x,
                 kHelpY - (row ? 12 : 2), kRight - 144 - 24 - x, row ? UiColor{0.92f, 0.9f, 0.86f, 1} : kDim, 1.f, 0, 3);
}

void App::DrawControls() {
    using namespace menu;
    DrawSettingsShell();
    mSettingsPage = std::clamp(mSettingsPage, kFirstControlsPage, kFirstControlsPage + 1);
    mUi->Frame(kLeft, kPageTop, kWidth, kPageHeight);
    const float top = kPageTop + 14, colW = (kWidth - 60) / 2, secondX = kLeft + 40 + colW;
    const float w = colW, keyH = 24, keyGap = 2, rowH = 30, gap = 2;
    float x = kLeft + 20, y = top;
    const UiFont* group = mUi->Font("impact", 19);
    const UiFont* font = mUi->Font("impact", 17);
    auto heading = [&](const char* text) {
        mUi->Text(group, Tr(text), x, y + 2, kCyan);
        mUi->Rect(x, y + 26, w, 2, {0.1f, 0.75f, 0.95f, 0.5f});
        y += 32;
    };
    auto keyRow = [&](KeyAction action) {
        const bool waiting = mRebinding == (int)action;
        const bool hover = mUi->Pressable(x, y, w, keyH) && mRebinding < 0;
        mUi->Rect(x, y, w, keyH, waiting ? UiColor{0.95f, 0.55f, 0.15f, 0.25f}
                                         : hover ? UiColor{1, 1, 1, 0.09f} : UiColor{0, 0, 0, 0.35f});
        const float textY = y + (keyH - (font ? font->size : 0) * 1.15f) * 0.5f;
        mUi->TextFit(font, KeyInfo(action).name, x + 14, textY, w * 0.6f - 14, {0.92f, 0.9f, 0.86f, 1});
        std::string value = Tr(KeyName(BoundKey(action)));
        UiColor color = KeyClashes(action) ? UiColor{1, 0.35f, 0.3f, 1} : UiColor{1, 0.82f, 0.38f, 1};
        if (waiting) {
            value = Tr("Press a key - Esc keeps it");
            color = std::fmod(mTime, 0.8f) < 0.5f ? kCyan : UiColor{0.35f, 0.9f, 1.f, 0.4f};
        }
        mUi->TextCentered(font, value, x + w * 0.76f, textY, color);
        if (hover && mUi->Clicked()) mRebinding = (int)action;
        y += keyH + keyGap;
    };

    // --- KEYS: the general keys in two columns
    if (mSettingsPage == kFirstControlsPage) {
        int general = 0, shown = 0;
        for (int i = 0; i < (int)KeyAction::Count; ++i) general += KeyInfo((KeyAction)i).group == KeyGroup::General;
        for (int i = 0; i < (int)KeyAction::Count; ++i) {
            if (KeyInfo((KeyAction)i).group != KeyGroup::General) continue;
            if (shown++ == (general + 1) / 2) {
                x = secondX;
                y = top;
            }
            keyRow((KeyAction)i);
        }
        mUi->TextBox(mUi->Font("impact", 15), "Click a key, then press the new one. Fixed: arrows scroll, 0 - 9 select a group (Ctrl + number: make one), "
                     "F1 - F4 the function bar, F6 quick save, F9 quick load, Esc the menu", WorldVisible() ? kLeft + 160 : kLeft,
                     kHelpY - 10, kPrimaryX - kLeft - (WorldVisible() ? 190 : 30), kDim);
        if (mUi->Button("DEFAULT KEYS", kRight - 144, kButtonY, 144, kButtonH) && mRebinding < 0) ResetKeys();
        return;
    }

    // --- CONTROLS: the men's and the car's keys (left), the mouse (right)
    heading("MEN");
    for (int i = 0; i < (int)KeyAction::Count; ++i)
        if (KeyInfo((KeyAction)i).group == KeyGroup::Character) keyRow((KeyAction)i);
    y += 4;
    heading("CARS");
    keyRow(KeyAction::VehicleView);
    // cars driven by a right click (Reborn) or with W A S D (the original; the click works too)
    if (mUi->Selector("Car driving", mSettings.keyDriving ? "W A S D keys" : "Click", x, y, w, rowH))
        mSettings.keyDriving = !mSettings.keyDriving;
    y += rowH + gap;
    // milestone T.6: what a car driven with the keys does to people in its way; your men shooting out of your cars
    static const char* const kRunOver[3] = {"Off", "Not your men", "Everybody"};
    if (const int step = mUi->Selector("Run people over", kRunOver[std::clamp(mSettings.runOver, 0, 2)], x, y, w, rowH))
        mSettings.runOver = (mSettings.runOver + step + 3) % 3;
    y += rowH + gap;
    if (mUi->Selector("Drive-by shooting", OnOff(mSettings.driveBy), x, y, w, rowH)) mSettings.driveBy = !mSettings.driveBy;

    x = secondX;
    y = top;
    heading("MOUSE");
    // the original's W A S D turned the selected men; Reborn scrolls with them unless this is set
    if (mUi->Selector("W A S D with men selected", mSettings.keysTurnMen ? "Turn them" : "Scroll", x, y, w, rowH))
        mSettings.keysTurnMen = !mSettings.keysTurnMen;
    y += rowH + gap;
    mUi->Slider("Border scroll speed", mSettings.borderScroll, x, y, w, rowH);
    y += rowH + gap;
    mUi->Slider("Drag speed (Space)", mSettings.dragSpeed, x, y, w, rowH);
    y += rowH + gap;
    mUi->Slider("Turn speed (Alt, right drag)", mSettings.rotateSpeed, x, y, w, rowH);
    y += rowH + gap;
    if (mUi->Selector("Invert drag", OnOff(mSettings.invertDrag), x, y, w, rowH)) mSettings.invertDrag = !mSettings.invertDrag;
    y += rowH + gap;
    if (mUi->Selector("Invert turning", OnOff(mSettings.invertRotation), x, y, w, rowH))
        mSettings.invertRotation = !mSettings.invertRotation;
    if (mUi->Button("DEFAULT KEYS", kRight - 144, kButtonY, 144, kButtonH) && mRebinding < 0) ResetKeys();
    DrawSettingsHelp();
}

}  // namespace reborn

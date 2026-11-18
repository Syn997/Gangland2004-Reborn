// app/app_settings_screen.cpp - the settings screen (see app.h and app/settings.h)
//
// One page in three groups, every row a selector ("< value >") or a slider:
//   DISPLAY   display mode, resolution, VSync, frame limit, FPS counter
//   GRAPHICS  shadows, building cut-away
//   AUDIO     music and effects volume
// Changes apply immediately. A new display mode or resolution has to be confirmed within 15 seconds,
// otherwise it is reverted (in case the screen went black). Settings are written when leaving.
#include "app/app.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace reborn {

namespace {

const UiColor kGold{1.f, 0.78f, 0.32f, 1.f};
const UiColor kDim{0.65f, 0.63f, 0.6f, 1.f};
const UiColor kCyan{0.35f, 0.9f, 1.f, 1.f};

const char* OnOff(bool value) { return value ? "On" : "Off"; }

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

void App::DrawSettings() {
    if (!WorldVisible()) DrawMenuBackground(0.6f);
    else mUi->Rect(mUi->VisibleLeft(), 0, mUi->VisibleWidth(), Ui::kCanvasHeight, {0, 0, 0, 0.65f});
    mUi->Text(mUi->Font("impact", 50), Tr("SETTINGS"), 34, 22, kGold, 0.9f);

    // two columns (milestone G.7: the graphics options no longer fit under each other): display, interface and
    // audio on the left, graphics on the right
    constexpr float kLeft = 34, kRight = 520, kTop = 92;
    float x = kLeft;
    const float w = 470, rowH = 36, gap = 6;
    float y = kTop;
    const UiFont* group = mUi->Font("impact", 21);
    auto heading = [&](const char* text) {
        mUi->Text(group, Tr(text), x, y + 6, kCyan);
        mUi->Rect(x, y + 32, w, 2, {0.1f, 0.75f, 0.95f, 0.5f});
        y += 42;
    };
    auto row = [&] { y += rowH + gap; };

    // --- display
    heading("DISPLAY");
    const DisplayMode oldMode = mSettings.displayMode;
    const Resolution oldResolution = mSettings.resolution;
    bool displayChanged = false;
    if (int step = mUi->Selector("Display mode", DisplayModeName(mSettings.displayMode), x, y, w, rowH)) {
        ChangeDisplay(Cycle(mSettings.displayMode, step, 3), mSettings.resolution);
        displayChanged = true;
    }
    row();

    const bool borderless = mSettings.displayMode == DisplayMode::Borderless;
    const std::vector<Resolution> resolutions = AvailableResolutions(mWindow);
    char resolutionText[32];
    std::snprintf(resolutionText, sizeof(resolutionText), "%d x %d", mSettings.resolution.width, mSettings.resolution.height);
    if (int step = mUi->Selector("Resolution", borderless ? "Desktop" : resolutionText, x, y, w, rowH, !borderless)) {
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

    const float leftY = y;
    // --- graphics (right column)
    x = kRight;
    y = kTop;
    heading("GRAPHICS");
    if (mUi->Selector("Shadows", OnOff(mSettings.shadows), x, y, w, rowH)) {
        mSettings.shadows = !mSettings.shadows;
        mRenderSettings.shadows = mSettings.shadows;
    }
    row();
    if (mUi->Selector("Building cut-away", OnOff(mSettings.cutAway), x, y, w, rowH))
        mSettings.cutAway = !mSettings.cutAway;
    row();
    if (mUi->Selector("Open building under cursor", OnOff(mSettings.cursorOpens), x, y, w, rowH))
        mSettings.cursorOpens = !mSettings.cursorOpens;
    row();
    // milestone G.6: the remastered look needs OpenGL 4.5; older cards keep the original look
    const bool canRemaster = mRenderer->RemasterSupported();
    if (mUi->Selector("Look", canRemaster && mSettings.remaster ? "Remaster" : "Original", x, y, w, rowH) && canRemaster) {
        mSettings.remaster = !mSettings.remaster;
        mRenderSettings.remaster = mSettings.remaster;
    }
    row();
    // milestone G.10: morning fog and rain (both looks)
    // G.11: Off, On (fog and rain), Winter (fog and snow)
    if (mUi->Selector("Weather", mSettings.weather == 2 ? "Winter" : OnOff(mSettings.weather != 0), x, y, w, rowH))
        mSettings.weather = (mSettings.weather + 1) % 3;
    row();
    // milestone G.7: the remaster's effects one by one (only while it is on)
    if (canRemaster && mSettings.remaster) {
        if (mUi->Selector("Smooth edges", OnOff(mSettings.smoothEdges), x, y, w, rowH))
            mRenderSettings.smoothEdges = mSettings.smoothEdges = !mSettings.smoothEdges;
        row();
        if (mUi->Selector("Shading in corners", OnOff(mSettings.occlusion), x, y, w, rowH))
            mRenderSettings.occlusion = mSettings.occlusion = !mSettings.occlusion;
        row();
        if (mUi->Selector("Glow", OnOff(mSettings.glow), x, y, w, rowH))
            mRenderSettings.glow = mSettings.glow = !mSettings.glow;
        row();
        // milestone G.8: the world drawn smaller and upscaled with AMD FSR 1 (for 4K)
        if (mRenderer->UpscalingSupported()) {
            static const int kScales[] = {0, 100, 77, 67, 59, 50};
            int index = 0;
            for (int i = 0; i < 6; ++i)
                if (kScales[i] == mSettings.renderScale) index = i;
            const std::string value = mSettings.renderScale == 0 ? Tr("Auto") : std::to_string(mSettings.renderScale) + "%";
            if (int step = mUi->Selector("Render scale (FSR)", value, x, y, w, rowH)) {
                index = (index + (step > 0 ? 1 : 5)) % 6;
                mSettings.renderScale = kScales[index];
                mRenderSettings.renderScale = mSettings.renderScale / 100.f;
            }
            row();
        }
    }
    // --- interface (left column again)
    x = kLeft;
    y = leftY;
    heading("INTERFACE");
    char hudSize[16];
    std::snprintf(hudSize, sizeof hudSize, "%d%%", (int)std::lround(mSettings.hudScale * 100));
    if (int step = mUi->Selector("HUD size", hudSize, x, y, w, rowH))   // 75% .. 200% in steps of 25%
        mSettings.hudScale = std::clamp(std::round(mSettings.hudScale * 4 + step) / 4.f, 0.75f, 2.f);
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

    // --- audio
    heading("AUDIO");
    if (mUi->Slider("Music volume", mSettings.musicVolume, x, y, w, rowH)) GetAudio().SetMusicVolume(mSettings.musicVolume);
    row();
    if (mUi->Slider("Effects volume", mSettings.effectsVolume, x, y, w, rowH)) {
        GetAudio().SetSoundVolume(mSettings.effectsVolume);
    }
    row();

    mUi->Text(mUi->Font("impact", 15), "Saved in Reborn/settings.ini", x, y + 4, kDim);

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

    if (mUi->Button("RESET", 790, 700, 200, 48))
        Confirm("Reset all settings to their defaults?", [this] {
            mSettings = Settings();
            ApplySettings(true);
        });
    if (mUi->Button("BACK", 34, 700, 200, 48)) GoBack();
}

}  // namespace reborn

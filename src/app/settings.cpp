// SPDX-License-Identifier: GPL-3.0-or-later
// app/settings.cpp - see settings.h
#include "app/settings.h"

#include "core/ini_file.h"
#include "core/keys.h"
#include "core/log.h"
#include "render/gpu.h"
#include "core/strings.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace reborn {

namespace {

DisplayMode ParseDisplayMode(const std::string& text) {
    const std::string t = ToLower(text);
    if (t == "borderless") return DisplayMode::Borderless;
    if (t == "fullscreen") return DisplayMode::Fullscreen;
    return DisplayMode::Windowed;
}

VSyncMode ParseVSync(const std::string& text) {
    const std::string t = ToLower(text);
    if (t == "off" || t == "0") return VSyncMode::Off;
    if (t == "adaptive") return VSyncMode::Adaptive;
    return VSyncMode::On;
}

}  // namespace

// ------------------------------------------------------------------------------------------ file

bool Settings::Load(const std::string& diskPath) {
    std::ifstream in(fs::u8path(diskPath), std::ios::binary);
    if (!in) return false;
    std::stringstream text;
    text << in.rdbuf();
    IniFile ini;
    ini.Parse(text.str());

    displayMode = ParseDisplayMode(ini.Get("display", "mode", DisplayModeName(displayMode)));
    resolution.width = std::max(640, ini.GetInt("display", "width", resolution.width));
    resolution.height = std::max(480, ini.GetInt("display", "height", resolution.height));
    vsync = ParseVSync(ini.Get("display", "vsync", "on"));
    frameLimit = std::clamp(ini.GetInt("display", "framelimit", frameLimit), 0, 1000);
    showFps = ini.GetInt("display", "showfps", showFps) != 0;
    cursorOpens = ini.GetInt("graphics", "cursoropens", cursorOpens) != 0;
    {   // classic | modern; the names of earlier versions: original -> classic, remaster -> modern, cinematic -> modern
        // with the film look
        const std::string look = ToLower(Trim(ini.Get("graphics", "look", "modern")));
        modernLook = look != "classic" && look != "original";
        filmLook = ini.GetInt("graphics", "filmlook", look == "cinematic" ? 1 : 0) != 0;
        const std::string smooth = ToLower(Trim(ini.Get("graphics", "smoothedges", "temporal")));
        temporalAa = smooth != "multisample";
        upscaler = smooth == "fsr3" ? 1 : smooth == "dlss" ? 2 : smooth == "xess" ? 3 : 0;
    }
    vulkan = ToLower(Trim(ini.Get("graphics", "renderer", "vulkan"))) != "opengl";
    rayTracing = std::clamp(ini.GetInt("graphics", "raytracing", rayTracing), 0, 2);
    weather = std::clamp(ini.GetInt("graphics", "weather", weather), 0, 2);
    hdTextures = ini.GetInt("graphics", "hdtextures", hdTextures) != 0;
    smoothCharacters = ini.GetInt("graphics", "smoothcharacters", smoothCharacters) != 0;
    {
        const std::string scale = ToLower(ini.Get("graphics", "renderscale", "auto"));
        renderScale = scale == "auto" ? 0 : std::clamp(std::atoi(scale.c_str()), 33, 100);
    }
    musicVolume = std::clamp(ini.GetFloat("audio", "music", musicVolume), 0.f, 1.f);
    effectsVolume = std::clamp(ini.GetFloat("audio", "effects", effectsVolume), 0.f, 1.f);
    hudScale = std::clamp(ini.GetFloat("interface", "hudscale", hudScale), 0.75f, 2.f);
    language = ToLower(Trim(ini.Get("interface", "language", language))) == "english" ? "english" : "auto";
    sharpText = ini.GetInt("interface", "sharptext", sharpText) != 0;
    keyDriving = ToLower(Trim(ini.Get("controls", "cardriving", "click"))) == "keys";
    keysTurnMen = ini.GetInt("controls", "keysturnmen", keysTurnMen) != 0;
    {
        const std::string runOverText = ToLower(Trim(ini.Get("controls", "runover", "others")));
        runOver = runOverText == "off" ? 0 : runOverText == "all" ? 2 : 1;
    }
    driveBy = ini.GetInt("controls", "driveby", driveBy) != 0;
    borderScroll = std::clamp(ini.GetFloat("controls", "borderscroll", borderScroll), 0.f, 1.f);
    dragSpeed = std::clamp(ini.GetFloat("controls", "dragspeed", dragSpeed), 0.f, 1.f);
    rotateSpeed = std::clamp(ini.GetFloat("controls", "rotatespeed", rotateSpeed), 0.f, 1.f);
    invertDrag = ini.GetInt("controls", "invertdrag", invertDrag) != 0;
    invertRotation = ini.GetInt("controls", "invertrotation", invertRotation) != 0;
    rebornBalance = ToLower(Trim(ini.Get("gameplay", "balance", "reborn"))) != "original";
    damageNumbers = ini.GetInt("gameplay", "damagenumbers", damageNumbers) != 0;
    reinforce = ini.GetInt("gameplay", "reinforce", reinforce) != 0;
    LoadKeys(ini);
    return true;
}

bool Settings::Save(const std::string& diskPath) const {
    std::ofstream out(fs::u8path(diskPath), std::ios::binary);
    if (!out) {
        LogWarn("settings: cannot write %s", diskPath.c_str());
        return false;
    }
    std::string mode = DisplayModeName(displayMode);
    std::string sync = VSyncName(vsync);
    out << "; Gangland Reborn settings (written by the game, safe to edit)\n"
        << "[Display]\n"
        << "Mode = " << ToLower(mode) << "\n"
        << "Width = " << resolution.width << "\n"
        << "Height = " << resolution.height << "\n"
        << "VSync = " << ToLower(sync) << "\n"
        << "FrameLimit = " << frameLimit << "\n"
        << "ShowFps = " << (showFps ? 1 : 0) << "\n\n"
        << "[Graphics]\n"
        << "Look = " << (modernLook ? "modern" : "classic") << "\n"
        << "FilmLook = " << (filmLook ? 1 : 0) << "\n"
        << "SmoothEdges = "
        << (!temporalAa ? "multisample" : upscaler == 1 ? "fsr3" : upscaler == 2 ? "dlss" : upscaler == 3 ? "xess" : "temporal")
        << "\n"
        << "Renderer = " << (vulkan ? "vulkan" : "opengl") << "\n"
        << "RayTracing = " << rayTracing << "\n"
        << "Weather = " << weather << "\n"
        << "HdTextures = " << (hdTextures ? 1 : 0) << "\n"
        << "SmoothCharacters = " << (smoothCharacters ? 1 : 0) << "\n"
        << "CursorOpens = " << (cursorOpens ? 1 : 0) << "\n"
        << "RenderScale = " << (renderScale > 0 ? std::to_string(renderScale) : std::string("auto")) << "\n\n"
        << "[Interface]\n"
        << "HudScale = " << hudScale << "\n"
        << "Language = " << language << "\n"
        << "SharpText = " << (sharpText ? 1 : 0) << "\n\n"
        << "[Controls]\n"
        << "CarDriving = " << (keyDriving ? "keys" : "click") << "\n"
        << "KeysTurnMen = " << (keysTurnMen ? 1 : 0) << "\n"
        << "RunOver = " << (runOver == 0 ? "off" : runOver == 2 ? "all" : "others") << "\n"
        << "DriveBy = " << (driveBy ? 1 : 0) << "\n"
        << "BorderScroll = " << borderScroll << "\n"
        << "DragSpeed = " << dragSpeed << "\n"
        << "RotateSpeed = " << rotateSpeed << "\n"
        << "InvertDrag = " << (invertDrag ? 1 : 0) << "\n"
        << "InvertRotation = " << (invertRotation ? 1 : 0) << "\n\n";
    SaveKeys(out);
    out << "\n"
        << "[Gameplay]\n"
        << "Balance = " << (rebornBalance ? "reborn" : "original") << "\n"
        << "DamageNumbers = " << (damageNumbers ? 1 : 0) << "\n"
        << "Reinforce = " << (reinforce ? 1 : 0) << "\n\n"
        << "[Audio]\n"
        << "Music = " << musicVolume << "\n"
        << "Effects = " << effectsVolume << "\n";
    return true;
}

// ------------------------------------------------------------------------------------------ names

const char* DisplayModeName(DisplayMode mode) {
    switch (mode) {
    case DisplayMode::Borderless: return "Borderless";
    case DisplayMode::Fullscreen: return "Fullscreen";
    default: return "Windowed";
    }
}

const char* VSyncName(VSyncMode mode) {
    switch (mode) {
    case VSyncMode::Off: return "Off";
    case VSyncMode::Adaptive: return "Adaptive";
    default: return "On";
    }
}

std::string FrameLimitName(int fps) {
    return fps <= 0 ? "Unlimited" : std::to_string(fps) + " FPS";
}

const std::vector<int>& FrameLimitChoices() {
    static const std::vector<int> choices = {0, 30, 60, 75, 90, 120, 144, 165, 240};
    return choices;
}

Resolution DesktopResolution(SDL_Window* window) {
    SDL_DisplayMode desktop{};
    const int display = window ? std::max(0, SDL_GetWindowDisplayIndex(window)) : 0;
    if (SDL_GetDesktopDisplayMode(display, &desktop) != 0 || desktop.w <= 0 || desktop.h <= 0) return {};
    return {desktop.w, desktop.h};
}

void UseDesktopDisplay(Settings& settings) {
    const Resolution desktop = DesktopResolution();
    if (desktop.width < 640 || desktop.height < 480) return;
    settings.displayMode = DisplayMode::Borderless;
    settings.resolution = desktop;
}

std::vector<Resolution> AvailableResolutions(SDL_Window* window) {
    std::vector<Resolution> list;
    // the desktop's own size first (a driver may leave the native mode out of its list)
    const Resolution desktop = DesktopResolution(window);
    if (desktop.width >= 800 && desktop.height >= 600) list.push_back(desktop);
    const int display = window ? std::max(0, SDL_GetWindowDisplayIndex(window)) : 0;
    const int count = SDL_GetNumDisplayModes(display);
    for (int i = 0; i < count; ++i) {
        SDL_DisplayMode mode;
        if (SDL_GetDisplayMode(display, i, &mode) != 0 || mode.w < 800 || mode.h < 600) continue;
        const Resolution r{mode.w, mode.h};
        if (std::find(list.begin(), list.end(), r) == list.end()) list.push_back(r);
    }
    if (list.empty())   // no display information (e.g. a virtual display): the common sizes
        list = {{3840, 2160}, {2560, 1440}, {1920, 1080}, {1600, 900}, {1366, 768}, {1280, 720}, {1024, 768}};
    std::sort(list.begin(), list.end(), [](const Resolution& a, const Resolution& b) {
        return a.width * a.height > b.width * b.height;
    });
    return list;
}

// ------------------------------------------------------------------------------------------ apply

bool ApplyDisplayMode(SDL_Window* window, DisplayMode mode, const Resolution& resolution) {
    if (!window) return false;
    int result = 0;
    switch (mode) {
    case DisplayMode::Windowed:
        result = SDL_SetWindowFullscreen(window, 0);
        SDL_SetWindowBordered(window, SDL_TRUE);
        {   // a window as large as the screen would hide its title bar under the screen's edge: fit the work area
            int w = resolution.width, h = resolution.height;
            SDL_Rect usable{};
            if (SDL_GetDisplayUsableBounds(std::max(0, SDL_GetWindowDisplayIndex(window)), &usable) == 0 && usable.w > 0 &&
                (w > usable.w || h > usable.h - 32)) {
                const float fit = std::min((float)usable.w / w, (float)(usable.h - 32) / h);
                w = (int)(w * fit);
                h = (int)(h * fit);
            }
            SDL_SetWindowSize(window, w, h);
        }
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        break;
    case DisplayMode::Borderless:
        result = SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
        break;
    case DisplayMode::Fullscreen: {
        // exclusive mode at the closest display mode to the chosen resolution
        SDL_DisplayMode wanted{}, closest{};
        wanted.w = resolution.width;
        wanted.h = resolution.height;
        const int display = std::max(0, SDL_GetWindowDisplayIndex(window));
        if (SDL_GetClosestDisplayMode(display, &wanted, &closest)) SDL_SetWindowDisplayMode(window, &closest);
        result = SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN);
        break;
    }
    }
    if (result != 0) {
        LogWarn("display mode %s: %s", DisplayModeName(mode), SDL_GetError());
    } else {   // what the screen really shows (borderless: the desktop's size)
        int w = 0, h = 0, drawW = 0, drawH = 0;
        SDL_GetWindowSize(window, &w, &h);
        gpu::DrawableSize(window, drawW, drawH);
        const Resolution desktop = DesktopResolution(window);
        LogInfo("display: %s %dx%d (window %dx%d, drawn %dx%d, desktop %dx%d)", DisplayModeName(mode), resolution.width,
                resolution.height, w, h, drawW, drawH, desktop.width, desktop.height);
    }
    return result == 0;
}

VSyncMode ApplyVSync(VSyncMode mode) {
    if (mode == VSyncMode::Adaptive) {
        if (gpu::SetSwapInterval(-1)) return VSyncMode::Adaptive;
        LogInfo("adaptive vsync not supported by the driver, using vsync on");
        mode = VSyncMode::On;
    }
    if (!gpu::SetSwapInterval(mode == VSyncMode::On ? 1 : 0)) {
        if (mode != VSyncMode::Off) LogWarn("vsync: %s", SDL_GetError());   // some drivers cannot switch it
        return VSyncMode::Off;
    }
    return mode;
}

// ------------------------------------------------------------------------------------------ timing

void FrameLimiter::Wait(int fps) {
    const Uint64 frequency = SDL_GetPerformanceFrequency();
    Uint64 now = SDL_GetPerformanceCounter();
    if (fps <= 0) {
        mNext = now;
        return;
    }
    const Uint64 frame = frequency / (Uint64)fps;
    if (mNext == 0 || now > mNext + frame * 4) mNext = now;   // first frame, or far behind: resync
    mNext += frame;
    // sleep while more than ~2 ms remain, then spin the rest
    while (now + frequency / 500 < mNext) {
        SDL_Delay(1);
        now = SDL_GetPerformanceCounter();
    }
    while (SDL_GetPerformanceCounter() < mNext) {
    }
}

void FpsCounter::Tick(float dt) {
    mAccumulated += dt;
    ++mFrames;
    if (mAccumulated >= 0.5f) {
        mFps = mFrames / mAccumulated;
        mAccumulated = 0;
        mFrames = 0;
    }
}

}  // namespace reborn

// =====================================================================================================
//  app/settings.h - Player settings (display, frame rate, graphics, audio), kept in Reborn/settings.ini
// =====================================================================================================
//  The original game had a handful of options in its own config files. Reborn keeps its own file next
//  to the executable, so the original installation is never written to:
//
//      [Display]
//      Mode       = borderless          windowed | borderless | fullscreen
//      Width      = 1920                window size, and the resolution used in exclusive fullscreen
//      Height     = 1080
//      VSync      = on                  off | on | adaptive (adaptive falls back to on if unsupported)
//      FrameLimit = 144                 frames per second, 0 = unlimited
//      ShowFps    = 0
//      [Graphics]
//      Shadows    = 1
//      CutAway    = 1                   buildings between camera and target show only their ground floor
//      CursorOpens = 1                  the building under the mouse cursor is cut open (Reborn)
//      Look       = remaster            remaster | original (milestone G.6; remaster needs OpenGL 4.5)
//      SmoothEdges = 1, Occlusion = 1, Glow = 1   the remaster's effects (milestone G.7)
//      Weather    = 1                   morning fog and rain (milestone G.10, Reborn's own); 2 = winter, snow (G.11)
//      RenderScale = auto               auto | 100 | 77 | 67 | 59 | 50: the world drawn smaller, FSR 1 upscales (G.8)
//      [Interface]
//      HudScale   = 1.0                 size of the in-game HUD, 0.75 .. 2 (1 = as the original at 1600 x 1200)
//      Language   = auto                auto (the language of your game copy) | english
//      [Audio]
//      Music      = 0.7
//      Effects    = 1.0
//
//  Command line options (--size, --fullscreen) override the file for that run without changing it.
// =====================================================================================================
#pragma once

#include <SDL.h>

#include <string>
#include <vector>

namespace reborn {

enum class DisplayMode { Windowed, Borderless, Fullscreen };
enum class VSyncMode { Off, On, Adaptive };

struct Resolution {
    int width = 0, height = 0;
    bool operator==(const Resolution& o) const { return width == o.width && height == o.height; }
};

struct Settings {
    DisplayMode displayMode = DisplayMode::Windowed;
    Resolution resolution{1600, 900};
    VSyncMode vsync = VSyncMode::On;
    int frameLimit = 0;   // fps, 0 = unlimited
    bool showFps = false;
    bool shadows = true;
    bool cutAway = true;   // the original's building cut-away (see game/building_visibility.h)
    bool cursorOpens = true;   // milestone G.4: the building under the mouse cursor is cut open
    bool remaster = true;      // milestone G.6: the remastered look (OpenGL 4.5+), else the original's
    bool smoothEdges = true, occlusion = true, glow = true;   // milestone G.7: its effects one by one
    int weather = 1;       // milestone G.10: 0 off, 1 morning fog and rain, 2 winter (G.11: snow instead of rain)
    int renderScale = 0;   // milestone G.8: percent of the window the world is drawn at (FSR 1 upscales); 0 = auto
    float musicVolume = 0.7f;
    float effectsVolume = 1.f;
    float hudScale = 1.f;  // size of the in-game HUD (1 = the original's at 1600 x 1200; ui/hud/hud_layout.h)
    std::string language = "auto";   // auto (the game copy's language) | english (core/localization.h)

    bool Load(const std::string& diskPath);
    bool Save(const std::string& diskPath) const;
};

const char* DisplayModeName(DisplayMode mode);
const char* VSyncName(VSyncMode mode);
std::string FrameLimitName(int fps);

/// The frame limits offered in the settings (0 = unlimited).
const std::vector<int>& FrameLimitChoices();
/// Resolutions of the window's display (largest first), without duplicates; a standard list if SDL
/// cannot enumerate them.
std::vector<Resolution> AvailableResolutions(SDL_Window* window);

/// Switches between window, borderless fullscreen and exclusive fullscreen at `resolution`.
bool ApplyDisplayMode(SDL_Window* window, DisplayMode mode, const Resolution& resolution);
/// Sets the swap interval; returns the mode that is actually active (adaptive may fall back to on).
VSyncMode ApplyVSync(VSyncMode mode);

/// Keeps the main loop at a fixed rate: sleeps most of the remaining frame time, then spins briefly
/// for precision (SDL_Delay alone is only accurate to a millisecond or two).
class FrameLimiter {
public:
    void Wait(int fps);

private:
    Uint64 mNext = 0;
};

/// Smoothed frames per second for the FPS counter.
class FpsCounter {
public:
    void Tick(float dt);
    float Fps() const { return mFps; }

private:
    float mAccumulated = 0, mFps = 0;
    int mFrames = 0;
};

}  // namespace reborn

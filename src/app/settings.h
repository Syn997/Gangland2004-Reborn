// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  app/settings.h - Player settings (display, frame rate, graphics, audio), kept in Reborn/settings.ini
// =====================================================================================================
//  The original game had a handful of options in its own config files. Reborn keeps its own file next
//  to the executable, so the original installation is never written to:
//
//      [Display]
//      Mode       = borderless          windowed | borderless | fullscreen (first start: borderless, desktop size)
//      Width      = 1920                window size, and the resolution used in exclusive fullscreen
//      Height     = 1080
//      VSync      = on                  off | on | adaptive (adaptive falls back to on if unsupported)
//      FrameLimit = 144                 frames per second, 0 = unlimited
//      ShowFps    = 0
//      [Graphics]
//      Look       = modern              classic | modern (release polish: one switch for the whole look)
//                                       classic: the original's renderer, as in 2004 (sun shadows, no extras)
//                                       modern (OpenGL 4.5): everything Reborn adds - smooth edges, shading in corners,
//                                       glow, real-time light, lit rooms, lamp shadows, light in the air, reflections
//      FilmLook   = 0                   modern only: a film grade (ACES, warm lights, cool shadows, vignette)
//      SmoothEdges = temporal           modern only: temporal (TAA, milestone S.2) | multisample (4x MSAA)
//                                       | fsr3 | dlss | xess (Vulkan, milestone S.4: when the maker's library is there)
//      Renderer   = vulkan              vulkan | opengl (from the next start; Vulkan falls back to OpenGL where the PC
//                                       cannot run it)
//      RayTracing = 1                   modern on Vulkan with a ray tracing card: 1 = the sun's and the lamps' shadows
//                                       and the reflections traced (milestone S.5); 2 = also the ambient light (global
//                                       illumination, with smooth edges over time); 0 = shadow maps
//      CursorOpens = 1                  the building under the mouse cursor is cut open (Reborn)
//      HdTextures = 1                   the HD texture pack made by UpscaleTextures.bat (milestone M.1)
//      SmoothCharacters = 1             rounder people: their meshes with four times the triangles (character_smooth.h)
//      Weather    = 1                   morning fog and rain (milestone G.10, Reborn's own); 2 = winter, snow (G.11)
//      RenderScale = auto               auto | 100 | 77 | 67 | 59 | 50: the world drawn smaller, FSR 1 upscales (G.8);
//                                       auto = 100 %, lowered only while a game above 1440p runs below 45 fps
//      [Interface]
//      HudScale   = 1.0                 size of the in-game HUD, 0.75 .. 2 (1 = as the original at 1600 x 1200)
//      Language   = auto                auto (the language of your game copy) | english
//      SharpText  = 1                   the game's bitmap fonts redrawn from the system's TrueType fonts (Impact ...)
//                                       at the screen's resolution; Reborn/fonts/<face>.ttf replaces a face (milestone R)
//      [Controls]                       milestone Q.10, the CONTROLS screen
//      CarDriving = click               click | keys (W A S D drive the selected car)
//      KeysTurnMen = 0                  1: with men selected the scroll keys turn them (the original's W A S D)
//      BorderScroll = 0.5               0 = off .. 1
//      DragSpeed  = 0.5                 Space + mouse drags the world
//      RotateSpeed = 0.5                Alt + mouse / right drag turn the view
//      InvertDrag = 0
//      InvertRotation = 0
//      [Keys]                           the keys of the game, see core/keys.h
//      [Gameplay]
//      Balance    = reborn              reborn | original: Reborn's fairer rules (milestone T.5, game/world/balance.h)
//      DamageNumbers = 0                1: each hit's damage rises over the man (T.5)
//      Reinforce  = 0                   1: idle men run to a guarded business in a fight (T.2)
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
    bool damageNumbers = false;   // milestone T.5: each hit's damage rises over the man
    bool reinforce = false;       // milestone T.2: idle men run to a guarded business in a fight
    bool rebornBalance = true;   // milestone T.5: Reborn's balance rules (false: the original's)
    bool cursorOpens = true;   // milestone G.4: the building under the mouse cursor is cut open
    // release polish: one switch for the look - classic (the original's renderer) or modern (the remaster's effects,
    // the modern light, lamp shadows ...); the film grade is the modern look's one option
    bool modernLook = true;
    bool filmLook = false;
    bool temporalAa = true;   // milestone S.2: the modern look smooths edges over time (false: 4x multisampling)
    int upscaler = 0;         // milestone S.4, with temporalAa: upscale::Kind (0 Reborn's TAA, 1 FSR 3, 2 DLSS, 3 XeSS)
    bool vulkan = true;       // the renderer: Vulkan (falls back to OpenGL), else OpenGL; used from the next start
    int rayTracing = 1;       // milestone S.5 (modern look, Vulkan, a card that can): 0 off, 1 shadows and reflections,
                              // 2 also global illumination
    int weather = 1;       // milestone G.10: 0 off, 1 morning fog and rain, 2 winter (G.11: snow instead of rain)
    bool hdTextures = true;   // milestone M.1: the HD texture pack (Reborn/textures/hd) when it has been made
    bool smoothCharacters = true;   // rounder people (game/characters/character_smooth.h); used from the next start
    int renderScale = 0;   // milestone G.8: percent of the window the world is drawn at (FSR 1 upscales); 0 = auto
    float musicVolume = 0.7f;
    float effectsVolume = 1.f;
    float hudScale = 1.f;  // size of the in-game HUD (1 = the original's at 1600 x 1200; hud/hud_layout.h)
    std::string language = "auto";   // auto (the game copy's language) | english (core/localization.h)
    bool sharpText = true;     // milestone R: text from the system's TrueType fonts at the screen's pixel size (ui/ui.h)
    // milestone Q.10: the controls (the CONTROLS screen; the keys themselves are in core/keys.h, [Keys])
    bool keyDriving = false;   // a selected car of yours is driven with W A S D (the original's way)
    // milestone T.6: what the car driven with the keys does to people in its way (0 nobody is hit, 1 all but your
    // men, 2 everybody), and whether your men shoot out of your cars
    int runOver = 1;
    bool driveBy = true;
    bool keysTurnMen = false;  // the scroll keys turn the selected men (the original's W A S D) instead of scrolling
    float borderScroll = 0.5f; // 0 = off; 0.5 = the speed of the scroll keys
    float dragSpeed = 0.5f;    // Space + mouse (0.5 = the world follows the mouse)
    float rotateSpeed = 0.5f;  // Alt + mouse and the right mouse drag
    bool invertDrag = false;
    bool invertRotation = false;

    /// 0..1 slider -> factor (0.5 -> 1)
    static float SpeedFactor(float slider) { return 0.2f + 1.6f * slider; }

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

/// The desktop's size on the first display (the screen's native resolution), or 0 x 0 without one.
Resolution DesktopResolution(SDL_Window* window = nullptr);
/// The display settings of a first start: borderless at the desktop's size (Full HD, 4K ... as the screen is).
void UseDesktopDisplay(Settings& settings);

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

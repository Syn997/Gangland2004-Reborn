// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/scene/lighting.h - Sun, moon, ambient light and haze for a time of day
// =====================================================================================================
//  The colour of daylight comes from the level (data/text/tileengine/daylight.ini, a colour per hour,
//  see game/city/level.h). ComputeLighting() turns that colour and the hour into everything the shaders
//  need:
//
//  Milestone G.7: exactly the original's (gangland.exe 0x5336d0): ambient = half the colour, sun / moon = the
//  other half x a strength that is 0 at 6:00 and 18:00 (the hand-over) and 1 by day and by night; the sun and the
//  moon each sweep the sky in 12 hours. Night (lit windows, haze) is 19:30 - 6:30 as before.
//
//  Milestone G.10 (Reborn's own, the original has no weather): ApplyWeather() turns morning fog and rain
//  (game/world/weather.h) into the light - clouds dim the sun and grey the day, fog lies on the streets (thick at the
//  ground, thinning with height: the roofs stand out of it), rain greys the distance and wets the streets.
// =====================================================================================================
#pragma once

#include "core/math_types.h"

namespace reborn {

struct Lighting {
    Vec3 sunDirection{0, -1, 0};   // direction the light travels (normalised)
    Vec3 sunColor{1, 1, 1};
    Vec3 ambient{0.4f, 0.4f, 0.4f};
    Vec3 fogColor{0.6f, 0.7f, 0.8f};
    float fogDensity = 0.0022f;
    /// Milestone Q.2: the part of fogDensity that is Reborn's clear-weather haze. The original sets no fog at all
    /// (rendererd3d.dll never touches a D3DRS_FOG* state), so Classic leaves it out and keeps only the weather's.
    float clearHaze = 0.0022f;
    bool night = false;
    /// The original's darkness (gangland.exe 0x5336d0, kept at TileEngine+0x60): 0 by day, 1 at 18:00 and 2:00,
    /// 2 from 20:00 to 22:00. The lamp posts are lit above 0.4 (each a little earlier or later, see LampLit).
    float darkness = 0;
    // milestone G.10: the weather (zero without)
    float groundFog = 0;           // haze density at the ground (per metre), falling off with height ...
    float groundFogHeight = 5.f;   // ... by e every this many metres
    float rain = 0;                // 0..1: the rain falling (streaks, splashes, ripples in puddles)
    float wetness = 0;             // 0..1: how wet the streets are (darker, shining, puddles)
    Vec3 wind;                     // m/s, slants the rain
    // milestone G.11: snow
    float snow = 0;                // 0..1: snow falling (flakes)
    float snowCover = 0;           // 0..1: how white the streets and roofs are (tracks show in it)
};

/// The weather of a moment (game/world/weather.h makes it). All 0..1.
struct Weather {
    float fog = 0;       // morning fog
    float rain = 0;      // how hard it rains
    float wetness = 0;   // how wet the streets are (lags behind the rain, dries slowly)
    float cloud = 0;     // overcast sky
    Vec3 wind;           // m/s
    float snow = 0;      // milestone G.11: snow falling (winter: the showers come down as snow)
    float snowCover = 0; // the snow lying on streets and roofs
};

/// Milestone G.10: the weather's effect on the light of the hour (see the top).
void ApplyWeather(Lighting& light, const Weather& weather);

/// Darkness of the hour (0x5336d0): the table 1.5, 1, 0.5, 0, 0, 0, 0, 0, 0, 1, 2, 2 at 0:00, 2:00 ... 22:00,
/// linear in between.
float Darkness(float hour);

/// A lamp post is lit (0x524af0) when its own offset (0..0.05, from its tile) plus the darkness passes 0.4.
inline bool LampLit(float lampSwitch, float darkness) { return lampSwitch + darkness > 0.4f; }

/// The single definition of "night" used everywhere (lit windows, headlights, music ...).
bool IsNight(float hour);

/// Wraps any hour into 0..24.
float WrapHour(float hour);

/// The original's clock in a level: a game hour every 30 s (gangland.exe 0x4efce0), in game hours per real second.
inline constexpr float kOriginalClockSpeed = 1.f / 30.f;

/// `skyColor` is the level's daylight colour at `hour` (0..1 per channel).
Lighting ComputeLighting(const Vec3& skyColor, float hour);

}  // namespace reborn

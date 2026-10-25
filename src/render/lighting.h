// =====================================================================================================
//  render/lighting.h - Sun, moon, ambient light and haze for a time of day
// =====================================================================================================
//  The colour of daylight comes from the level (data/text/tileengine/daylight.ini, a colour per hour,
//  see game/level.h). ComputeLighting() turns that colour and the hour into everything the shaders
//  need:
//
//      hour  6 ............ 12 ............ 18 ...... 19:30 ... 6:30
//            sun rises      sun at its      sun sets   night: dim "moon" light from a fixed
//            in the east    highest point   in the west       direction, denser haze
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
    bool night = false;
};

/// The single definition of "night" used everywhere (lit windows, headlights, music ...).
bool IsNight(float hour);

/// Wraps any hour into 0..24.
float WrapHour(float hour);

/// `skyColor` is the level's daylight colour at `hour` (0..1 per channel).
Lighting ComputeLighting(const Vec3& skyColor, float hour);

}  // namespace reborn

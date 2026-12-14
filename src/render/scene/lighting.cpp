// SPDX-License-Identifier: GPL-3.0-or-later
// render/scene/lighting.cpp - see lighting.h
#include "render/scene/lighting.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {
// milestone Q.3: the original has its windows lit by 18:30 (some already at 17:00), when its darkness has reached 1
// (18:00); Reborn's night (lit windows, the cars' lights, the night music) started at 19:30
constexpr float kNightStarts = 18.f;
constexpr float kNightEnds = 6.5f;
constexpr float kDayFogDensity = 0.0022f;
constexpr float kNightFogDensity = 0.0045f;
}  // namespace

float WrapHour(float hour) {
    return std::fmod(std::fmod(hour, 24.f) + 24.f, 24.f);
}

bool IsNight(float hour) {
    hour = WrapHour(hour);
    return hour < kNightEnds || hour > kNightStarts;
}

float Darkness(float hourIn) {
    static const float kTable[12] = {1.5f, 1.f, 0.5f, 0, 0, 0, 0, 0, 0, 1.f, 2.f, 2.f};
    const float slot = WrapHour(hourIn) * 0.5f;
    const int a = (int)slot % 12, b = (a + 1) % 12;
    const float t = slot - std::floor(slot);
    return kTable[a] * (1 - t) + kTable[b] * t;
}

Lighting ComputeLighting(const Vec3& sky, float hourIn) {
    const float hour = WrapHour(hourIn);
    Lighting light;
    light.night = IsNight(hour);
    light.darkness = Darkness(hour);

    // Milestone G.7, the original's light (gangland.exe 0x5336d0): the level's colour of the hour, half of it as
    // ambient light and half as the sun's (by night the moon's), the latter faded by the strength table
    // 1, 1, 0.5, 0, 1, 1, 1, 1, 1, 0, 0.5, 1 at 0:00, 2:00 ... 22:00 (sun and moon hand over at 6:00 and 18:00).
    // The light travels along (-sin a, -|cos(hour x pi / 12)| - 0.3, cos a) with a = (fmod(hour / 2 + 9, 6) + 3) x
    // pi / 6: from 6:00 to 18:00 the sun sweeps from -X over -Z to +X, the moon takes the same way by night.
    // (Milestone Q.2 checked it against the running original, chapter 1 from 10:15 to 16:15: its lamp and tree shadows
    // point the same way at the same hour. Up to about 12:00 (milestone Q.11: the 12:00 frame too) the original's frames look different - most of the
    // pavement dark, a few patches lit - because its z-pass stencil volumes then reach the camera 30 m up and the
    // test turns over: lit and shaded swap. Reborn does not copy that fault.)
    static const float kStrength[12] = {1.f, 1.f, 0.5f, 0, 1.f, 1.f, 1.f, 1.f, 1.f, 0, 0.5f, 1.f};
    const float slot = hour * 0.5f;
    const int a = (int)slot % 12, b = (a + 1) % 12;
    const float t = slot - std::floor(slot);
    const float strength = kStrength[a] * (1 - t) + kStrength[b] * t;
    const float angle = (std::fmod(slot + 9.f, 6.f) + 3.f) * (kPi / 6.f);
    light.sunDirection = Normalize(Vec3(-std::sin(angle), -std::fabs(std::cos(hour * kPi / 12.f)) - 0.3f, std::cos(angle)));
    light.sunColor = sky * (0.5f * strength);
    light.ambient = sky * 0.5f;
    // haze: the daylight colour tinted towards a light sky blue
    light.fogColor = Vec3(sky.x * 0.55f, sky.y * 0.62f, sky.z * 0.75f) + Vec3(0.02f, 0.03f, 0.06f);
    light.fogDensity = light.night ? kNightFogDensity : kDayFogDensity;
    light.clearHaze = light.fogDensity;
    return light;
}

void ApplyWeather(Lighting& light, const Weather& w) {
    const float cloud = std::clamp(std::max(w.cloud, w.fog * 0.5f), 0.f, 1.f);
    const float fog = std::clamp(w.fog, 0.f, 1.f), rain = std::clamp(w.rain, 0.f, 1.f);
    const float snow = std::clamp(w.snow, 0.f, 1.f);
    light.snow = snow;
    light.snowCover = std::clamp(w.snowCover, 0.f, 1.f);
    if (cloud <= 0 && fog <= 0 && rain <= 0 && w.wetness <= 0 && snow <= 0) return;
    // the brightness of the day (what an overcast sky and the fog take their grey from)
    const Vec3 day = light.ambient + light.sunColor * 0.5f;
    const float luminance = day.x * 0.3f + day.y * 0.59f + day.z * 0.11f;
    // clouds: the sun (and its shadows) fade, the ambient light loses some of its colour and a little brightness
    light.sunColor = light.sunColor * (1.f - 0.75f * cloud);
    const Vec3 grey(luminance, luminance, luminance * 1.04f);
    light.ambient = (light.ambient + (grey - light.ambient) * (0.45f * cloud)) * (1.f - 0.12f * cloud);
    // the haze: rain greys the distance, the fog is a pale veil lit by the day
    const Vec3 rainHaze = Vec3(0.85f, 0.9f, 0.96f) * std::clamp(luminance * 0.85f, 0.04f, 0.6f);
    light.fogColor = light.fogColor + (rainHaze - light.fogColor) * (0.7f * cloud);
    const Vec3 fogVeil = Vec3(0.94f, 0.95f, 0.97f) * std::clamp(luminance * 1.5f, 0.06f, 0.85f);
    light.fogColor = light.fogColor + (fogVeil - light.fogColor) * fog;
    light.fogDensity += 0.001f * fog + 0.003f * rain + 0.004f * snow;   // falling snow hides the distance
    // the fog lies on the streets in drifting banks (lit.frag HazeAt): low and dense, the upper floors stand out of it
    light.groundFog = 0.1f * fog;
    light.groundFogHeight = 3.5f;
    light.rain = rain;
    light.wetness = std::clamp(w.wetness, 0.f, 1.f);
    light.wind = w.wind;
    // a dark rainy evening: the lamp posts switch on a little earlier (only what is drawn, not the game)
    light.darkness += 0.35f * cloud;
}

}  // namespace reborn

// render/lighting.cpp - see lighting.h
#include "render/lighting.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {
constexpr float kNightStarts = 19.5f;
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

Lighting ComputeLighting(const Vec3& sky, float hourIn) {
    const float hour = WrapHour(hourIn);
    Lighting light;
    light.night = IsNight(hour);

    // The sun travels from east (6:00) to west (18:00); dayPhase runs 0..pi during the day.
    const float dayPhase = (hour - 6.f) / 12.f * kPi;
    const float elevation = std::sin(dayPhase);
    float strength;
    if (elevation > 0.05f) {
        light.sunDirection = Normalize(Vec3(-std::cos(dayPhase), -std::max(elevation, 0.25f), -0.45f));
        strength = std::min(1.f, elevation * 1.6f);
    } else {
        light.sunDirection = Normalize(Vec3(0.35f, -0.8f, -0.4f));   // the moon
        strength = 0.35f;
    }
    light.sunColor = sky * (0.95f * strength);
    light.ambient = sky * 0.38f + Vec3(0.03f, 0.035f, 0.05f);
    // haze: the daylight colour tinted towards a light sky blue
    light.fogColor = Vec3(sky.x * 0.55f, sky.y * 0.62f, sky.z * 0.75f) + Vec3(0.02f, 0.03f, 0.06f);
    light.fogDensity = light.night ? kNightFogDensity : kDayFogDensity;
    return light;
}

}  // namespace reborn

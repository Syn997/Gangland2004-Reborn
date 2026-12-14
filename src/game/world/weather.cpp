// SPDX-License-Identifier: GPL-3.0-or-later
// game/world/weather.cpp - see weather.h
#include "game/world/weather.h"

#include "core/strings.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {
// a well mixed 32-bit hash (lowbias32), turned into 0..1
uint32_t Mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
float Dice(uint32_t seed, int day, int what) {
    return (Mix(seed ^ Mix((uint32_t)day * 0x9e3779b9u + (uint32_t)what * 0x85ebca6bu)) >> 8) / 16777216.f;
}
float Ramp(float x, float from, float to) {
    const float t = std::clamp((x - from) / (to - from), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
constexpr float kShowerFade = 0.4f;    // hours the rain takes to come and to stop
constexpr float kCloudsBefore = 0.75f, kCloudsAfter = 1.f;
}  // namespace

WeatherOverride ParseWeatherOverride(const std::string& text) {
    const std::string t = ToLower(text);
    if (t == "clear") return WeatherOverride::Clear;
    if (t == "fog") return WeatherOverride::Fog;
    if (t == "rain") return WeatherOverride::Rain;
    if (t == "snow") return WeatherOverride::Snow;
    return WeatherOverride::None;
}

uint32_t WeatherSchedule::SeedOf(const std::string& levelPath) {
    uint32_t hash = 2166136261u;
    for (char c : ToLower(levelPath)) hash = (hash ^ (uint8_t)c) * 16777619u;
    return Mix(hash) | 1u;
}

int WeatherSchedule::Showers(int day, Shower out[2]) const {
    const float roll = Dice(mSeed, day, 1);
    const int count = roll < 0.5f ? 0 : roll < 0.85f ? 1 : 2;
    for (int i = 0; i < count; ++i) {
        const float start = Dice(mSeed, day, 10 + i) * 24.f;
        const float length = 1.5f + 2.5f * Dice(mSeed, day, 20 + i);
        out[i].start = day * 24.f + start;
        out[i].end = out[i].start + length;
        out[i].strength = 0.45f + 0.55f * Dice(mSeed, day, 30 + i);
    }
    return count;
}

float WeatherSchedule::RainAt(double time, float* cloud) const {
    const int day = (int)std::floor(time / 24.0);
    float rain = 0, clouds = 0;
    for (int d = day - 1; d <= day; ++d) {   // yesterday's last shower may still be falling
        Shower showers[2];
        const int count = Showers(d, showers);
        for (int i = 0; i < count; ++i) {
            const Shower& s = showers[i];
            const float t = (float)(time - s.start), length = s.end - s.start;
            const float on = Ramp(t, 0.f, kShowerFade) * (1.f - Ramp(t, length - kShowerFade, length));
            rain = std::max(rain, on * s.strength);
            const float sky = Ramp(t, -kCloudsBefore, 0.f) * (1.f - Ramp(t, length, length + kCloudsAfter));
            clouds = std::max(clouds, sky * (0.6f + 0.4f * s.strength));
        }
    }
    if (cloud) *cloud = clouds;
    return rain;
}

float WeatherSchedule::FogHours(float hour, float shift) {
    const float morning = Ramp(hour, 3.5f, 5.f) * (1.f - Ramp(hour, 8.f + shift, 10.5f + shift));
    const float evening = Ramp(hour, 17.5f + shift, 19.5f + shift) * (1.f - Ramp(hour, 22.5f, 24.f));
    return std::max(morning, evening);
}

float WeatherSchedule::FogAt(int day, float hour) const {
    // the morning's and the evening's fog are diced apart: 45 % of the mornings, 35 % of the evenings
    const bool morning = hour < 12.f;
    if (Dice(mSeed, day, morning ? 2 : 6) >= (morning ? 0.45f : 0.35f)) return 0.f;
    const float strength = 0.55f + 0.45f * Dice(mSeed, day, morning ? 3 : 7);
    const float shift = (Dice(mSeed, day, morning ? 4 : 8) - 0.5f) * 1.f;   // some days it lifts (comes) earlier, some later
    return strength * FogHours(hour, shift);
}

Weather WeatherSchedule::At(int day, float hour) const {
    Weather w;
    const double now = day * 24.0 + hour;
    w.rain = RainAt(now, &w.cloud);
    w.fog = FogAt(day, hour);
    // the streets: wet while it rains, drying afterwards - followed over the last four hours in 6 minute steps
    float wet = 0;
    for (int step = 40; step >= 0; --step) {
        const float rain = RainAt(now - step * 0.1, nullptr);
        wet = rain > 0.05f ? std::min(1.f, wet + 0.1f * rain * 1.3f) : std::max(0.f, wet - 0.1f * 0.5f);
    }
    w.wetness = std::max(wet, w.rain > 0 ? std::min(1.f, w.rain * 0.6f) : 0.f);
    // the wind that slants the rain: the day's own direction, stronger in heavy rain
    const float angle = Dice(mSeed, day, 5) * 6.2832f;
    w.wind = Vec3(std::cos(angle), 0, std::sin(angle)) * (0.8f + 2.2f * w.rain);
    if (mWinter) {   // G.11: the showers fall as snow; the cover grows while it snows and settles slowly
        float fresh = 0;
        for (int step = 60; step >= 0; --step) {
            const float snow = RainAt(now - step * 0.1, nullptr);
            fresh = snow > 0.05f ? std::min(1.f, fresh + 0.05f * snow) : std::max(0.f, fresh - 0.1f / 6.f);
        }
        w.snow = w.rain;
        w.snowCover = 0.55f + 0.45f * fresh;
        w.wind = w.wind * 0.5f;   // flakes drift slowly
        w.rain = w.wetness = 0;
    }
    return w;
}

}  // namespace reborn

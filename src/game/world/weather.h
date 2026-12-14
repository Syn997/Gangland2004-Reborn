// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/weather.h - Morning fog and rain (milestone G.10, Reborn's own: the original has no weather)
// =====================================================================================================
//  The weather is a pure function of the game day and the hour, decided by dice of its own seeded by the level,
//  so it needs no saving, it never touches the dice of the game and a fight plays out the same in sun and rain.
//  One game day is 720 s at normal speed (the original's clock, see game/city/daylight_curve.h), one game hour 30 s.
//
//      morning fog   on 45 % of the days: thickens from 3:30, thickest 5:00 - 8:00, gone by about 10:30
//      evening fog   on 35 % of the days: comes from 17:30, thickest 19:30 - 22:30, gone by midnight
//      rain          0, 1 or 2 showers a day (50 / 35 / 15 %), 1.5 - 4 game hours each, some light, some heavy,
//                    a shower may run over midnight; clouds come 45 minutes before it and go an hour after
//      wet streets   wetness rises while it rains (full after about 50 minutes of heavy rain) and dries slowly
//                    (2 hours) once it stops
//
//  winter (G.11)   the setting "Weather: Winter": the same showers fall as snow (no wet streets, no rain sound);
//                  the city lies under snow - a cover of 55 % that grows to full while it snows (in about two
//                  game hours) and settles back slowly (six hours) afterwards
//
//  Weather::At() gives the state the renderer and the sound use (render/scene/lighting.h: ApplyWeather).
// =====================================================================================================
#pragma once

#include "render/scene/lighting.h"

#include <cstdint>
#include <string>

namespace reborn {

enum class WeatherOverride { None, Clear, Fog, Rain, Snow };

/// "clear" | "fog" | "rain" | "snow" (anything else: None).
WeatherOverride ParseWeatherOverride(const std::string& text);

class WeatherSchedule {
public:
    /// A new level: its own weather (the same level gets the same weather on the same day).
    void Seed(uint32_t seed) { mSeed = seed; }
    /// Milestone G.11: winter - the showers come down as snow, and the city lies under snow.
    void SetWinter(bool winter) { mWinter = winter; }
    static uint32_t SeedOf(const std::string& levelPath);

    /// The weather at `hour` of game day `day`.
    Weather At(int day, float hour) const;
    /// How much of a foggy day's fog stands at `hour` (0..1): the morning's (thick 5:00 - 8:00, gone by 10:30) and
    /// the evening's (from 17:30, thick 19:30 - 22:30, gone by midnight); `shift` hours moves when it lifts / comes.
    static float FogHours(float hour, float shift = 0.f);

private:
    struct Shower {
        float start = 0, end = 0;   // absolute game hours (day x 24 + hour)
        float strength = 0;
    };
    int Showers(int day, Shower out[2]) const;
    float RainAt(double time, float* cloud) const;
    float FogAt(int day, float hour) const;
    uint32_t mSeed = 1;
    bool mWinter = false;
};

}  // namespace reborn

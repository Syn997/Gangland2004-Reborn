// SPDX-License-Identifier: GPL-3.0-or-later
// game/city/daylight_curve.cpp - see daylight_curve.h
#include "game/city/daylight_curve.h"

#include "core/ini_file.h"
#include "core/strings.h"
#include "render/scene/lighting.h"

#include <algorithm>
#include <cstdlib>

namespace reborn {

bool DaylightCurve::Load(const std::string& iniPath) {
    mTables.clear();
    IniFile ini;
    if (!ini.Load(iniPath)) return false;
    for (int n = 1;; ++n) {
        const IniFile::Section* section = ini.Find("daylight" + std::to_string(n));
        if (!section) break;
        std::vector<Key> keys;
        for (const auto& [hour, value] : section->values) {
            const std::vector<std::string> rgb = SplitWhitespace(value);
            if (rgb.size() < 3) continue;
            const Vec3 color((float)std::atof(rgb[0].c_str()), (float)std::atof(rgb[1].c_str()),
                             (float)std::atof(rgb[2].c_str()));
            keys.push_back({(float)std::atof(hour.c_str()), color * (1.f / 255.f)});
        }
        std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) { return a.hour < b.hour; });
        if (!keys.empty()) mTables.push_back(std::move(keys));
    }
    return !mTables.empty();
}

Vec3 DaylightCurve::At(float hourIn, int day) const {
    if (mTables.empty()) return {1, 1, 1};
    const std::vector<Key>& keys = mTables[(size_t)(std::max(0, day) % (int)mTables.size())];
    const float hour = WrapHour(hourIn);
    // keys around the hour; before the first / after the last key we wrap around midnight
    const Key* a = &keys.back();
    const Key* b = &keys.front();
    for (size_t i = 0; i + 1 < keys.size(); ++i)
        if (hour >= keys[i].hour && hour < keys[i + 1].hour) {
            a = &keys[i];
            b = &keys[i + 1];
            break;
        }
    float span = b->hour - a->hour;
    if (span <= 0) span += 24.f;
    float t = hour - a->hour;
    if (t < 0) t += 24.f;
    t = std::clamp(t / span, 0.f, 1.f);
    return a->color * (1 - t) + b->color * t;
}

}  // namespace reborn

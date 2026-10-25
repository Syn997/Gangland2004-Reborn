// game/daylight_curve.cpp - see daylight_curve.h
#include "game/daylight_curve.h"

#include "core/ini_file.h"
#include "core/strings.h"
#include "render/lighting.h"

#include <algorithm>
#include <cstdlib>

namespace reborn {

bool DaylightCurve::Load(const std::string& iniPath) {
    mKeys.clear();
    IniFile ini;
    if (!ini.Load(iniPath)) return false;
    const IniFile::Section* section = ini.Find("daylight1");
    if (!section) return false;
    for (const auto& [hour, value] : section->values) {
        const std::vector<std::string> rgb = SplitWhitespace(value);
        if (rgb.size() < 3) continue;
        const Vec3 color((float)std::atof(rgb[0].c_str()), (float)std::atof(rgb[1].c_str()),
                         (float)std::atof(rgb[2].c_str()));
        mKeys.push_back({(float)std::atof(hour.c_str()), color * (1.f / 255.f)});
    }
    std::sort(mKeys.begin(), mKeys.end(), [](const Key& a, const Key& b) { return a.hour < b.hour; });
    return !mKeys.empty();
}

Vec3 DaylightCurve::At(float hourIn) const {
    if (mKeys.empty()) return {1, 1, 1};
    const float hour = WrapHour(hourIn);

    // keys around the hour; before the first / after the last key we wrap around midnight
    const Key* a = &mKeys.back();
    const Key* b = &mKeys.front();
    for (size_t i = 0; i + 1 < mKeys.size(); ++i)
        if (hour >= mKeys[i].hour && hour < mKeys[i + 1].hour) {
            a = &mKeys[i];
            b = &mKeys[i + 1];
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

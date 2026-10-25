// =====================================================================================================
//  game/daylight_curve.h - Colour of daylight over 24 hours
// =====================================================================================================
//  From data/text/tileengine/daylight.ini, section [Daylight1]:
//      6.0 = 120 110 150         hour = red green blue (0..255)
//      9.0 = 255 240 220
//  Between two keys the colour is interpolated linearly; the curve wraps around midnight.
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <string>
#include <vector>

namespace reborn {

class DaylightCurve {
public:
    /// False if the file or its [Daylight1] section is missing (At() then returns white).
    bool Load(const std::string& iniPath);
    Vec3 At(float hour) const;

private:
    struct Key {
        float hour;
        Vec3 color;   // 0..1
    };
    std::vector<Key> mKeys;   // sorted by hour
};

}  // namespace reborn

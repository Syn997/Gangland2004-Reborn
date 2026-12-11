// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/city/daylight_curve.h - Colour of daylight over 24 hours
// =====================================================================================================
//  From data/text/tileengine/daylight.ini (or the level's own DaylightValues file), sections [Daylight1..N]:
//      6.0 = 120 110 150         hour = red green blue (0..255)
//      9.0 = 255 240 220
//  Between two keys the colour is interpolated linearly; the curve wraps around midnight.
//  Milestone G.7: a file may hold several tables (con01.ini has four); the original uses table
//  (day % count) on game day `day` (0x4efd10: StartHour / 24 + seconds / 720, one game day = 720 s at normal speed).
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <string>
#include <vector>

namespace reborn {

class DaylightCurve {
public:
    /// False if the file has no [DaylightN] section (At() then returns white).
    bool Load(const std::string& iniPath);
    Vec3 At(float hour, int day = 0) const;
    size_t Tables() const { return mTables.size(); }

private:
    struct Key {
        float hour;
        Vec3 color;   // 0..1
    };
    std::vector<std::vector<Key>> mTables;   // [Daylight1], [Daylight2] ...; keys sorted by hour
};

}  // namespace reborn

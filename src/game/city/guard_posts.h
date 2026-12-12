// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/city/guard_posts.h - Where a man guarding a building stands
// =====================================================================================================
//  The original's charactercmd.fortify (gangland.exe 0x5840a0) and milestone Q.11: first a free defend spot of
//  the building (cost map bit 12: the cells at its windows; he stands at the glass and looks out), then a spot
//  inside the business, then its door. Scripts (script/original_api.cpp) and your guard orders over the city map
//  (milestone T.2, modes/tactical/tactical_orders.cpp) use it.
// =====================================================================================================
#pragma once

#include "core/math_types.h"

namespace reborn {

class Economy;
class Level;
class World;
struct Agent;

struct GuardPost {
    Vec3 spot;
    bool hasYaw = false;   // at a window: he faces out
    float yaw = 0;
};

/// The post for `self` at `building` (a building id); a defend spot another guard holds is skipped. False if the
/// building has neither a spot inside nor a door.
bool FindGuardPost(const World& world, const Level& level, Economy* economy, int building, const Agent& self,
                   GuardPost& out);

}  // namespace reborn

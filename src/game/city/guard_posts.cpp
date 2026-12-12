// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/city/guard_posts.cpp - Where a man guarding a building stands (see guard_posts.h)
// =====================================================================================================
#include "game/city/guard_posts.h"

#include "game/city/building_cost_map.h"
#include "game/city/level.h"
#include "game/economy/economy.h"
#include "game/world/world.h"

#include <algorithm>
#include <cmath>

namespace reborn {

bool FindGuardPost(const World& world, const Level& level, Economy* economy, int building, const Agent& self,
                   GuardPost& out) {
    if (building < 0 || building >= (int)level.Buildings().size()) return false;
    // milestone Q.11: the building's defend spots first (cost map bit 12: the cells at its windows - the safehouse
    // front's four men of setupStaticDefendUnits stand there looking out, as the side-by-side captures show)
    const LevelBuilding& part = level.Buildings()[(size_t)building];
    BuildingCostMap costMap;
    if (costMap.Load(part))
        for (const BuildingCostMap::DefendSpot& d : costMap.DefendSpots()) {
            // right at the glass (the cell's outer edge): seen from above he shows head and chest in the window
            const Vec3 spot = BuildingCostMap::ToWorld(part, d.spot + d.outward * 0.3f);
            const bool taken = std::any_of(world.Agents().begin(), world.Agents().end(), [&](const Agent& o) {
                return &o != &self && o.alive && o.guarding && DistanceXZ(o.patrolA, spot) < 0.3f;
            });
            if (taken) continue;
            const Vec3 outward = BuildingCostMap::ToWorld(part, d.spot + d.outward) - spot;
            out.spot = spot;
            out.hasYaw = true;
            out.yaw = std::atan2(-outward.x, -outward.z);   // facing = (-sin yaw, -cos yaw)
            return true;
        }
    out.hasYaw = false;
    Business* b = economy ? economy->OfBuilding(building) : nullptr;
    return (b && economy->SpotInside(*b, b->back == building, out.spot)) || level.BuildingEntrance(building, out.spot);
}

}  // namespace reborn

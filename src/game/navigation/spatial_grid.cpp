// SPDX-License-Identifier: GPL-3.0-or-later
// game/navigation/spatial_grid.cpp - see spatial_grid.h
#include "game/navigation/spatial_grid.h"

#include "game/world/world.h"

namespace reborn {

void SpatialGrid::Build(std::deque<Agent>& agents, float width, float depth) {
    const int cellsX = std::max(1, (int)std::ceil(width / kCell)), cellsZ = std::max(1, (int)std::ceil(depth / kCell));
    if (cellsX != mCellsX || cellsZ != mCellsZ) {
        mCellsX = cellsX;
        mCellsZ = cellsZ;
        mCells.assign((size_t)mCellsX * mCellsZ, {});
    } else {
        for (std::vector<Agent*>& cell : mCells) cell.clear();
    }
    for (Agent& a : agents) {
        if (a.removed) continue;
        const int cx = Clamp((int)std::floor(a.position.x / kCell), mCellsX);
        const int cz = Clamp((int)std::floor(a.position.z / kCell), mCellsZ);
        mCells[(size_t)cz * mCellsX + cx].push_back(&a);
    }
}

}  // namespace reborn

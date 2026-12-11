// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/navigation/spatial_grid.h - People sorted into 8 m squares, so "who is near here" does not ask everybody
// =====================================================================================================
//  Milestone 9 brings 50-100 people per family: looking for enemies, keeping personal space, scaring
//  civilians and picking the man under the mouse used to check every person against every other one (several
//  hundred thousand distance checks a frame). The World rebuilds this grid at the start of each update (it holds
//  pointers into the World's deque, which never moves its elements) and asks it instead:
//
//      grid.ForEachNear(position, radius, [&](Agent& other) { ... });   // everybody whose square touches the circle
//
//  People who moved during the frame are found in their old square: queries pad the radius by one square.
// =====================================================================================================
#pragma once

#include <cmath>
#include <deque>
#include <vector>

namespace reborn {

struct Agent;

class SpatialGrid {
public:
    static constexpr float kCell = 8.f;   // metres

    /// Sorts everybody (alive or not, in cars or not: the callers decide) into the squares of a map of
    /// `width` x `depth` metres.
    void Build(std::deque<Agent>& agents, float width, float depth);
    void Clear() { mCells.clear(); mCellsX = mCellsZ = 0; }

    template <typename Fn>
    void ForEachNear(float x, float z, float radius, Fn&& fn) const {
        if (mCellsX == 0) return;
        const float r = radius + kCell;   // one square of slack for people who moved since the build
        const int x0 = Clamp((int)std::floor((x - r) / kCell), mCellsX), x1 = Clamp((int)std::floor((x + r) / kCell), mCellsX);
        const int z0 = Clamp((int)std::floor((z - r) / kCell), mCellsZ), z1 = Clamp((int)std::floor((z + r) / kCell), mCellsZ);
        for (int cz = z0; cz <= z1; ++cz)
            for (int cx = x0; cx <= x1; ++cx)
                for (Agent* a : mCells[(size_t)cz * mCellsX + cx]) fn(*a);
    }

private:
    static int Clamp(int v, int n) { return v < 0 ? 0 : v >= n ? n - 1 : v; }
    int mCellsX = 0, mCellsZ = 0;
    std::vector<std::vector<Agent*>> mCells;
};

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/navigation/cover_map.h - The original's seek-cover map (level ini [Maps] SeekCoverMap = ....scm)
// =====================================================================================================
//  File (gangland.exe 0x51e380):
//      uint32  0x0FEDEABE
//      uint32  the map's checksum (Map+0x8c; Reborn does not check it)
//      uint16  per map cell: tiles row by row (width x height), in each tile its 8 x 8 cells of 0.625 m
//              row by row - the same cells as NavGrid
//  A cell holds four 4-bit values: how well it covers against shots from each side (0 none - 15 full).
//  In map coordinates (x = world x, y = world z), measured as 0x51f450 does:
//      bits 4-7   +x        bits 0-3   -z        bits 12-15   -x        bits 8-11   +z
//  between two sides the value is interpolated by the angle.
//
//  The original's search (0x51f450, called by the AI's "wounded: take cover" states, 0x59fdc0 / 0x5a0070):
//  every cell outdoors within 30 m (6 tiles) scores the average cover against the threats - the enemies
//  within 3 tiles of the man (0x51eac0); a threat closer than 6 m to the cell counts three times with 0 -
//  and the man runs to the best cell. The gunmen's AI (0x5a0070) also steps into cover within 6 m when a fight
//  starts (leaving out cells that score 15), and runs for cover within 8 m to heal below 30 % health.
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

class NavGrid;

class CoverMap {
public:
    static constexpr float kSearchRadius = 30.f;    // metres (0x51f450: 30, in tiles x 0.2)
    static constexpr float kTooClose = 6.f;         // a threat this close spoils a cell (36 = 6 m squared)

    /// Loads the file for a map of `tilesX` x `tilesZ` tiles. False (and empty) if it is missing or does not fit.
    bool Load(const std::string& path, int tilesX, int tilesZ);
    void Clear();
    bool Loaded() const { return !mCells.empty(); }

    /// The raw value of a map cell (0 outside the map).
    uint16_t Cell(int cellX, int cellZ) const;
    /// How well the cell under `at` covers against a shot from `from`: 0 none - 15 full.
    float CoverAgainst(const Vec3& at, const Vec3& from) const;
    /// The original's score of a cell against all threats (the average, 0-15).
    int Score(int cellX, int cellZ, const std::vector<Vec3>& threats) const;
    /// The best walkable cell within `radius` of `from` (ties: the nearest); false if none covers at all.
    /// `maxScore` < 15 leaves out cells that score higher (0x51f450's last argument: 14).
    bool FindCover(const Vec3& from, const std::vector<Vec3>& threats, const NavGrid& nav, Vec3& spot,
                   float radius = kSearchRadius, int maxScore = 15) const;

private:
    int mCellsX = 0, mCellsZ = 0;
    std::vector<uint16_t> mCells;   // by NavGrid cell: cellZ * mCellsX + cellX
};

}  // namespace reborn

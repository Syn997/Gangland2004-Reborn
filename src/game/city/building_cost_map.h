// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/city/building_cost_map.h - The original's walk data of a building interior (.cst cost maps)
// =====================================================================================================
//  Every building part has a cost map in data/maps/buildings/ (businessproperties: BuildingMapFile), e.g.
//  restaurant_2x2_level_0_standard_building.cst. Reverse engineered from gangland.exe Map::LoadCostMap
//  (0x50e2e0) and the building loader (FUN_00573040 / FUN_00574080):
//
//      8 x 8 cells per 5 m tile (a cell is 0.625 m), row by row, 3 bytes per cell: a byte and a 16-bit cost
//      word. Bit 1 of the cost (value 3) is a wall or furniture; 0 / 1 are free floor (higher bits mark
//      places such as work spots). Row 0 is the back of the building (+Z in Reborn's model space), the last
//      row its front (-Z, where the street door is); column 0 is +X.
//      Corner buildings use the "_corner_" file instead of "_standard_"; the mirrored corner reads its rows
//      backwards (LoadCostMap's mirror flag).
//
//  This is where the doors really are: a wall with a gap in the last row, a cut corner ... Buildings
//  without a door layer in their model (speak-easies, gambling dens, churches) only have it here.
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

struct LevelBuilding;

class BuildingCostMap {
public:
    static constexpr float kCellSize = 0.625f;   // metres (8 cells per tile)

    /// Loads the building's cost map (LevelBuilding::costMap). False if it has none or it does not fit.
    bool Load(const LevelBuilding& building);
    int Columns() const { return mColumns; }
    int Rows() const { return mRows; }
    bool Walkable(int column, int row) const;
    /// The raw cost word (bit 1 = wall; bit 2 or 3 (value 4 or 8) marks the one work spot: the store manager behind
    /// his counter, the boss on his office chair; bits 7-9 seats and tables, bit 12 a defend spot at a window, bit 13
    /// the door to the partner part - docs/formats.md).
    uint16_t Cost(int column, int row) const;
    /// The work spot (the cell with cost bit 2 or 3) in model space; false if the map has none.
    bool WorkSpot(Vec3& spot) const;
    /// Milestone Q.11: the defend spots (cost bit 12, 0x1000: the cells at the windows where the men of
    /// charactercmd.fortify stand - the safehouse front has four), each in model space with the way out through the
    /// nearest outer wall.
    struct DefendSpot {
        Vec3 spot, outward;
    };
    std::vector<DefendSpot> DefendSpots() const;
    /// Model space -> world (the building's quarter turns and centre, as the walk grid uses them).
    static Vec3 ToWorld(const LevelBuilding& building, const Vec3& model);
    /// The cell under a point in model space (x right, z towards the back); false outside the footprint.
    bool CellAt(float modelX, float modelZ, int& column, int& row) const;
    /// The centre of a cell in model space.
    Vec3 CellCentre(int column, int row) const;
    /// The street door: the middle of the free cells on the building's outline (the front ones first) and the
    /// way out (model space). False if the outline has no gap.
    bool Entrance(Vec3& door, Vec3& outward) const;

private:
    int mColumns = 0, mRows = 0;
    std::vector<uint16_t> mCost;
};

/// The cost map file of a building: its business part's BuildingMapFile ("_corner_" for corner tiles), else
/// a name made from the model ("Gambling_Den_2x2.mmo" -> gambling_den_2x2_standard_building.cst). `mirror`
/// is set for mirrored corner models that share the unmirrored file.
std::string FindCostMapFile(const std::string& model, const std::string& businessMapFile, bool& mirror);

}  // namespace reborn

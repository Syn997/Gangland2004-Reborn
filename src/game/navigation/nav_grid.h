// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/navigation/nav_grid.h - Where people can walk and cars can drive, derived from the original map data
// =====================================================================================================
//  Two layers:
//    walk grid (0.625 m cells, the original's: 8 per tile)   walkable = ground tile Cost 1 (pavement), 2 (crossing) or 4 (road),
//                            minus buildings, water, tiles marked with a red cross in the editor, and
//                            the "path" layer footprint of every accessory (lamps, benches ...)
//    road tiles (5 m)        Cost 4 or 2; cars route over these
//
//  Buildings are closed (blocked) unless a game mode opens one with OpenBuilding(): then the original's
//  cost map of the interior (game/city/building_cost_map.h) is copied in cell for cell - walls, furniture and the
//  real doorways. Buildings without one fall back to the model: the floor inside its walls, its furniture
//  ("collision N" layers) blocked and a corridor cut through the door ("door closed" layer).
//
//  Paths: A* over the walk grid (8 neighbours, no corner cutting) followed by string pulling, so
//  units walk straight lines instead of grid steps. Cars use a breadth-first search over road tiles.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "core/random.h"
#include "formats/fmp_map.h"

#include <cmath>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace reborn {

class Level;
struct LevelBuilding;

/// A road tile position (column, row).
using TileCoord = std::pair<int, int>;

class NavGrid {
public:
    static constexpr float kCellSize = 0.625f;   // metres: the original's map cell (8 per 5 m tile)

    void Build(const Level& level);

    // --- walk grid
    int CellsX() const { return mCellsX; }
    int CellsZ() const { return mCellsZ; }
    bool Walkable(int cellX, int cellZ) const {
        return InGrid(cellX, cellZ) && mWalkable[cellZ * mCellsX + cellX] && !mObstacle[cellZ * mCellsX + cellX];
    }
    bool WalkableAt(const Vec3& p) const { return Walkable(CellOf(p.x), CellOf(p.z)); }
    /// The map's own walk grid, without the obstacles on top (parked cars, chairs): what a driven car cannot cross
    /// is !GroundWalkable (milestone T.6).
    bool GroundWalkable(int cellX, int cellZ) const { return InGrid(cellX, cellZ) && mWalkable[cellZ * mCellsX + cellX]; }
    /// Milestone T.6: the accessory (index into Level::Objects()) whose "path" footprint blocks the cell; -1 none
    /// (or the ground itself blocks it), -2 two of them.
    int AccessoryOwner(int cellX, int cellZ) const;
    /// The cell is blocked by accessories only, and `which` says yes to every one of them.
    bool AccessoriesOnly(int cellX, int cellZ, const std::function<bool(int)>& which) const;
    /// A knocked-over accessory: the cells within `radius` of `centre` it alone blocked become walkable. Returns
    /// how many.
    int ReleaseAccessory(int object, const Vec3& centre, float radius);
    /// The whole segment is walkable with 0.3 m clearance.
    bool LineWalkable(const Vec3& a, const Vec3& b) const;
    /// Nothing blocks a shot from a to b: no wall, building or furniture cell between them
    /// (the first and last 0.3 m are ignored, a shooter may stand right behind a table).
    bool LineOfSight(const Vec3& a, const Vec3& b) const;
    /// Makes the inside of a building walkable (see the header comment). False if the model has no interior.
    bool OpenBuilding(const LevelBuilding& building);
    /// A round obstacle on top of the map (a man on his chair): `+1` adds it, `-1` takes it away again. Kept apart
    /// from the map's own cells, so opening a building does not clear it.
    void AddObstacle(const Vec3& centre, float radius, int delta);
    /// A rectangular obstacle (a parked car): `forward` along `halfLength`, its side along `halfWidth`.
    void AddObstacleBox(const Vec3& centre, const Vec3& forward, float halfLength, float halfWidth, int delta);
    Vec3 NearestWalkable(const Vec3& p, float maxRadius = 8.f) const;
    /// A random walkable point within `radius` (returns `centre` if none was found).
    Vec3 RandomWalkable(Random& random, const Vec3& centre, float radius) const;
    /// Waypoints from `from` to (the walkable point nearest) `to`; empty if unreachable.
    std::vector<Vec3> FindPath(const Vec3& from, const Vec3& to, int maxExpandedNodes = 160000) const;
    /// A man at `from` could walk to the walkable cell of `to` (the same connected area; no path is searched).
    bool Reachable(const Vec3& from, const Vec3& to) const;
    /// Reachable among the `maxCells` walkable cells nearest `from` by walking (a flood fill, kept for the next call
    /// from the same cell): "near enough to the door" without a path search per candidate spot.
    bool ReachableWithin(const Vec3& from, const Vec3& to, int maxCells) const;
    /// Ground height under a point: the floor of an opened building (its model's "inside height" layer - sunken
    /// shops, steps, raised parts), else the ground tile's height. Smooth between cells (bilinear), so people walk
    /// up and down steps.
    float HeightAt(const Vec3& p) const;

    // --- road tiles
    int TilesX() const { return mTilesX; }
    int TilesZ() const { return mTilesZ; }
    bool Road(int tileX, int tileZ) const;
    bool RoadAt(const Vec3& p) const;
    const std::vector<TileCoord>& RoadTiles() const { return mRoadTiles; }
    /// Shortest chain of 4-connected road tiles, both ends included; empty if not connected.
    std::vector<TileCoord> RoadPath(TileCoord from, TileCoord to) const;

    /// The cell index along one axis.
    static int CellOf(float metres) { return (int)std::floor(metres / kCellSize); }

private:
    bool InGrid(int cellX, int cellZ) const { return cellX >= 0 && cellZ >= 0 && cellX < mCellsX && cellZ < mCellsZ; }
    void MarkGroundTiles(const Level& level);
    void BlockAccessoryFootprints(const Level& level);
    /// Milestone 10.6: the red-cross border tiles become walkable (they are only a mark in the original).
    void OpenBorder(const Level& level);
    /// The building's floor heights from its model's "inside height" layer (the original's walk surface).
    void AddFloorHeights(const LevelBuilding& building);
    float CellHeight(int cellX, int cellZ) const;

    int mCellsX = 0, mCellsZ = 0, mTilesX = 0, mTilesZ = 0;
    std::vector<uint8_t> mWalkable;      // per cell
    std::vector<uint8_t> mObstacle;      // per cell: how many obstacles cover it (AddObstacle)
    std::vector<int> mAccessoryOwner;    // per cell: the accessory that blocks it (AccessoryOwner)
    std::unordered_map<size_t, std::vector<int>> mSharedOwners;   // the cells two or more block (owner -2)
    std::vector<uint8_t> mRoad;          // per tile
    std::vector<float> mTileHeight;      // per tile
    std::vector<float> mFloor;           // per cell: an opened building's floor height (NaN = none)
    std::vector<TileCoord> mRoadTiles;
    std::vector<int> mBorderTiles;   // walkable ground under a red cross (tile index)

    // path finding (milestone 9D.12): which walkable cells are connected, worked out again after the grid changed,
    // so a path to a cell that cannot be reached fails at once instead of searching the whole map; and the search's
    // per-cell arrays, kept between searches (a stamp tells which entries belong to the current one)
    void UpdateComponents() const;
    uint32_t mVersion = 1;                       // bumped by every change of the walk grid or its obstacles
    mutable uint32_t mComponentsVersion = 0;
    mutable std::vector<int> mComponent;         // per cell: its connected area (-1 = not walkable)
    mutable std::vector<float> mSearchCost;
    mutable std::vector<int> mSearchParent;
    mutable std::vector<uint32_t> mSearchStamp;
    mutable uint32_t mSearchGeneration = 0;
    mutable int mFloodStart = -1, mFloodLimit = 0;
    mutable uint32_t mFloodVersion = 0;
    mutable std::vector<uint8_t> mFlooded;
};

/// Tile coordinate containing a world position.
inline TileCoord TileOf(const Vec3& p) {
    return {(int)std::floor(p.x / kTileSize), (int)std::floor(p.z / kTileSize)};
}
/// World position of a tile's centre (ground level).
inline Vec3 TileCentre(TileCoord t) {
    return {(t.first + 0.5f) * kTileSize, 0, (t.second + 0.5f) * kTileSize};
}

}  // namespace reborn

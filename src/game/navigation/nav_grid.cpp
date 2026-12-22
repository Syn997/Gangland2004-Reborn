// SPDX-License-Identifier: GPL-3.0-or-later
// game/navigation/nav_grid.cpp - see nav_grid.h
#include "game/navigation/nav_grid.h"

#include "game/city/building_cost_map.h"

#include "core/frame_probe.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "game/city/level.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_map>

namespace reborn {

namespace {

/// Marks every cell whose centre lies inside the triangle (x/z plane) as blocked. Milestone T.6: `owner` (when given)
/// records which accessory blocked a cell (`object`; -2 where two share it), so a knocked-over one can free its cells.
void BlockTriangle(std::vector<uint8_t>& grid, int cellsX, int cellsZ, const Vec3& a, const Vec3& b, const Vec3& c,
                   std::vector<int>* owner = nullptr, int object = -1,
                   std::unordered_map<size_t, std::vector<int>>* shared = nullptr) {
    const float cell = NavGrid::kCellSize;
    const int x0 = std::max(0, (int)std::floor(std::min({a.x, b.x, c.x}) / cell));
    const int x1 = std::min(cellsX - 1, (int)std::floor(std::max({a.x, b.x, c.x}) / cell));
    const int z0 = std::max(0, (int)std::floor(std::min({a.z, b.z, c.z}) / cell));
    const int z1 = std::min(cellsZ - 1, (int)std::floor(std::max({a.z, b.z, c.z}) / cell));
    auto edge = [](const Vec3& p, const Vec3& q, float x, float z) {
        return (q.x - p.x) * (z - p.z) - (q.z - p.z) * (x - p.x);
    };
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
            const float px = (x + 0.5f) * cell, pz = (z + 0.5f) * cell;
            const float e0 = edge(a, b, px, pz), e1 = edge(b, c, px, pz), e2 = edge(c, a, px, pz);
            const bool inside = (e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0);
            if (!inside) continue;
            const size_t index = (size_t)z * cellsX + x;
            if (owner && shared) {
                int& who = (*owner)[index];
                if (grid[index]) {   // walkable until now: this accessory blocks it
                    who = object;
                    shared->erase(index);
                } else if (who >= 0 && who != object) {   // another one blocks it too
                    (*shared)[index] = {who, object};
                    who = -2;
                } else if (who == -2) {
                    std::vector<int>& list = (*shared)[index];
                    if (std::find(list.begin(), list.end(), object) == list.end()) list.push_back(object);
                }
            }
            grid[index] = 0;
        }
}

/// Triangles of a model's "path" layer (its blocked footprint), in model space.
std::vector<Vec3> LoadPathTriangles(const std::string& modelPath) {
    std::vector<Vec3> triangles;
    std::vector<uint8_t> bytes;
    MmoModel mmo;
    if (!GetVfs().Read(modelPath, bytes) || !mmo.Parse(bytes.data(), bytes.size())) return triangles;
    for (const MmoLayer& layer : mmo.layers) {
        if (layer.name != "path") continue;
        for (const MmoFace& f : layer.faces) {
            if (f.index[0] >= layer.vertices.size() || f.index[1] >= layer.vertices.size() ||
                f.index[2] >= layer.vertices.size())
                continue;
            for (uint16_t index : f.index) {
                const float* p = layer.vertices[index].pos;
                triangles.push_back({p[0], p[1], p[2]});
            }
        }
    }
    return triangles;
}

}  // namespace

// ------------------------------------------------------------------------------------------ build

void NavGrid::Build(const Level& level) {
    ++mVersion;
    const FmpMap& map = level.Map();
    mTilesX = map.width;
    mTilesZ = map.height;
    mCellsX = (int)(mTilesX * kTileSize / kCellSize);
    mCellsZ = (int)(mTilesZ * kTileSize / kCellSize);
    mWalkable.assign((size_t)mCellsX * mCellsZ, 0);
    mObstacle.assign((size_t)mCellsX * mCellsZ, 0);
    mAccessoryOwner.assign((size_t)mCellsX * mCellsZ, -1);
    mSharedOwners.clear();
    mRoad.assign((size_t)mTilesX * mTilesZ, 0);
    mTileHeight.assign((size_t)mTilesX * mTilesZ, 0.f);
    mRoadTiles.clear();

    MarkGroundTiles(level);
    BlockAccessoryFootprints(level);
    OpenBorder(level);

    for (int z = 0; z < mTilesZ; ++z)
        for (int x = 0; x < mTilesX; ++x)
            if (mRoad[z * mTilesX + x]) mRoadTiles.push_back({x, z});
    const size_t walkable = (size_t)std::count(mWalkable.begin(), mWalkable.end(), 1);
    LogInfo("NavGrid: %dx%d cells, %zu walkable, %zu road tiles", mCellsX, mCellsZ, walkable, mRoadTiles.size());
}

void NavGrid::MarkGroundTiles(const Level& level) {
    const TileCatalog& catalog = level.Catalog();
    const int cellsPerTile = (int)(kTileSize / kCellSize);
    // per tile: walkable ground, and the red crosses that mark the border of the district
    std::vector<uint8_t> ground((size_t)mTilesX * mTilesZ, 0), cross((size_t)mTilesX * mTilesZ, 0);
    for (const FmpTile& t : level.Map().tiles) {
        if (t.tx < 0 || t.ty < 0 || t.tx >= mTilesX || t.ty >= mTilesZ) continue;
        mTileHeight[t.ty * mTilesX + t.tx] = t.height;
        if (t.IsBuilding()) continue;

        // the ground object decides the cost
        bool hasGround = false, redCross = false;
        int cost = (int)GroundCost::Blocked;
        for (const FmpObject& o : t.objects) {
            const TileObjectDef* def = catalog.Object(o.id);
            if (!def) continue;
            if (TileCatalog::IsGroundCatalogue(TileCatalog::CatalogueOf(o.id))) {
                cost = hasGround ? std::max(cost, def->cost) : def->cost;
                hasGround = true;
            }
            if (ToLower(def->model).find("red_cross") != std::string::npos) redCross = true;
        }
        const bool drivable = cost == (int)GroundCost::Road || cost == (int)GroundCost::Crossing;
        if (drivable && !redCross) mRoad[t.ty * mTilesX + t.tx] = 1;   // cars stay off the crosses
        ground[t.ty * mTilesX + t.tx] = cost == (int)GroundCost::Pavement || drivable;
        cross[t.ty * mTilesX + t.tx] = redCross;
    }
    for (int tile = 0; tile < mTilesX * mTilesZ; ++tile) {
        if (!ground[tile] || cross[tile]) continue;
        const int cx = (tile % mTilesX) * cellsPerTile, cz = (tile / mTilesX) * cellsPerTile;
        for (int z = 0; z < cellsPerTile; ++z)
            for (int x = 0; x < cellsPerTile; ++x) mWalkable[(cz + z) * mCellsX + cx + x] = 1;
    }
    mBorderTiles.clear();
    for (int tile = 0; tile < mTilesX * mTilesZ; ++tile)
        if (ground[tile] && cross[tile]) mBorderTiles.push_back(tile);
}

void NavGrid::OpenBorder(const Level& level) {
    // milestone 10.6 / 12: the red cross is only a mark (ground_general.ini [200] has no Cost), so in gangland.exe its
    // tile is walkable as its ground says - business doors on the border open onto it, and the campaign's scripts
    // send people beyond it (chapter 2's thief lives in a house behind the crosses). Cars stay off the crosses.
    if (mBorderTiles.empty()) return;
    const int cellsPerTile = (int)(kTileSize / kCellSize);
    for (int tile : mBorderTiles) {
        const int cx = (tile % mTilesX) * cellsPerTile, cz = (tile / mTilesX) * cellsPerTile;
        for (int z = 0; z < cellsPerTile; ++z)
            for (int x = 0; x < cellsPerTile; ++x) mWalkable[(cz + z) * mCellsX + cx + x] = 1;
    }
    BlockAccessoryFootprints(level);   // again over the border tiles
    LogInfo("NavGrid: %zu border tiles (red crosses) walkable", mBorderTiles.size());
}

void NavGrid::BlockAccessoryFootprints(const Level& level) {
    std::unordered_map<std::string, std::vector<Vec3>> trianglesByModel;
    const std::vector<LevelObject>& objects = level.Objects();
    for (size_t index = 0; index < objects.size(); ++index) {
        const LevelObject& object = objects[index];
        if (object.kind != LevelObjectKind::Accessory) continue;
        auto it = trianglesByModel.find(object.render.model);
        if (it == trianglesByModel.end())
            it = trianglesByModel.emplace(object.render.model, LoadPathTriangles(object.render.model)).first;
        const std::vector<Vec3>& triangles = it->second;
        const Mat4& world = object.render.world;
        for (size_t i = 0; i + 2 < triangles.size(); i += 3)
            BlockTriangle(mWalkable, mCellsX, mCellsZ, world.TransformPoint(triangles[i]),
                          world.TransformPoint(triangles[i + 1]), world.TransformPoint(triangles[i + 2]),
                          &mAccessoryOwner, (int)index, &mSharedOwners);
    }
}

// ------------------------------------------------------------------------------------------ queries

bool NavGrid::Road(int tileX, int tileZ) const {
    if (tileX < 0 || tileZ < 0 || tileX >= mTilesX || tileZ >= mTilesZ) return false;
    return mRoad[tileZ * mTilesX + tileX] != 0;
}

bool NavGrid::RoadAt(const Vec3& p) const {
    const TileCoord t = TileOf(p);
    return Road(t.first, t.second);
}

float NavGrid::CellHeight(int cellX, int cellZ) const {
    cellX = std::clamp(cellX, 0, std::max(0, mCellsX - 1));
    cellZ = std::clamp(cellZ, 0, std::max(0, mCellsZ - 1));
    if (!mFloor.empty()) {
        const float floor = mFloor[(size_t)cellZ * mCellsX + cellX];
        if (!std::isnan(floor)) return floor;
    }
    const int tx = (int)(cellX * kCellSize / kTileSize), tz = (int)(cellZ * kCellSize / kTileSize);
    if (tx < 0 || tz < 0 || tx >= mTilesX || tz >= mTilesZ) return 0;
    return mTileHeight[tz * mTilesX + tx];
}

float NavGrid::HeightAt(const Vec3& p) const {
    if (mCellsX == 0) return 0;
    if (mFloor.empty()) {   // no building opened: the ground tiles
        const TileCoord t = TileOf(p);
        if (t.first < 0 || t.second < 0 || t.first >= mTilesX || t.second >= mTilesZ) return 0;
        return mTileHeight[t.second * mTilesX + t.first];
    }
    // bilinear between the four nearest cell centres
    const float fx = p.x / kCellSize - 0.5f, fz = p.z / kCellSize - 0.5f;
    const int x0 = (int)std::floor(fx), z0 = (int)std::floor(fz);
    const float tx = fx - x0, tz = fz - z0;
    const float a = CellHeight(x0, z0) * (1 - tx) + CellHeight(x0 + 1, z0) * tx;
    const float b = CellHeight(x0, z0 + 1) * (1 - tx) + CellHeight(x0 + 1, z0 + 1) * tx;
    return a * (1 - tz) + b * tz;
}

void NavGrid::AddFloorHeights(const LevelBuilding& building) {
    std::vector<uint8_t> bytes;
    MmoModel model;
    if (!GetVfs().Read(building.model, bytes) || !model.Parse(bytes.data(), bytes.size())) return;
    const MmoLayer* floor = model.FindLayer("inside height");
    if (!floor || floor->faces.empty()) return;
    if (mFloor.empty()) mFloor.assign((size_t)mCellsX * mCellsZ, std::numeric_limits<float>::quiet_NaN());
    int cells = 0;
    float lowest = 1e9f;
    for (const MmoFace& face : floor->faces) {
        Vec3 v[3];
        for (int i = 0; i < 3; ++i) {
            const float* p = floor->vertices[face.index[i]].pos;
            v[i] = building.world.TransformPoint(Vec3(p[0], p[1], p[2]));
        }
        // every cell centre inside the triangle (seen from above) takes its height there
        const float minX = std::min({v[0].x, v[1].x, v[2].x}), maxX = std::max({v[0].x, v[1].x, v[2].x});
        const float minZ = std::min({v[0].z, v[1].z, v[2].z}), maxZ = std::max({v[0].z, v[1].z, v[2].z});
        const float area = (v[1].x - v[0].x) * (v[2].z - v[0].z) - (v[2].x - v[0].x) * (v[1].z - v[0].z);
        if (std::fabs(area) < 1e-6f) continue;
        for (int z = std::max(0, CellOf(minZ)); z <= std::min(mCellsZ - 1, CellOf(maxZ)); ++z)
            for (int x = std::max(0, CellOf(minX)); x <= std::min(mCellsX - 1, CellOf(maxX)); ++x) {
                const float px = (x + 0.5f) * kCellSize, pz = (z + 0.5f) * kCellSize;
                const float w1 = ((px - v[0].x) * (v[2].z - v[0].z) - (v[2].x - v[0].x) * (pz - v[0].z)) / area;
                const float w2 = ((v[1].x - v[0].x) * (pz - v[0].z) - (px - v[0].x) * (v[1].z - v[0].z)) / area;
                const float w0 = 1 - w1 - w2;
                constexpr float kEdge = -0.02f;   // cells right on an edge count
                if (w0 < kEdge || w1 < kEdge || w2 < kEdge) continue;
                const float height = v[0].y * w0 + v[1].y * w1 + v[2].y * w2;
                float& cell = mFloor[(size_t)z * mCellsX + x];
                if (std::isnan(cell)) ++cells;
                cell = std::isnan(cell) ? height : std::max(cell, height);
                lowest = std::min(lowest, height);
            }
    }
    if (cells > 0) LogInfo("NavGrid: building %d floor heights for %d cells (lowest %.2f m)", building.id, cells, lowest);
}

bool NavGrid::LineOfSight(const Vec3& a, const Vec3& b) const {
    constexpr float kStep = 0.2f, kIgnoreEnds = 0.3f;   // the walls are one 0.625 m cell thick
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float length = std::sqrt(dx * dx + dz * dz);
    for (float d = kIgnoreEnds; d < length - kIgnoreEnds; d += kStep) {
        const float t = d / length;
        if (!WalkableAt(Vec3(a.x + dx * t, 0, a.z + dz * t))) return false;
    }
    return true;
}

bool NavGrid::OpenBuilding(const LevelBuilding& building) {
    ++mVersion;
    // the original's own walk data: the interior's cost map, cell for cell (same 0.625 m cells as this grid)
    BuildingCostMap costMap;
    if (costMap.Load(building)) {
        const float c = std::cos(-building.yaw), s = std::sin(-building.yaw);
        const float half = std::max(building.tilesX, building.tilesZ) * kTileSize * 0.5f;
        const int x0 = std::max(0, CellOf(building.centre.x - half)), x1 = std::min(mCellsX - 1, CellOf(building.centre.x + half - 0.01f));
        const int z0 = std::max(0, CellOf(building.centre.z - half)), z1 = std::min(mCellsZ - 1, CellOf(building.centre.z + half - 0.01f));
        int opened = 0;
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) {
                const float wx = (x + 0.5f) * kCellSize - building.centre.x, wz = (z + 0.5f) * kCellSize - building.centre.z;
                const float mx = c * wx + s * wz, mz = -s * wx + c * wz;   // RotateY(-yaw)
                int column, row;
                if (!costMap.CellAt(mx, mz, column, row) || !costMap.Walkable(column, row)) continue;
                if (!mWalkable[z * mCellsX + x]) {
                    mWalkable[z * mCellsX + x] = 1;
                    ++opened;
                }
            }
        // doorsteps: a gap in the outline leads out; where the cells right outside it are blocked (a kerb,
        // a step, the edge of the next ground tile) the way out is opened up to 2 m, until it meets walkable
        // ground (Reborn's ground marking is coarser than the original's map)
        const float cy = std::cos(building.yaw), sy = std::sin(building.yaw);
        auto toWorld = [&](const Vec3& m) {   // RotateY(yaw)
            return Vec3(cy * m.x + sy * m.z + building.centre.x, 0, -sy * m.x + cy * m.z + building.centre.z);
        };
        const int columns = costMap.Columns(), rows = costMap.Rows();
        for (int row = 0; row < rows; ++row)
            for (int column = 0; column < columns; ++column) {
                if (!costMap.Walkable(column, row)) continue;
                std::vector<Vec3> outs;   // model-space directions out of the footprint
                if (row == rows - 1) outs.push_back({0, 0, -1});
                if (row == 0) outs.push_back({0, 0, 1});
                if (column == 0) outs.push_back({1, 0, 0});
                if (column == columns - 1) outs.push_back({-1, 0, 0});
                for (const Vec3& dir : outs) {
                    const Vec3 start = costMap.CellCentre(column, row);
                    std::vector<int> carve;
                    bool reached = false;
                    for (int step = 1; step <= 3 && !reached; ++step) {
                        const Vec3 w = toWorld(start + dir * (step * kCellSize));
                        const int cx = CellOf(w.x), cz = CellOf(w.z);
                        if (!InGrid(cx, cz)) break;
                        if (mWalkable[cz * mCellsX + cx]) reached = true;
                        else carve.push_back(cz * mCellsX + cx);
                    }
                    if (!reached) continue;
                    for (int index : carve) {
                        mWalkable[index] = 1;
                        ++opened;
                    }
                }
            }
        LogInfo("NavGrid: opened building %d (%s) from %s, %d cells", building.id, building.name.c_str(),
                building.costMap.c_str(), opened);
        AddFloorHeights(building);
        return opened > 0;
    }
    // no cost map: the model's layers (floor, furniture, door)
    std::vector<uint8_t> bytes;
    MmoModel model;
    if (!GetVfs().Read(building.model, bytes) || !model.Parse(bytes.data(), bytes.size())) return false;

    // axis-aligned boxes in model space
    struct Box {
        float minX, maxX, minZ, maxZ;
        bool Contains(float x, float z) const { return x >= minX && x <= maxX && z >= minZ && z <= maxZ; }
    };
    auto boundsOf = [](const MmoLayer& layer, float grow) {
        Box box{1e9f, -1e9f, 1e9f, -1e9f};
        for (const MmoVertex& v : layer.vertices) {
            box.minX = std::min(box.minX, v.pos[0]);
            box.maxX = std::max(box.maxX, v.pos[0]);
            box.minZ = std::min(box.minZ, v.pos[2]);
            box.maxZ = std::max(box.maxZ, v.pos[2]);
        }
        return Box{box.minX - grow, box.maxX + grow, box.minZ - grow, box.maxZ + grow};
    };
    // the room: the "inside physics" box (the "inside" mesh may include a backyard)
    const MmoLayer* floor = model.FindLayer("inside physics");
    if (!floor) floor = model.FindLayer("inside height");
    if (!floor) floor = model.FindLayer("inside");
    if (!floor) return false;
    const Box room = boundsOf(*floor, -0.6f);   // the outer walls are thin: keep a cell away from them
    std::vector<Box> furniture;
    for (const MmoLayer& layer : model.layers)
        if (StartsWith(layer.name, "collision")) furniture.push_back(boundsOf(layer, 0.25f));
    // a corridor through the wall at the door (a capsule 1.6 m wide: narrower than the 1 m walk cells, a
    // door would not open the grid at all). Doors in a wall lead out along the wall's normal; corner
    // buildings have their door in the chamfered corner and lead out diagonally. Models without a door
    // (gambling dens, speakeasies: an opening in their front) get one in the middle of the front (-Z).
    struct Corridor {
        float ax, az, bx, bz, radius;
        bool Contains(float x, float z) const {
            const float dx = bx - ax, dz = bz - az, len2 = dx * dx + dz * dz;
            const float t = len2 > 0 ? std::clamp(((x - ax) * dx + (z - az) * dz) / len2, 0.f, 1.f) : 0.f;
            const float px = ax + dx * t - x, pz = az + dz * t - z;
            return px * px + pz * pz <= radius * radius;
        }
    };
    std::vector<Corridor> doors;
    const Box inside = boundsOf(*floor, 0);
    const MmoLayer* door = model.FindLayer("door closed");
    if (!door) door = model.FindLayer("door open");
    float cx = 0, cz = inside.minZ, nx = 0, nz = -1;   // door centre and the way out
    if (door) {
        const Box d = boundsOf(*door, 0);
        cx = (d.minX + d.maxX) * 0.5f;
        cz = (d.minZ + d.maxZ) * 0.5f;
        const float toWall[4] = {std::fabs(cz - inside.minZ), std::fabs(cz - inside.maxZ), std::fabs(cx - inside.minX),
                                 std::fabs(cx - inside.maxX)};
        const int wall = (int)(std::min_element(toWall, toWall + 4) - toWall);
        if (toWall[wall] < 0.8f) {   // in a straight wall
            nx = wall == 2 ? -1.f : wall == 3 ? 1.f : 0.f;
            nz = wall == 0 ? -1.f : wall == 1 ? 1.f : 0.f;
        } else {   // in a chamfered corner: away from the room's middle
            const float mx = (inside.minX + inside.maxX) * 0.5f, mz = (inside.minZ + inside.maxZ) * 0.5f;
            const float len = std::max(0.01f, std::sqrt((cx - mx) * (cx - mx) + (cz - mz) * (cz - mz)));
            nx = (cx - mx) / len;
            nz = (cz - mz) / len;
        }
    }
    // from 1 m inside the door to 1.5 m beyond the room's outer bounds along the way out
    float out = 0;
    while (out < 20.f && cx + nx * out >= inside.minX && cx + nx * out <= inside.maxX && cz + nz * out >= inside.minZ &&
           cz + nz * out <= inside.maxZ)
        out += 0.25f;
    doors.push_back({cx - nx * 1.f, cz - nz * 1.f, cx + nx * (out + 1.5f), cz + nz * (out + 1.5f), 0.8f});

    // world -> model: undo the building's translation and quarter turn
    const float c = std::cos(-building.yaw), s = std::sin(-building.yaw);
    const float half = std::max(building.tilesX, building.tilesZ) * kTileSize * 0.5f + 2.f;
    const int x0 = std::max(0, CellOf(building.centre.x - half)), x1 = std::min(mCellsX - 1, CellOf(building.centre.x + half));
    const int z0 = std::max(0, CellOf(building.centre.z - half)), z1 = std::min(mCellsZ - 1, CellOf(building.centre.z + half));
    int opened = 0;
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
            const float wx = (x + 0.5f) * kCellSize - building.centre.x, wz = (z + 0.5f) * kCellSize - building.centre.z;
            const float mx = c * wx + s * wz, mz = -s * wx + c * wz;   // RotateY(-yaw)
            bool walkable = room.Contains(mx, mz);
            for (const Box& f : furniture)
                if (f.Contains(mx, mz)) walkable = false;
            for (const Corridor& d : doors)
                if (d.Contains(mx, mz)) walkable = true;
            if (walkable && !mWalkable[z * mCellsX + x]) {
                mWalkable[z * mCellsX + x] = 1;
                ++opened;
            }
        }
    LogInfo("NavGrid: opened building %d (%s), %d cells", building.id, building.name.c_str(), opened);
    AddFloorHeights(building);
    return opened > 0;
}

int NavGrid::AccessoryOwner(int cellX, int cellZ) const {
    return InGrid(cellX, cellZ) && !mAccessoryOwner.empty() ? mAccessoryOwner[(size_t)cellZ * mCellsX + cellX] : -1;
}

bool NavGrid::AccessoriesOnly(int cellX, int cellZ, const std::function<bool(int)>& which) const {
    const int owner = AccessoryOwner(cellX, cellZ);
    if (owner >= 0) return which(owner);
    if (owner != -2) return false;
    auto it = mSharedOwners.find((size_t)cellZ * mCellsX + cellX);
    if (it == mSharedOwners.end()) return false;
    return std::all_of(it->second.begin(), it->second.end(), which);
}

int NavGrid::ReleaseAccessory(int object, const Vec3& centre, float radius) {
    if (object < 0 || mAccessoryOwner.empty()) return 0;
    const int x0 = std::max(0, CellOf(centre.x - radius)), x1 = std::min(mCellsX - 1, CellOf(centre.x + radius));
    const int z0 = std::max(0, CellOf(centre.z - radius)), z1 = std::min(mCellsZ - 1, CellOf(centre.z + radius));
    int freed = 0;
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
            const size_t index = (size_t)z * mCellsX + x;
            if (mAccessoryOwner[index] == -2) {   // shared: the others still block it
                auto it = mSharedOwners.find(index);
                if (it == mSharedOwners.end()) continue;
                std::vector<int>& list = it->second;
                list.erase(std::remove(list.begin(), list.end(), object), list.end());
                if (list.size() == 1) mAccessoryOwner[index] = list.front();
                if (list.size() <= 1) mSharedOwners.erase(it);
                continue;
            }
            if (mAccessoryOwner[index] != object) continue;
            mAccessoryOwner[index] = -1;
            mWalkable[index] = 1;
            ++freed;
        }
    if (freed) ++mVersion;
    return freed;
}

void NavGrid::AddObstacle(const Vec3& centre, float radius, int delta) {
    ++mVersion;
    const int x0 = CellOf(centre.x - radius), x1 = CellOf(centre.x + radius);
    const int z0 = CellOf(centre.z - radius), z1 = CellOf(centre.z + radius);
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
            if (!InGrid(x, z)) continue;
            const float cx = (x + 0.5f) * kCellSize - centre.x, cz = (z + 0.5f) * kCellSize - centre.z;
            if (cx * cx + cz * cz > radius * radius) continue;
            uint8_t& count = mObstacle[(size_t)z * mCellsX + x];
            count = (uint8_t)std::clamp((int)count + delta, 0, 255);
        }
}

void NavGrid::AddObstacleBox(const Vec3& centre, const Vec3& forward, float halfLength, float halfWidth, int delta) {
    ++mVersion;
    const float reach = std::sqrt(halfLength * halfLength + halfWidth * halfWidth);
    const int x0 = CellOf(centre.x - reach), x1 = CellOf(centre.x + reach);
    const int z0 = CellOf(centre.z - reach), z1 = CellOf(centre.z + reach);
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
            if (!InGrid(x, z)) continue;
            const float dx = (x + 0.5f) * kCellSize - centre.x, dz = (z + 0.5f) * kCellSize - centre.z;
            const float along = dx * forward.x + dz * forward.z, across = dx * -forward.z + dz * forward.x;
            if (std::fabs(along) > halfLength || std::fabs(across) > halfWidth) continue;
            uint8_t& count = mObstacle[(size_t)z * mCellsX + x];
            count = (uint8_t)std::clamp((int)count + delta, 0, 255);
        }
}

bool NavGrid::LineWalkable(const Vec3& a, const Vec3& b) const {
    constexpr float kClearance = 0.3f;
    const float dx = b.x - a.x, dz = b.z - a.z;
    const int steps = std::max(1, (int)(std::sqrt(dx * dx + dz * dz) / (kCellSize * 0.4f)));
    for (int i = 0; i <= steps; ++i) {
        const float t = (float)i / steps;
        const Vec3 p(a.x + dx * t, 0, a.z + dz * t);
        if (!WalkableAt(p)) return false;
        for (float ox : {-kClearance, kClearance})
            for (float oz : {-kClearance, kClearance})
                if (!WalkableAt(Vec3(p.x + ox, 0, p.z + oz))) return false;
    }
    return true;
}

Vec3 NavGrid::NearestWalkable(const Vec3& p, float maxRadius) const {
    if (WalkableAt(p)) return p;
    // rings of 16 samples, growing by one cell
    for (float r = kCellSize; r <= maxRadius; r += kCellSize)
        for (int i = 0; i < 16; ++i) {
            const float angle = i * kPi / 8;
            const Vec3 q(p.x + std::cos(angle) * r, p.y, p.z + std::sin(angle) * r);
            if (WalkableAt(q)) return Vec3((CellOf(q.x) + 0.5f) * kCellSize, p.y, (CellOf(q.z) + 0.5f) * kCellSize);
        }
    return p;
}

Vec3 NavGrid::RandomWalkable(Random& random, const Vec3& centre, float radius) const {
    for (int attempt = 0; attempt < 40; ++attempt) {
        const float angle = random.Range(0, 2 * kPi);
        const float r = random.Range(0, radius);
        const Vec3 q(centre.x + std::cos(angle) * r, 0, centre.z + std::sin(angle) * r);
        if (WalkableAt(q)) return q;
    }
    return centre;
}

void NavGrid::UpdateComponents() const {
    // 4-neighbours: a diagonal step needs both side cells free, so it never joins two areas. The walkable stretches of
    // each row, joined with those they touch in the row before (the joined city has about 900000 cells, and every
    // parked car changes the grid: a flood from cell to cell took 14 ms)
    struct Run {
        int from, to;   // cells of the row, both included
    };
    std::vector<Run> runs;
    std::vector<int> parent;
    std::vector<size_t> rowStart((size_t)mCellsZ + 1, 0);
    const auto root = [&](int r) {
        while (parent[(size_t)r] != r) r = parent[(size_t)r] = parent[(size_t)parent[(size_t)r]];
        return r;
    };
    for (int z = 0; z < mCellsZ; ++z) {
        const size_t row = (size_t)z * mCellsX;
        size_t above = z > 0 ? rowStart[(size_t)z - 1] : 0;
        const size_t aboveEnd = runs.size();
        rowStart[(size_t)z] = aboveEnd;
        for (int x = 0; x < mCellsX; ++x) {
            if (!mWalkable[row + x] || mObstacle[row + x]) continue;
            Run run{x, x};
            while (run.to + 1 < mCellsX && mWalkable[row + run.to + 1] && !mObstacle[row + run.to + 1]) ++run.to;
            x = run.to;
            const int self = (int)runs.size();
            runs.push_back(run);
            parent.push_back(self);
            while (above < aboveEnd && runs[above].to < run.from) ++above;
            for (size_t a = above; a < aboveEnd && runs[a].from <= run.to; ++a) parent[(size_t)root((int)a)] = root(self);
        }
    }
    rowStart[(size_t)mCellsZ] = runs.size();
    mComponent.assign((size_t)mCellsX * mCellsZ, -1);
    for (int z = 0; z < mCellsZ; ++z) {
        int* const row = mComponent.data() + (size_t)z * mCellsX;
        for (size_t r = rowStart[(size_t)z]; r < rowStart[(size_t)z + 1]; ++r)
            std::fill(row + runs[r].from, row + runs[r].to + 1, root((int)r));
    }
    mComponentsVersion = mVersion;
}

bool NavGrid::Reachable(const Vec3& from, const Vec3& to) const {
    if (!WalkableAt(to)) return false;
    const Vec3 start = WalkableAt(from) ? from : NearestWalkable(from, 4);
    if (!WalkableAt(start)) return false;
    if (mComponentsVersion != mVersion) UpdateComponents();
    return mComponent[(size_t)(CellOf(start.z) * mCellsX + CellOf(start.x))] ==
           mComponent[(size_t)(CellOf(to.z) * mCellsX + CellOf(to.x))];
}

bool NavGrid::ReachableWithin(const Vec3& from, const Vec3& to, int maxCells) const {
    if (!WalkableAt(to)) return false;
    const Vec3 startPoint = WalkableAt(from) ? from : NearestWalkable(from, 4);
    if (!WalkableAt(startPoint)) return false;
    const int start = CellOf(startPoint.z) * mCellsX + CellOf(startPoint.x);
    if (start != mFloodStart || mFloodVersion != mVersion || mFloodLimit != maxCells) {
        mFlooded.assign((size_t)mCellsX * mCellsZ, 0);
        std::queue<int> queue;
        queue.push(start);
        mFlooded[(size_t)start] = 1;
        int count = 1;
        while (!queue.empty() && count < maxCells) {
            const int cell = queue.front();
            queue.pop();
            const int x = cell % mCellsX, z = cell / mCellsX;
            const int around[4][2] = {{x + 1, z}, {x - 1, z}, {x, z + 1}, {x, z - 1}};
            for (const auto& c : around) {
                if (!Walkable(c[0], c[1])) continue;
                const int index = c[1] * mCellsX + c[0];
                if (mFlooded[(size_t)index]) continue;
                mFlooded[(size_t)index] = 1;
                queue.push(index);
                if (++count >= maxCells) break;
            }
        }
        mFloodStart = start;
        mFloodVersion = mVersion;
        mFloodLimit = maxCells;
    }
    return mFlooded[(size_t)(CellOf(to.z) * mCellsX + CellOf(to.x))] != 0;
}

std::vector<Vec3> NavGrid::FindPath(const Vec3& from, const Vec3& toIn, int maxExpandedNodes) const {
    probe::Count("path searches");
    const Vec3 to = NearestWalkable(toIn);
    int sx = CellOf(from.x), sz = CellOf(from.z);
    const int gx = CellOf(to.x), gz = CellOf(to.z);
    if (!InGrid(sx, sz) || !Walkable(gx, gz)) return {};
    if (!Walkable(sx, sz)) {   // standing on a blocked cell (e.g. pushed into a lamp): start nearby
        const Vec3 start = NearestWalkable(from, 4);
        sx = CellOf(start.x);
        sz = CellOf(start.z);
    }
    if (LineWalkable(from, to)) return {to};
    const int start = sz * mCellsX + sx, goal = gz * mCellsX + gx;
    // cut off from the goal (a closed building, the other side of a wall): no search over the whole map
    if (mComponentsVersion != mVersion) UpdateComponents();
    if (Walkable(sx, sz) && mComponent[(size_t)start] != mComponent[(size_t)goal]) {
        // milestone 12: shut in by people and furniture (a man behind the boss's desk, inside the round wall of his
        // chair): he squeezes out to the nearest cell within 3 m from which the goal can be reached
        int best = -1;
        float bestDistance = 1e9f;
        constexpr int kSqueeze = 5;   // cells (0.625 m)
        for (int dz = -kSqueeze; dz <= kSqueeze; ++dz)
            for (int dx = -kSqueeze; dx <= kSqueeze; ++dx) {
                const int x = sx + dx, z = sz + dz;
                if (!InGrid(x, z) || !Walkable(x, z)) continue;
                const int index = z * mCellsX + x;
                if (mComponent[(size_t)index] != mComponent[(size_t)goal]) continue;
                const float d = (float)(dx * dx + dz * dz);
                if (d < bestDistance) bestDistance = d, best = index;
            }
        if (best < 0) return {};
        std::vector<Vec3> path = FindPath(Vec3((best % mCellsX + 0.5f) * kCellSize, 0, (best / mCellsX + 0.5f) * kCellSize), toIn,
                                          maxExpandedNodes);
        if (!path.empty()) path.insert(path.begin(), Vec3((best % mCellsX + 0.5f) * kCellSize, 0, (best / mCellsX + 0.5f) * kCellSize));
        return path;
    }

    // --- A*: octile distance heuristic, diagonal moves only when both neighbours are free
    struct Node {
        float f;
        int index;
        bool operator<(const Node& o) const { return f > o.f; }   // min-heap
    };
    const size_t cellCount = (size_t)mCellsX * mCellsZ;
    if (mSearchStamp.size() != cellCount) {
        mSearchCost.assign(cellCount, 0.f);
        mSearchParent.assign(cellCount, -1);
        mSearchStamp.assign(cellCount, 0);
        mSearchGeneration = 0;
    }
    if (++mSearchGeneration == 0) {   // wrapped around: forget every old stamp
        std::fill(mSearchStamp.begin(), mSearchStamp.end(), 0);
        mSearchGeneration = 1;
    }
    const uint32_t generation = mSearchGeneration;
    auto cost = [&](int index) { return mSearchStamp[(size_t)index] == generation ? mSearchCost[(size_t)index] : 1e30f; };
    auto parentOf = [&](int index) { return mSearchStamp[(size_t)index] == generation ? mSearchParent[(size_t)index] : -1; };
    auto set = [&](int index, float c, int parent) {
        mSearchStamp[(size_t)index] = generation;
        mSearchCost[(size_t)index] = c;
        mSearchParent[(size_t)index] = parent;
    };
    std::priority_queue<Node> open;
    auto heuristic = [&](int index) {
        const float dx = (float)std::abs(index % mCellsX - gx), dz = (float)std::abs(index / mCellsX - gz);
        return std::max(dx, dz) + 0.414f * std::min(dx, dz);
    };
    set(start, 0, -1);
    open.push({heuristic(start), start});

    static const int kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const int kDz[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    int expanded = 0;
    while (!open.empty() && expanded < maxExpandedNodes) {
        const Node node = open.top();
        open.pop();
        if (node.index == goal) break;
        const float nodeCost = cost(node.index);
        if (node.f - heuristic(node.index) > nodeCost + 1e-3f) continue;   // outdated entry
        ++expanded;
        const int x = node.index % mCellsX, z = node.index / mCellsX;
        for (int k = 0; k < 8; ++k) {
            const int nx = x + kDx[k], nz = z + kDz[k];
            if (!Walkable(nx, nz)) continue;
            const bool diagonal = k >= 4;
            if (diagonal && (!Walkable(x + kDx[k], z) || !Walkable(x, z + kDz[k]))) continue;
            const int next = nz * mCellsX + nx;
            const float nextCost = nodeCost + (diagonal ? 1.414f : 1.f);
            if (nextCost < cost(next)) {
                set(next, nextCost, node.index);
                open.push({nextCost + heuristic(next), next});
            }
        }
    }
    probe::Count("expanded", expanded);
    if (parentOf(goal) < 0 && goal != start) {
        probe::Count("failed searches");
        return {};
    }

    std::vector<Vec3> cells;
    for (int i = goal; i >= 0 && i != start; i = parentOf(i))
        cells.push_back({(i % mCellsX + 0.5f) * kCellSize, 0, (i / mCellsX + 0.5f) * kCellSize});
    std::reverse(cells.begin(), cells.end());
    if (!cells.empty()) cells.back() = to;

    // --- string pulling: from each waypoint jump to the farthest cell still in straight line - looking at most
    // kPullCells ahead (a long path checked against every later cell cost a slow frame; it gets a few more corners)
    constexpr size_t kPullCells = 80;   // 50 m
    std::vector<Vec3> path;
    Vec3 current = from;
    size_t i = 0;
    while (i < cells.size()) {
        size_t farthest = i;
        for (size_t j = std::min(cells.size() - 1, i + kPullCells); j > i; --j)
            if (LineWalkable(current, cells[j])) {
                farthest = j;
                break;
            }
        path.push_back(cells[farthest]);
        current = cells[farthest];
        i = farthest + 1;
    }
    return path;
}

std::vector<TileCoord> NavGrid::RoadPath(TileCoord from, TileCoord to) const {
    if (!Road(from.first, from.second) || !Road(to.first, to.second)) return {};
    constexpr int kUnvisited = -2, kRoot = -1;
    std::vector<int> parent((size_t)mTilesX * mTilesZ, kUnvisited);
    const int start = from.second * mTilesX + from.first, goal = to.second * mTilesX + to.first;
    std::queue<int> queue;
    parent[start] = kRoot;
    queue.push(start);
    static const int kSteps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (!queue.empty()) {
        const int current = queue.front();
        queue.pop();
        if (current == goal) break;
        const int x = current % mTilesX, z = current / mTilesX;
        for (const auto& step : kSteps) {
            const int nx = x + step[0], nz = z + step[1];
            if (!Road(nx, nz)) continue;
            const int next = nz * mTilesX + nx;
            if (parent[next] != kUnvisited) continue;
            parent[next] = current;
            queue.push(next);
        }
    }
    if (parent[goal] == kUnvisited) return {};
    std::vector<TileCoord> path;
    for (int i = goal; i != kRoot; i = parent[i]) path.push_back({i % mTilesX, i / mTilesX});
    std::reverse(path.begin(), path.end());
    return path;
}

}  // namespace reborn

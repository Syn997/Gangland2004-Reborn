// SPDX-License-Identifier: GPL-3.0-or-later
// game/city/building_cost_map.cpp - see building_cost_map.h
#include "game/city/building_cost_map.h"

#include "core/strings.h"
#include "core/vfs.h"
#include "game/city/level.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

std::string ReplaceFirst(std::string text, const std::string& what, const std::string& with) {
    const size_t at = text.find(what);
    if (at != std::string::npos) text.replace(at, what.size(), with);
    return text;
}

bool Exists(const std::string& path) {
    std::vector<uint8_t> bytes;
    return !path.empty() && GetVfs().Read(path, bytes);
}

}  // namespace

std::string FindCostMapFile(const std::string& modelPath, const std::string& businessMapFile, bool& mirror) {
    mirror = false;
    std::string model = ToLower(modelPath);
    model = model.substr(model.find_last_of('/') + 1);
    if (EndsWith(model, ".mmo")) model.resize(model.size() - 4);
    const bool mirrored = EndsWith(model, "_mirror");
    const bool corner = model.find("_corner") != std::string::npos;
    const std::string folder = "data/maps/buildings/";

    // the business part's file (FUN_00573040: "_standard_" -> "_corner_" on corner tiles)
    if (!businessMapFile.empty()) {
        std::string file = ToLower(businessMapFile);
        if (corner) file = ReplaceFirst(file, "_standard_", "_corner_");
        if (mirrored) {   // a file of its own for the mirrored corner, else the corner file read backwards
            const std::string own = ReplaceFirst(file, "_building.cst", "_mirror_building.cst");
            if (Exists(own)) return own;
            mirror = true;
        }
        if (Exists(file)) return file;
        mirror = false;
    }
    // from the model's name
    if (Exists(folder + model + "_building.cst")) return folder + model + "_building.cst";
    std::string base = mirrored ? model.substr(0, model.size() - 7) : model;
    for (const std::string& name : {base + "_building.cst", base + "_standard_building.cst"})
        if (Exists(folder + name)) {
            mirror = mirrored;
            return folder + name;
        }
    return {};
}

bool BuildingCostMap::Load(const LevelBuilding& building) {
    mColumns = mRows = 0;
    mCost.clear();
    if (building.costMap.empty()) return false;
    std::vector<uint8_t> bytes;
    if (!GetVfs().Read(building.costMap, bytes)) return false;
    // model-space size: the footprint turned back by the building's quarter turns
    const int quarter = ((int)std::lround(building.yaw / (kPi * 0.5f)) % 4 + 4) % 4;
    const int tilesX = quarter % 2 ? building.tilesZ : building.tilesX;
    const int tilesZ = quarter % 2 ? building.tilesX : building.tilesZ;
    int columns = tilesX * 8, rows = tilesZ * 8;
    if ((size_t)columns * rows * 3 != bytes.size()) std::swap(columns, rows);
    if ((size_t)columns * rows * 3 != bytes.size()) return false;
    mColumns = columns;
    mRows = rows;
    mCost.resize((size_t)columns * rows);
    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column) {
            const size_t i = ((size_t)row * columns + column) * 3;
            const int target = building.costMapMirror ? columns - 1 - column : column;   // LoadCostMap's mirror
            mCost[(size_t)row * columns + target] = (uint16_t)(bytes[i + 1] | (bytes[i + 2] << 8));
        }
    return true;
}

bool BuildingCostMap::Walkable(int column, int row) const {
    if (column < 0 || row < 0 || column >= mColumns || row >= mRows) return false;
    return (mCost[(size_t)row * mColumns + column] & 2) == 0;
}

uint16_t BuildingCostMap::Cost(int column, int row) const {
    if (column < 0 || row < 0 || column >= mColumns || row >= mRows) return 0;
    return mCost[(size_t)row * mColumns + column];
}

bool BuildingCostMap::WorkSpot(Vec3& spot) const {
    for (int row = 0; row < mRows; ++row)
        for (int column = 0; column < mColumns; ++column) {
            const uint16_t cost = Cost(column, row);
            if ((cost & 0x0C) != 0 && (cost & 0x2000) == 0) {   // (the boss's chair is a blocked cell)
                spot = CellCentre(column, row);
                return true;
            }
        }
    return false;
}

std::vector<BuildingCostMap::DefendSpot> BuildingCostMap::DefendSpots() const {
    std::vector<DefendSpot> spots;
    for (int row = 0; row < mRows; ++row)
        for (int column = 0; column < mColumns; ++column) {
            if ((Cost(column, row) & 0x1000) == 0) continue;
            // the nearest side of the outline: the front (last row) is -Z, the back +Z, column 0 +X, the last -X
            const int toFront = mRows - 1 - row, toBack = row, toRight = column, toLeft = mColumns - 1 - column;
            const int nearest = std::min(std::min(toFront, toBack), std::min(toRight, toLeft));
            const Vec3 outward = nearest == toFront ? Vec3(0, 0, -1) : nearest == toBack ? Vec3(0, 0, 1)
                                 : nearest == toRight ? Vec3(1, 0, 0) : Vec3(-1, 0, 0);
            spots.push_back({CellCentre(column, row), outward});
        }
    return spots;
}

Vec3 BuildingCostMap::ToWorld(const LevelBuilding& building, const Vec3& m) {
    const float cy = std::cos(building.yaw), sy = std::sin(building.yaw);
    return Vec3(cy * m.x + sy * m.z + building.centre.x, 0, -sy * m.x + cy * m.z + building.centre.z);
}

bool BuildingCostMap::CellAt(float modelX, float modelZ, int& column, int& row) const {
    column = (int)std::floor((mColumns * kCellSize * 0.5f - modelX) / kCellSize);
    row = (int)std::floor((mRows * kCellSize * 0.5f - modelZ) / kCellSize);
    return column >= 0 && row >= 0 && column < mColumns && row < mRows;
}

Vec3 BuildingCostMap::CellCentre(int column, int row) const {
    return Vec3(mColumns * kCellSize * 0.5f - (column + 0.5f) * kCellSize, 0, mRows * kCellSize * 0.5f - (row + 0.5f) * kCellSize);
}

bool BuildingCostMap::Entrance(Vec3& door, Vec3& outward) const {
    if (mColumns == 0) return false;
    // the free cells of the outline, walked around once, split into gaps
    std::vector<std::pair<int, int>> ring;
    for (int c = 0; c < mColumns; ++c) ring.push_back({c, mRows - 1});            // the front row
    for (int r = mRows - 2; r >= 0; --r) ring.push_back({mColumns - 1, r});
    for (int c = mColumns - 2; c >= 0; --c) ring.push_back({c, 0});                // the back row
    for (int r = 1; r < mRows - 1; ++r) ring.push_back({0, r});
    std::vector<std::vector<std::pair<int, int>>> gaps;
    bool open = false;
    for (const auto& cell : ring) {
        if (!Walkable(cell.first, cell.second)) {
            open = false;
            continue;
        }
        if (!open) gaps.emplace_back();
        gaps.back().push_back(cell);
        open = true;
    }
    if (gaps.size() > 1 && open && Walkable(ring.front().first, ring.front().second)) {   // wraps around
        gaps.front().insert(gaps.front().end(), gaps.back().begin(), gaps.back().end());
        gaps.pop_back();
    }
    if (gaps.empty()) return false;
    // the front door: the gap with the most cells in the front row, else the gap nearest the front
    const std::vector<std::pair<int, int>>* best = nullptr;
    float bestScore = -1e9f;
    for (const auto& gap : gaps) {
        int front = 0;
        float meanRow = 0;
        for (const auto& cell : gap) {
            front += cell.second == mRows - 1;
            meanRow += cell.second;
        }
        const float score = front * 1000.f + meanRow / gap.size();
        if (score > bestScore) bestScore = score, best = &gap;
    }
    Vec3 sum;
    for (const auto& cell : *best) sum = sum + CellCentre(cell.first, cell.second);
    door = sum * (1.f / best->size());
    // out: away from the middle, snapped to the wall's normal unless it is a cut corner
    const float halfW = mColumns * kCellSize * 0.5f, halfD = mRows * kCellSize * 0.5f;
    const bool nearX = std::fabs(std::fabs(door.x) - halfW) < 1.5f, nearZ = std::fabs(std::fabs(door.z) - halfD) < 1.5f;
    outward = Vec3(nearX ? (door.x > 0 ? 1.f : -1.f) : 0.f, 0, nearZ ? (door.z > 0 ? 1.f : -1.f) : 0.f);
    if (!nearX && !nearZ) outward = Vec3(0, 0, -1);
    const float len = std::sqrt(outward.x * outward.x + outward.z * outward.z);
    outward = outward * (1.f / len);
    return true;
}

}  // namespace reborn

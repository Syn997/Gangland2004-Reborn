// SPDX-License-Identifier: GPL-3.0-or-later
// game/navigation/cover_map.cpp - see cover_map.h
#include "game/navigation/cover_map.h"

#include "core/log.h"
#include "core/vfs.h"
#include "game/navigation/nav_grid.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace reborn {

namespace {

constexpr uint32_t kMagic = 0x0FEDEABE;
constexpr int kCellsPerTile = 8;

int Nibble(uint16_t value, int shift) { return (value >> shift) & 0xF; }

}  // namespace

void CoverMap::Clear() {
    mCells.clear();
    mCellsX = mCellsZ = 0;
}

bool CoverMap::Load(const std::string& path, int tilesX, int tilesZ) {
    Clear();
    if (path.empty() || tilesX <= 0 || tilesZ <= 0) return false;
    std::vector<uint8_t> bytes;
    if (!GetVfs().Read(path, bytes)) {
        LogWarn("cover map %s: not found", path.c_str());
        return false;
    }
    const size_t cells = (size_t)tilesX * tilesZ * kCellsPerTile * kCellsPerTile;
    uint32_t magic = 0;
    if (bytes.size() >= 4) std::memcpy(&magic, bytes.data(), 4);
    if (bytes.size() != 8 + cells * 2 || magic != kMagic) {   // the original's checks (0x51e380)
        LogWarn("cover map %s: does not fit the map (%zu bytes)", path.c_str(), bytes.size());
        return false;
    }
    mCellsX = tilesX * kCellsPerTile;
    mCellsZ = tilesZ * kCellsPerTile;
    mCells.assign((size_t)mCellsX * mCellsZ, 0);
    const uint8_t* p = bytes.data() + 8;
    size_t covering = 0;
    for (int tz = 0; tz < tilesZ; ++tz)
        for (int tx = 0; tx < tilesX; ++tx)
            for (int j = 0; j < kCellsPerTile; ++j)
                for (int i = 0; i < kCellsPerTile; ++i, p += 2) {
                    const uint16_t v = (uint16_t)(p[0] | (p[1] << 8));
                    mCells[(size_t)(tz * kCellsPerTile + j) * mCellsX + tx * kCellsPerTile + i] = v;
                    if (v) ++covering;
                }
    LogInfo("cover map %s: %zu of %zu cells give cover", path.c_str(), covering, mCells.size());
    return true;
}

uint16_t CoverMap::Cell(int cellX, int cellZ) const {
    if (cellX < 0 || cellZ < 0 || cellX >= mCellsX || cellZ >= mCellsZ) return 0;
    return mCells[(size_t)cellZ * mCellsX + cellX];
}

float CoverMap::CoverAgainst(const Vec3& at, const Vec3& from) const {
    const uint16_t v = Cell(NavGrid::CellOf(at.x), NavGrid::CellOf(at.z));
    if (!v) return 0;
    // 0x51e2c0: the angle runs from +x through -z, -x and +z
    float angle = std::atan2(from.z - at.z, from.x - at.x);
    if (angle < 0) angle += 2 * kPi;
    angle = 2 * kPi - angle;
    // the side values at 0, 90, 180 and 270 degrees, interpolated between (0x51f450)
    const int side[5] = {Nibble(v, 4), Nibble(v, 0), Nibble(v, 12), Nibble(v, 8), Nibble(v, 4)};
    const float quarter = kPi / 2;
    const int q = std::clamp((int)(angle / quarter), 0, 3);
    const float t = (angle - q * quarter) / quarter;
    return side[q] + (side[q + 1] - side[q]) * t;
}

int CoverMap::Score(int cellX, int cellZ, const std::vector<Vec3>& threats) const {
    const Vec3 at((cellX + 0.5f) * NavGrid::kCellSize, 0, (cellZ + 0.5f) * NavGrid::kCellSize);
    int sum = 0, count = 0;
    for (const Vec3& threat : threats) {
        if (DistanceXZ(at, threat) <= kTooClose) {
            count += 3;   // right next to an enemy: no cover counts
            continue;
        }
        sum += (int)CoverAgainst(at, threat);
        ++count;
    }
    return count ? sum / count : 0;
}

bool CoverMap::FindCover(const Vec3& from, const std::vector<Vec3>& threats, const NavGrid& nav, Vec3& spot,
                         float radius, int maxScore) const {
    if (!Loaded() || threats.empty()) return false;
    const int cx = NavGrid::CellOf(from.x), cz = NavGrid::CellOf(from.z);
    const int reach = (int)std::ceil(radius / NavGrid::kCellSize);
    int bestScore = 0;
    float bestDistance = 0;
    bool found = false;
    for (int z = cz - reach; z <= cz + reach; ++z)
        for (int x = cx - reach; x <= cx + reach; ++x) {
            if (!Cell(x, z) || !nav.Walkable(x, z)) continue;
            const Vec3 at((x + 0.5f) * NavGrid::kCellSize, from.y, (z + 0.5f) * NavGrid::kCellSize);
            const float distance = DistanceXZ(at, from);
            if (distance > radius) continue;
            int score = Score(x, z, threats);
            if (score > maxScore) score = 0;
            if (score <= 0 || score < bestScore || (score == bestScore && distance >= bestDistance)) continue;
            bestScore = score;
            bestDistance = distance;
            spot = at;
            found = true;
        }
    return found;
}

}  // namespace reborn

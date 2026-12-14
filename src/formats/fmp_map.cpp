// SPDX-License-Identifier: GPL-3.0-or-later
// formats/fmp_map.cpp - see fmp_map.h and docs/formats.md ("FMP tile map")
#include "formats/fmp_map.h"

#include <cstring>

#include "formats/binary_reader.h"

namespace reborn {

namespace {
constexpr int32_t kMaxMapSide = 1024;
constexpr int32_t kMaxHelpersPerTile = 4096;
constexpr int32_t kMaxObjectsPerTile = 64;
}  // namespace

bool FmpMap::Parse(const uint8_t* data, size_t size, std::string* error) {
    BinaryReader r(data, size);
    if (r.LengthPrefixed() != "FWMP") {
        if (error) *error = "not an FWMP tile map";
        return false;
    }
    editorIniPath = r.LengthPrefixed();
    height = r.I32();   // note: rows come first in the file
    width = r.I32();
    if (!r.ok || width <= 0 || height <= 0 || width > kMaxMapSide || height > kMaxMapSide) {
        if (error) *error = "bad map size";
        return false;
    }

    tiles.resize((size_t)width * height);
    for (auto& t : tiles) t.cls = (FmpTileClass)r.I32();

    for (auto& t : tiles) {
        // --- part shared by all tiles
        t.tx = r.I32();
        t.ty = r.I32();
        t.rotation = r.I32();
        t.x = r.F32();
        t.z = r.F32();
        t.height = r.F32();
        t.ownerX = r.I32();
        t.ownerY = r.I32();
        const int32_t helperCount = r.I32();
        if (helperCount < 0 || helperCount > kMaxHelpersPerTile) { r.ok = false; break; }
        t.helpers.resize((size_t)helperCount);
        for (auto& h : t.helpers) { h.a = r.I32(); h.b = r.I32(); h.c = r.I32(); }
        t.extra = r.I32();

        // The stored centre is editor data; the game recomputes it from the grid position.
        t.x = t.tx * kTileSize + kTileSize * 0.5f;
        t.z = t.ty * kTileSize + kTileSize * 0.5f;

        if (t.IsBuilding()) {
            for (auto& v : t.editorParams) v = r.I32();
            t.topOffset = r.F32();
            t.buildingId = r.I32();
            t.top.wall = r.I32();
            t.top.floors = r.I32();
            t.top.roof = r.I32();
            t.top.windows = r.I32();
            t.top.fireStairs = r.I32();
            t.top.fireStairCount = r.I32();
            t.top.facadeVariant = r.I32();
            const int32_t attachmentCount = r.I32();
            if (attachmentCount < 0 || attachmentCount > kMaxObjectsPerTile) { r.ok = false; break; }
            t.attachments.resize((size_t)attachmentCount);
            for (auto& a : t.attachments) {
                a.id = r.I32();
                for (float& f : a.editorParams) f = r.F32();
                for (float& f : a.matrix) f = r.F32();
            }
            for (auto& v : t.trailer) v = r.U16();
        } else {
            const int32_t objectCount = r.I32();
            if (objectCount < 0 || objectCount > kMaxObjectsPerTile) { r.ok = false; break; }
            t.objects.resize((size_t)objectCount);
            for (auto& o : t.objects) {
                o.id = r.I32();
                o.dx = r.F32();
                o.dz = r.F32();
                o.rotation = r.F32();
            }
        }
        if (!r.ok) break;
    }
    if (!r.ok) {
        if (error) *error = "truncated tile map";
        return false;
    }
    helperData.assign(r.p, r.end);
    return true;
}

std::vector<FmpMapPoint> FmpMap::MapPoints(const std::string& layerName) const {
    if (const auto set = pointLayers.find(layerName); set != pointLayers.end()) return set->second;
    std::vector<FmpMapPoint> points;
    const std::vector<uint8_t>& d = helperData;
    auto u32 = [&](size_t at) {
        return (uint32_t)d[at] | (uint32_t)d[at + 1] << 8 | (uint32_t)d[at + 2] << 16 | (uint32_t)d[at + 3] << 24;
    };
    auto f32 = [&](size_t at) {
        const uint32_t bits = u32(at);
        float v;
        std::memcpy(&v, &bits, 4);
        return v;
    };
    const size_t n = layerName.size();
    for (size_t at = 4; at + n + 12 <= d.size(); ++at) {
        if (std::memcmp(&d[at], layerName.data(), n) != 0 || u32(at - 4) != n) continue;
        size_t p = at + n;
        if (u32(p) != 1 || u32(p + 4) != 0) continue;
        const uint32_t count = u32(p + 8);
        p += 12;
        if (count > 100000 || p + (size_t)count * 24 > d.size()) continue;
        for (uint32_t i = 0; i < count; ++i, p += 24) points.push_back({f32(p), f32(p + 4), f32(p + 8), f32(p + 12)});
        break;
    }
    return points;
}

}  // namespace reborn

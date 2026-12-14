// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  formats/fmp_map.h - FMP tile maps ("FWMP"): the city layout of every level
// =====================================================================================================
//  A level is a grid of 5 x 5 metre tiles. Each tile is either
//    * a street tile    - ground piece plus accessories (lamps, benches ...) given as tile-object ids
//    * a building tile  - part of a building; only the building's anchor tile carries the building
//                          id, the settings for its generated upper floors (TopGenerator) and its
//                          attachments (signs, fire stairs ...)
//
//  Tile-object ids are catalogue * 1000 + section number in that catalogue's ini file; see
//  game/city/tile_catalog.h. The full byte layout is in docs/formats.md ("FMP tile map").
// =====================================================================================================
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace reborn {

/// Size of one map tile in metres.
constexpr float kTileSize = 5.f;

/// Object placed on a street tile.
struct FmpObject {
    int32_t id = -1;        // tile-object id (catalogue * 1000 + section)
    float dx = 0, dz = 0;   // offset from the tile centre, metres
    float rotation = 0;     // yaw, radians
};

/// Object attached to a building (signs, fire stairs ...).
struct FmpAttachment {
    int32_t id = -1;
    float editorParams[4] = {};   // placement values used by the editor
    float matrix[16] = {};        // world transform, column-major (translation in [12..14])
};

/// TopGenerator settings stored on a building's anchor tile (see game/economy/top_generator.h).
struct FmpTopSettings {
    int32_t wall = 0;       // top[0]: wall style
    int32_t floors = 0;     // top[1]: number of generated floors
    int32_t roof = 0;       // top[2]: roof style
    int32_t windows = 0;    // top[3]: window style
    int32_t fireStairs = 0; // top[4]: fire stairs style
    int32_t fireStairCount = 0; // top[5]: number of fire stairs (not generated yet)
    int32_t facadeVariant = -1; // top[6]: which "wall<N>" facade of the building model to show (-1 = top[0])
};

enum class FmpTileClass : int32_t { Street = 0, Building = 1 };

struct FmpTile {
    FmpTileClass cls = FmpTileClass::Street;
    int32_t tx = 0, ty = 0;               // grid position (column, row)
    int32_t rotation = 0;                 // quarter turns (building tiles)
    float x = 0, z = 0;                   // world centre of the tile, metres
    float height = 0;                     // ground height (y)
    int32_t ownerX = -1, ownerY = -1;     // building tiles: anchor tile of the building (-1 = this is it)
    struct Helper { int32_t a, b, c; };   // meaning unknown, kept for completeness
    std::vector<Helper> helpers;
    int32_t extra = 0;

    // --- street tiles
    std::vector<FmpObject> objects;

    // --- building tiles (only the anchor tile has a building)
    int32_t editorParams[4] = {};
    float topOffset = 0;                  // height where the generated upper floors start, metres
    int32_t buildingId = -1;              // section in maps/tileobjects/buildings.ini
    FmpTopSettings top;
    std::vector<FmpAttachment> attachments;
    uint16_t trailer[5] = {};             // meaning unknown

    bool IsBuilding() const { return cls == FmpTileClass::Building; }
    bool IsBuildingAnchor() const { return IsBuilding() && ownerX < 0 && buildingId >= 0; }
};

/// A point of a named helper layer ("StartingPosition", "ChiefOfPolice" ...): metres and radians.
struct FmpMapPoint {
    float x = 0, y = 0, z = 0, angle = 0;
};

struct FmpMap {
    std::string editorIniPath;   // editor-side ini the map was made with
    int32_t width = 0;           // columns (x)
    int32_t height = 0;          // rows (z)
    std::vector<FmpTile> tiles;  // row-major: index = ty * width + tx
    std::vector<uint8_t> helperData;   // trailing section (start positions etc.), kept raw for now
    /// Point layers set by code instead of the helper section (a map joined from several: game/city/city_join.h).
    std::map<std::string, std::vector<FmpMapPoint>> pointLayers;

    bool Parse(const uint8_t* data, size_t size, std::string* error = nullptr);

    /// The points of a named helper layer (Lua map.getmappoints). The layer is
    ///   u32 nameLength, name, u32 1, u32 0, u32 count, count x (f32 x, y, z, angle, ?, ?)
    /// somewhere in the helper section; empty if the map has no such layer.
    std::vector<FmpMapPoint> MapPoints(const std::string& layerName) const;

    const FmpTile* At(int tx, int ty) const {
        if (tx < 0 || ty < 0 || tx >= width || ty >= height) return nullptr;
        return &tiles[(size_t)ty * width + tx];
    }
};

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/city/tile_catalog.h - Definitions of everything a tile map can place (data/maps/tileobjects/*.ini)
// =====================================================================================================
//  Tile maps store objects as ids: catalogue * 1000 + section number in that catalogue's ini.
//
//      catalogue  file                                                    content
//      1          topgenerator/misc.ini                                   wall accessories
//      2          streetaccessories_general.ini                           lamps, benches, hydrants ...
//      3          <StreetAccessoriesArea> named by the level ini          district specific accessories
//      4          water.ini                                               water tiles
//      5          ground_general.ini                                      roads, pavements ...
//      6          <GroundArea> named by the level ini                     district specific ground
//
//  Buildings (buildings.ini) and the TopGenerator parts (walls, roofs, windows, fire stairs) have
//  their own id spaces. Since all of this is plain ini read through the VFS, a mod can add or change
//  any object without code.
// =====================================================================================================
#pragma once

#include <map>
#include <string>

namespace reborn {

/// Movement cost of a ground tile (key "Cost").
enum class GroundCost : int {
    Blocked = -2,
    Water = -1,
    Pavement = 1,      // and grass
    Crossing = 2,      // crossings and parking: walkable and drivable
    Road = 4,
};

struct TileObjectDef {
    std::string type = "default";   // default, street, alpha, additive, dropshadow, water, shop, tree ...
    std::string name;               // display name (buildings.ini Name)
    std::string model;              // virtual path of the .mmo
    int mirror = 0;
    int cost = (int)GroundCost::Blocked;

    // --- buildings.ini
    int shopSizeX = 2, shopSizeY = 2;   // footprint in tiles
    int shopShape = 0;                  // 0 rectangle, 1 right corner (L shape), 2 left corner
    int specialBack = 0;
    int defaultWallId = -1, defaultRoofId = -1;
    float topOffset = 3.f;              // metres: where generated floors start

    // --- topgenerator/walls.ini
    float wallHeight = 3.f;             // metres per generated floor
    int windowsId = -1, roofId = -1, fireStairId = -1;
};

class TileCatalog {
public:
    /// The two area catalogues are named by the level ini ([TileObjects] GroundArea / StreetAccessoriesArea).
    bool Load(const std::string& groundAreaIni, const std::string& accessoriesAreaIni);

    /// Object by tile-map id (catalogue * 1000 + section). Null if unknown.
    const TileObjectDef* Object(int tileObjectId) const;
    const TileObjectDef* Building(int id) const { return Find(mBuildings, id); }
    const TileObjectDef* TopWall(int id) const { return Find(mWalls, id); }
    const TileObjectDef* Roof(int id) const { return Find(mRoofs, id); }
    const TileObjectDef* Windows(int id) const { return Find(mWindows, id); }
    const TileObjectDef* FireStairs(int id) const { return Find(mFireStairs, id); }

    /// Catalogue number of a tile-map id.
    static int CatalogueOf(int tileObjectId) { return tileObjectId / 1000; }
    /// Ground catalogues (4 water, 5 general ground, 6 area ground) define the tile's surface.
    static bool IsGroundCatalogue(int catalogue) { return catalogue >= 4 && catalogue <= 6; }

private:
    using Table = std::map<int, TileObjectDef>;
    static constexpr int kCatalogueCount = 7;   // index 0 unused

    static const TileObjectDef* Find(const Table& table, int id);
    static void LoadTable(const std::string& iniPath, Table& out);

    Table mCatalogues[kCatalogueCount];
    Table mBuildings, mWalls, mRoofs, mWindows, mFireStairs;
};

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/economy/top_generator.h - Upper floors and roofs of buildings, following the original TopGenerator
// =====================================================================================================
//  The building models only contain the ground floor. The game stacks generated floors on top, built
//  from wall segments (topgenerator/walls.ini), window drapes (windows.ini) and a roof (roofs.ini).
//  The rules were recovered from gangland.exe; see docs/formats.md ("TopGenerator").
//
//      footprint   ShopSize w x h tiles, ShopShape 0 rectangle / 1 right corner / 2 left corner
//      settings    the anchor tile's top[]: wall style, floors (max 5), roof style, window style;
//                  all -1 = the building's DefaultWallId / DefaultRoofId
//      floors      every floor adds one wall segment per side ("<n>" = n tiles wide; the back side
//                  uses "<n>nowindow"); L-shaped buildings add a "corner" piece
//      windows     front and side segments get a drape per tile: layer "<1-4>d" by day, "<1-4>n" at night
//      roof        layer "<a>x<b>[left|right]corner" at floors * HeightOfWall, turned 90 degrees when w > h
// =====================================================================================================
#pragma once

#include "formats/fmp_map.h"
#include "game/city/level.h"
#include "game/city/tile_catalog.h"

#include <vector>

namespace reborn {

struct BuildingPlacement {
    const FmpTile& anchor;
    const TileObjectDef& building;
    Vec3 centre;     // centre of the footprint, ground height
    float yaw;       // radians
};

/// Appends the generated wall segments, window drapes and roof of one building.
void GenerateTops(const BuildingPlacement& placement, const TileCatalog& catalog, std::vector<LevelObject>& out);

}  // namespace reborn

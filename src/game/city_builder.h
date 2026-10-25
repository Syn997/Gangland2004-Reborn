// =====================================================================================================
//  game/city_builder.h - Turns a tile map into placed objects
// =====================================================================================================
//  * street tiles   every object on the tile, at tile centre + offset, rotated by its yaw
//  * buildings      one model per building, centred on its footprint and turned in quarter steps,
//                   plus its attachments (stored with a full matrix) and the generated upper floors
//                   and roof (game/top_generator.h)
//
//  The object's Type in the catalogue decides blending: alpha/dropshadow/water are alpha blended,
//  additive objects (light cones) are additive and only shown at night.
// =====================================================================================================
#pragma once

#include "formats/fmp_map.h"
#include "game/level.h"
#include "game/tile_catalog.h"

#include <vector>

namespace reborn {

std::vector<LevelObject> BuildCity(const FmpMap& map, const TileCatalog& catalog);

/// Applies a catalogue Type to an object's blend mode and visibility.
void ApplyObjectType(const TileObjectDef& def, StaticObject& object);

}  // namespace reborn

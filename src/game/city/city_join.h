// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/city/city_join.h - The joined city: several districts of the original laid side by side (milestone U.7)
// =====================================================================================================
//  The original has no map of the whole city: each district has its own tile map (data/maps/<district>/base.fmp,
//  played whole by the "Entire Area" skirmish maps). A Reborn level ini with a [City] section names the districts'
//  level inis, and Level::Load joins their tile maps in memory - no game file is changed or copied:
//
//      [City]
//      District1 = data/maps/multiplayer/little_italy/little_italy_04.ini      west ...
//      District2 = data/maps/multiplayer/docks/docks_04.ini
//      District3 = data/maps/multiplayer/poor/poor_03.ini                      ... east
//      Avenue         = 2                    tiles of street between two districts
//      AvenueDistrict = 2                    whose street pieces the avenues are laid from
//      RoadModels     = asphalt, cobblestone a ground model with one of these in its name is a street
//      AvenueModels   = asphalt              ... and may be copied into an avenue
//
//  How the maps are joined:
//    * The districts stand in a row, west to east, centred north to south; the strips above and below a shorter
//      district are park grass (ground_general.ini, shared by all districts).
//    * Every tile keeps its ground, accessories, building and attachments. The two area catalogues (the district's
//      own ground and street accessories) are renumbered per district (game/city/tile_catalog.h), so each district
//      keeps its look.
//    * The red crosses (the border of a chapter's playable part, docs/formats.md) are left out: the whole of every
//      district is in the game.
//    * Between two districts runs an avenue. Its pieces are not drawn by Reborn: for every avenue tile the joiner
//      looks in the avenue district's own map for a street tile whose eight neighbours are street / no street in the
//      same pattern, and copies its ground pieces (so a junction where a district's street meets the avenue is one of
//      that district's junctions). The streets that run off a district's edge meet the avenue this way.
//    * The helper layers the game uses (StartingPosition, ChiefOfPolice, NewspaperboyPositions) are moved along.
//
//  The built-in level (kCityLevel) joins Little Italy, the Docks and the Suburbs - one city in the story. A mod can
//  ship its own file with the same path, or other joined levels.
// =====================================================================================================
#pragma once

#include "core/ini_file.h"
#include "formats/fmp_map.h"
#include "game/city/tile_catalog.h"

#include <string>
#include <vector>

namespace reborn {

/// The level ini of the built-in joined city.
inline constexpr const char* kCityLevel = "data/maps/reborn/city.ini";

/// A district of a level: its name ([Lobby] Area) and its tiles in the level's map.
struct LevelDistrict {
    std::string name, level;
    int tileX = 0, tileY = 0, tilesX = 0, tilesY = 0;

    bool Contains(float x, float z) const {
        return x >= tileX * kTileSize && z >= tileY * kTileSize && x < (tileX + tilesX) * kTileSize &&
               z < (tileY + tilesY) * kTileSize;
    }
};

/// True if the level ini joins districts ([City] District1).
bool IsJoinedCity(const IniFile& levelIni);

/// Joins the districts of `levelIni` ([City]) into `map`, loads `catalog` with every district's area catalogues and
/// lists the districts. False (and a line in the log) when a district's files are missing.
bool JoinCity(const IniFile& levelIni, FmpMap& map, TileCatalog& catalog, std::vector<LevelDistrict>& districts);

/// Puts Reborn's built-in level inis into the file system (after the game is mounted).
void RegisterRebornLevels();

}  // namespace reborn

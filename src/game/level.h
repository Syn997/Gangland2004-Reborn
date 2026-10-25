// =====================================================================================================
//  game/level.h - A level of the original game, loaded from its level ini and tile map
// =====================================================================================================
//  A level ini (e.g. data/maps/conquest/little_italy/con1/little_italy.ini) names everything:
//      [Maps]        TileMap = ....fmp
//      [TileObjects] GroundArea / StreetAccessoriesArea = district catalogues
//      [Environment] StartHour, DaylightValues, PoorPercentage
//      [Sound]       DayMusic / NightMusic
//      [Lobby]       Area, Name, Image          (menus)
//      [Startup]     SplashImage, SplashHeadline, SplashText, SplashMusic   (loading screen)
//
//  Load() parses all of that and lets the CityBuilder turn the tile map into placed objects.
// =====================================================================================================
#pragma once

#include "core/ini_file.h"
#include "formats/fmp_map.h"
#include "game/daylight_curve.h"
#include "game/tile_catalog.h"
#include "render/scene_types.h"

#include <string>
#include <vector>

namespace reborn {

/// What a placed object is; gameplay systems use it (e.g. accessories block walking).
enum class LevelObjectKind { Ground, Accessory, Building, BuildingTop };

struct LevelObject {
    LevelObjectKind kind = LevelObjectKind::Accessory;
    StaticObject render;
};

/// One building of the city (its id is the index in Level::Buildings()).
struct LevelBuilding {
    int id = -1;
    std::string name;                  // buildings.ini Name, e.g. "Restaurant"
    std::string model;
    Vec3 centre;                       // footprint centre, ground height
    float yaw = 0;                     // radians, quarter turns
    int tilesX = 0, tilesZ = 0;        // footprint size in tiles (world axes)
    Mat4 world = Mat4::Identity();     // model -> world
};

class Level {
public:
    bool Load(const std::string& levelIniPath);

    const std::string& Path() const { return mPath; }
    const std::string& Name() const { return mName; }
    const IniFile& Info() const { return mIni; }
    const FmpMap& Map() const { return mMap; }
    const TileCatalog& Catalog() const { return mCatalog; }
    const std::vector<LevelObject>& Objects() const { return mObjects; }
    const std::vector<LevelBuilding>& Buildings() const { return mBuildings; }
    /// A walkable spot 1.5 m in front of a building's door ("door closed" layer, else the "path"
    /// walkway, else the front wall's centre). False for an unknown id.
    bool BuildingEntrance(int buildingId, Vec3& outside) const;
    /// The objects in the form the renderer takes.
    std::vector<StaticObject> RenderObjects() const;

    float StartHour() const { return mStartHour; }
    Vec3 DaylightAt(float hour) const { return mDaylight.At(hour); }
    std::string Music(bool night) const { return night ? mNightMusic : mDayMusic; }

    float WidthMetres() const { return mMap.width * kTileSize; }
    float DepthMetres() const { return mMap.height * kTileSize; }

private:
    std::string mPath, mName, mDayMusic, mNightMusic;
    IniFile mIni;
    FmpMap mMap;
    TileCatalog mCatalog;
    DaylightCurve mDaylight;
    std::vector<LevelObject> mObjects;
    std::vector<LevelBuilding> mBuildings;
    float mStartHour = 12.f;
};

/// Every level of the game: maps/singleplayer.ini and maps/multiplayer.ini, plus custom/*/map.ini.
std::vector<std::string> ListLevels();

}  // namespace reborn

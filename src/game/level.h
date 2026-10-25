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

class Level {
public:
    bool Load(const std::string& levelIniPath);

    const std::string& Path() const { return mPath; }
    const std::string& Name() const { return mName; }
    const IniFile& Info() const { return mIni; }
    const FmpMap& Map() const { return mMap; }
    const TileCatalog& Catalog() const { return mCatalog; }
    const std::vector<LevelObject>& Objects() const { return mObjects; }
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
    float mStartHour = 12.f;
};

/// Every level of the game: maps/singleplayer.ini and maps/multiplayer.ini, plus custom/*/map.ini.
std::vector<std::string> ListLevels();

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/city/level.h - A level of the original game, loaded from its level ini and tile map
// =====================================================================================================
//  A level ini (e.g. data/maps/conquest/little_italy/con1/little_italy.ini) names everything:
//      [Maps]        TileMap = ....fmp
//      [TileObjects] GroundArea / StreetAccessoriesArea = district catalogues
//      [Environment] StartHour, DaylightValues, PoorPercentage
//      [Sound]       DayMusic / NightMusic / BattleMusic
//      [Lobby]       Area, Name, Image          (menus)
//      [Startup]     SplashImage, SplashHeadline, SplashText, SplashMusic   (loading screen)
//
//  Load() parses all of that and lets the CityBuilder turn the tile map into placed objects.
// =====================================================================================================
#pragma once

#include "core/ini_file.h"
#include "game/economy/business_catalog.h"
#include "formats/fmp_map.h"
#include "game/city/city_join.h"
#include "game/city/daylight_curve.h"
#include "game/city/tile_catalog.h"
#include "render/scene/scene_types.h"

#include <array>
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
    int tileId = -1;                   // buildings.ini section (businessproperties TileID...)
    Vec3 centre;                       // footprint centre, ground height
    float yaw = 0;                     // radians, quarter turns
    int tilesX = 0, tilesZ = 0;        // footprint size in tiles (world axes)
    Mat4 world = Mat4::Identity();     // model -> world
    std::string costMap;               // the original's walk data of the interior (game/city/building_cost_map.h)
    bool costMapMirror = false;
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
    /// The level's districts: one (the whole map) for a map of the original, several for a joined city
    /// (game/city/city_join.h).
    const std::vector<LevelDistrict>& Districts() const { return mDistricts; }
    /// The district a point lies in (index into Districts()), or -1: an avenue or the grass between them.
    int DistrictAt(const Vec3& point) const;
    /// A walkable spot 1.5 m in front of a building's street door: the gap in the outline of the original's
    /// cost map (game/city/building_cost_map.h), else the "door closed" layer, else the front wall's centre.
    /// False for an unknown id.
    bool BuildingEntrance(int buildingId, Vec3& outside) const;
    /// Polish milestone: the centre of each building's "door closed" layer (world); false where it has none.
    bool DoorPoint(int buildingId, Vec3& point) const;
    /// Where somebody working in the building stands: the centre of its "operate" layer (the original's
    /// work point, e.g. the boss's place in his office), else of its "workzone". False if it has neither.
    bool BuildingWorkPoint(int buildingId, Vec3& point) const;
    /// The same for a whole business: "operate" in either part first, then "workzone".
    bool BusinessWorkPoint(int buildingId, Vec3& point, int* partWithPoint = nullptr) const;
    /// The middle of a layer's bounding box in the world (e.g. "operate": the boss's chair, "workzone": his desk).
    bool LayerBoxCentre(int buildingId, const std::string& layer, Vec3& point) const;
    /// The office chair near `near` (within kOfficeSeatReach of a building's work spot, cost bit 2 or 3): the middle of its
    /// seat in the world - the room model's upward faces 0.35 - 0.75 m above the floor within 0.9 m of the spot (the spot
    /// itself is a 0.625 m cell, 0.2 m off the seat towards the backrest) - and the yaw that faces the desk ("workzone").
    /// False when no work spot is that near.
    bool OfficeSeat(const Vec3& near, Vec3& seat, float& yaw) const;
    static constexpr float kOfficeSeatReach = 1.5f;   // metres
    static constexpr float kOfficeSeatForward = 0.15f;   // metres from the seat's middle towards the desk
    /// Milestone P.1: the building's tables - its "collision N" layers (the furniture the walk grid avoids) that are
    /// table high (tops 0.6 - 0.95 m); each as its box in the world (min x, min z, max x, max z).
    std::vector<std::array<float, 4>> Tables(int buildingId) const;
    /// The original's building coordinates (Lua building.buildingtoworld): metres from the back left
    /// corner of the whole business, y towards the front door. A "_front" model counts its "_back"
    /// partner behind it, so (5, 5) of a 2x4 safehouse is the middle of the back room (the office) and
    /// (5, 23) is 3 m in front of its door.
    bool BuildingToWorld(int buildingId, float x, float y, Vec3& out) const;
    /// The inverse (Lua building.worldtobuilding, gangland.exe 0x581200 -> 0x510d60): building coordinates of a point.
    bool WorldToBuilding(int buildingId, const Vec3& point, float& x, float& y) const;
    /// The other half of a two-part business, or -1: the [FRONT] and [BACK] parts of one businessproperties
    /// file standing back to back (a restaurant and its speak-easy), else "..._front" <-> "..._back".
    int BuildingPartner(int buildingId) const;
    /// data/text/businessproperties (which business each building is; see game/economy/business_catalog.h).
    const BusinessCatalog& Businesses() const { return mBusinesses; }
    /// True if the point lies on the building's footprint (x/z only).
    bool InsideBuilding(int buildingId, const Vec3& point, float margin = 0.f) const;
    /// The objects in the form the renderer takes.
    std::vector<StaticObject> RenderObjects() const;

    float StartHour() const { return mStartHour; }
    /// The level's light colour at this hour of game day `day` (milestone G.7: the original cycles through the
    /// file's [Daylight1..N] tables, one per game day - gangland.exe 0x4efd10).
    Vec3 DaylightAt(float hour, int day = 0) const { return mDaylight.At(hour, day); }
    std::string Music(bool night) const { return night ? mNightMusic : mDayMusic; }
    /// [Sound] BattleMusic: played while your men fight (App::UpdateMusic); empty if the level has none.
    const std::string& BattleMusic() const { return mBattleMusic; }

    float WidthMetres() const { return mMap.width * kTileSize; }
    float DepthMetres() const { return mMap.height * kTileSize; }

private:
    int FindPartner(int buildingId) const;

    std::string mPath, mName, mDayMusic, mNightMusic, mBattleMusic;
    IniFile mIni;
    FmpMap mMap;
    TileCatalog mCatalog;
    DaylightCurve mDaylight;
    std::vector<LevelObject> mObjects;
    std::vector<LevelBuilding> mBuildings;
    std::vector<LevelDistrict> mDistricts;
    std::vector<int> mPartners;
    BusinessCatalog mBusinesses;
    float mStartHour = 12.f;
};

/// Every level of the game: maps/singleplayer.ini and maps/multiplayer.ini, plus custom/*/map.ini.
std::vector<std::string> ListLevels();

}  // namespace reborn

// Gangland Reborn - a playable level built from the original level ini + tile map
#pragma once
#include "core/ini.h"
#include "core/mathx.h"
#include "formats/fmp.h"
#include "game/tileobjects.h"
#include <string>
#include <vector>

namespace gl
{

    // Something the renderer should draw: a model, which of its layers, where.
    struct LevelInstance
    {
        std::string model;               // vfs path
        std::vector<std::string> layers; // explicit layer names; empty = all visible layers
        int wallVariant = -1;            // building facade: keep only "wall<N>" (-1 = first found)
        Mat4 world = Mat4::Identity();
        enum Kind
        {
            Ground,
            Accessory,
            Building,
            BuildingTop
        } kind = Accessory;
        bool nightOnly = false, dayOnly = false;
        enum Blend
        {
            Opaque,
            Alpha,
            Additive
        } blend = Opaque; // from the tile object's Type
    };

    struct DaylightKey
    {
        float hour;
        Vec3 color;
    };

    class Level
    {
    public:
        bool Load(const std::string &levelIni);
        const std::string &Name() const { return mName; }
        const Ini &Info() const { return mIni; }
        const std::string &Path() const { return mPath; }
        const FmpMap &Map() const { return mMap; }
        const std::vector<LevelInstance> &Instances() const { return mInstances; }
        float StartHour() const { return mStartHour; }
        Vec3 DaylightAt(float hour) const;
        float CameraBorder() const { return mCameraBorder; }
        std::string Music(bool night) const { return night ? mNightMusic : mDayMusic; }

    private:
        void BuildStreetTile(const FmpTile &t);
        void BuildBuilding(const FmpTile &anchor);
        void BuildTops(const FmpTile &anchor, const TileObjectDef &b, const Vec3 &centre, float yaw, int sx, int sy);

        std::string mPath, mName, mDayMusic, mNightMusic;
        Ini mIni;
        FmpMap mMap;
        TileObjectCatalog mCatalog;
        std::vector<LevelInstance> mInstances;
        std::vector<DaylightKey> mDaylight;
        float mStartHour = 12.f, mCameraBorder = 15.f;
    };

    // Levels listed in maps/singleplayer.ini and maps/multiplayer.ini, plus Custom/*/map.ini
    std::vector<std::string> ListLevels();

} // namespace gl

// Gangland Reborn - tile-object catalogues (maps/tileobjects/*.ini)
//
// Map files store objects as a global id: catalogue * 1000 + section number.
//   1: topgenerator/misc.ini (wall accessories)   2: streetaccessories_general.ini
//   3: <StreetAccessoriesArea> from the level ini 4: water.ini
//   5: ground_general.ini                         6: <GroundArea> from the level ini
// Buildings use their own id space (buildings.ini).
#pragma once
#include "core/ini.h"
#include <map>
#include <string>

namespace gl
{

    struct TileObjectDef
    {
        std::string type;  // default, street, alpha, shop, lightpost, tree, ...
        std::string model; // vfs path of .mmo
        int mirror = 0;
        // buildings
        int shopSizeX = 2, shopSizeY = 2, shopShape = 0, specialBack = 0;
        int defaultWallId = -1, defaultRoofId = -1;
        float topOffset = 3.f;
        // top generator walls
        float wallHeight = 3.f;
        int windowsId = -1, roofId = -1, fireStairId = -1;
    };

    class TileObjectCatalog
    {
    public:
        // groundArea / accessoriesArea come from the level's [TileObjects] section
        bool Load(const std::string &groundArea, const std::string &accessoriesArea);
        const TileObjectDef *Object(int globalId) const;
        const TileObjectDef *Building(int id) const;
        const TileObjectDef *TopWall(int id) const { return Find(mWalls, id); }
        const TileObjectDef *Roof(int id) const { return Find(mRoofs, id); }
        const TileObjectDef *Windows(int id) const { return Find(mWindows, id); }
        const TileObjectDef *FireStairs(int id) const { return Find(mStairs, id); }

    private:
        using Table = std::map<int, TileObjectDef>;
        static const TileObjectDef *Find(const Table &t, int id);
        static void LoadTable(const std::string &path, Table &out);
        Table mCat[7];
        Table mBuildings, mWalls, mRoofs, mWindows, mStairs;
    };

} // namespace gl

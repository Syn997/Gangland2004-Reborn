#include "game/tileobjects.h"
#include "core/log.h"
#include <cstdlib>

namespace gl
{

    void TileObjectCatalog::LoadTable(const std::string &path, Table &out)
    {
        if (path.empty())
            return;
        Ini ini;
        if (!ini.Load(path))
        {
            LogWarn("tile object catalogue missing: %s", path.c_str());
            return;
        }
        for (auto &s : ini.Sections())
        {
            if (s.name.empty() || !(s.name[0] >= '0' && s.name[0] <= '9'))
                continue;
            int id = std::atoi(s.name.c_str());
            TileObjectDef d;
            d.type = ToLower(Ini::Get(s, "type", "default"));
            d.model = Ini::Get(s, "filename");
            d.mirror = Ini::GetInt(s, "mirror", 0);
            auto sz = SplitWS(Ini::Get(s, "shopsize", "2 2"));
            if (sz.size() >= 2)
            {
                d.shopSizeX = std::atoi(sz[0].c_str());
                d.shopSizeY = std::atoi(sz[1].c_str());
            }
            d.shopShape = Ini::GetInt(s, "shopshape", 0);
            d.specialBack = Ini::GetInt(s, "specialback", 0);
            d.defaultWallId = Ini::GetInt(s, "defaultwallid", -1);
            d.defaultRoofId = Ini::GetInt(s, "defaultroofid", -1);
            d.topOffset = Ini::GetFloat(s, "topoffset", 300.f) / 100.f;
            d.wallHeight = Ini::GetFloat(s, "heightofwall", 300.f) / 100.f;
            d.windowsId = Ini::GetInt(s, "windowsid", -1);
            d.roofId = Ini::GetInt(s, "roofid", -1);
            d.fireStairId = Ini::GetInt(s, "firestairid", -1);
            out[id] = d;
        }
    }

    bool TileObjectCatalog::Load(const std::string &groundArea, const std::string &accessoriesArea)
    {
        const std::string base = "data/maps/tileobjects/";
        LoadTable(base + "topgenerator/misc.ini", mCat[1]);
        LoadTable(base + "streetaccessories_general.ini", mCat[2]);
        LoadTable(accessoriesArea, mCat[3]);
        LoadTable(base + "water.ini", mCat[4]);
        LoadTable(base + "ground_general.ini", mCat[5]);
        LoadTable(groundArea, mCat[6]);
        LoadTable(base + "buildings.ini", mBuildings);
        LoadTable(base + "topgenerator/walls.ini", mWalls);
        LoadTable(base + "topgenerator/roofs.ini", mRoofs);
        LoadTable(base + "topgenerator/windows.ini", mWindows);
        LoadTable(base + "topgenerator/firestairs.ini", mStairs);
        size_t total = mBuildings.size();
        for (auto &c : mCat)
            total += c.size();
        LogInfo("Tile objects: %zu definitions (%zu buildings)", total, mBuildings.size());
        return !mBuildings.empty();
    }

    const TileObjectDef *TileObjectCatalog::Find(const Table &t, int id)
    {
        auto it = t.find(id);
        return it == t.end() ? nullptr : &it->second;
    }

    const TileObjectDef *TileObjectCatalog::Object(int globalId) const
    {
        if (globalId < 0)
            return nullptr;
        int cat = globalId / 1000, id = globalId % 1000;
        if (cat < 0 || cat > 6)
            return nullptr;
        return Find(mCat[cat], id);
    }

    const TileObjectDef *TileObjectCatalog::Building(int id) const { return Find(mBuildings, id); }

} // namespace gl

// SPDX-License-Identifier: GPL-3.0-or-later
// game/city/tile_catalog.cpp - see tile_catalog.h
#include "game/city/tile_catalog.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"

#include <cctype>
#include <cstdlib>

namespace reborn {

namespace {
const char* const kTileObjectDir = "data/maps/tileobjects/";
constexpr float kCentimetres = 1.f / 100.f;   // sizes in these files are in cm
}  // namespace

void TileCatalog::LoadTable(const std::string& path, Table& out) {
    if (path.empty()) return;
    IniFile ini;
    if (!ini.Load(path)) {
        LogWarn("tile object catalogue missing: %s", path.c_str());
        return;
    }
    for (const IniFile::Section& s : ini.Sections()) {
        if (s.name.empty() || !std::isdigit((unsigned char)s.name[0])) continue;   // only numbered sections
        TileObjectDef d;
        d.type = ToLower(s.Get("type", "default"));
        d.model = s.Get("filename");
        d.name = s.Get("name");
        d.mirror = s.GetInt("mirror", 0);
        d.cost = s.GetInt("cost", (int)GroundCost::Blocked);

        const std::vector<std::string> size = SplitWhitespace(s.Get("shopsize", "2 2"));
        if (size.size() >= 2) {
            d.shopSizeX = std::atoi(size[0].c_str());
            d.shopSizeY = std::atoi(size[1].c_str());
        }
        d.shopShape = s.GetInt("shopshape", 0);
        d.specialBack = s.GetInt("specialback", 0);
        d.defaultWallId = s.GetInt("defaultwallid", -1);
        d.defaultRoofId = s.GetInt("defaultroofid", -1);
        d.topOffset = s.GetFloat("topoffset", 300.f) * kCentimetres;

        d.wallHeight = s.GetFloat("heightofwall", 300.f) * kCentimetres;
        d.windowsId = s.GetInt("windowsid", -1);
        d.roofId = s.GetInt("roofid", -1);
        d.fireStairId = s.GetInt("firestairid", -1);
        out[std::atoi(s.name.c_str())] = d;
    }
}

bool TileCatalog::Load(const std::string& groundAreaIni, const std::string& accessoriesAreaIni) {
    const std::string dir = kTileObjectDir;
    LoadTable(dir + "topgenerator/misc.ini", mCatalogues[1]);
    LoadTable(dir + "streetaccessories_general.ini", mCatalogues[2]);
    LoadTable(accessoriesAreaIni, mCatalogues[3]);
    LoadTable(dir + "water.ini", mCatalogues[4]);
    LoadTable(dir + "ground_general.ini", mCatalogues[5]);
    LoadTable(groundAreaIni, mCatalogues[6]);
    LoadTable(dir + "buildings.ini", mBuildings);
    LoadTable(dir + "topgenerator/walls.ini", mWalls);
    LoadTable(dir + "topgenerator/roofs.ini", mRoofs);
    LoadTable(dir + "topgenerator/windows.ini", mWindows);
    LoadTable(dir + "topgenerator/firestairs.ini", mFireStairs);

    size_t total = mBuildings.size();
    for (const Table& t : mCatalogues) total += t.size();
    LogInfo("Tile objects: %zu definitions (%zu buildings)", total, mBuildings.size());
    return !mBuildings.empty();
}

void TileCatalog::AddArea(int district, const std::string& groundAreaIni, const std::string& accessoriesAreaIni) {
    LoadTable(accessoriesAreaIni, mAreaCatalogues[AreaCatalogue(3, district)]);
    LoadTable(groundAreaIni, mAreaCatalogues[AreaCatalogue(6, district)]);
}

const TileObjectDef* TileCatalog::Find(const Table& table, int id) {
    auto it = table.find(id);
    return it == table.end() ? nullptr : &it->second;
}

const TileObjectDef* TileCatalog::Object(int tileObjectId) const {
    if (tileObjectId < 0) return nullptr;
    const int catalogue = CatalogueOf(tileObjectId);
    if (catalogue >= kCatalogueCount) {
        const auto area = mAreaCatalogues.find(catalogue);
        return area == mAreaCatalogues.end() ? nullptr : Find(area->second, tileObjectId % 1000);
    }
    return Find(mCatalogues[catalogue], tileObjectId % 1000);
}

}  // namespace reborn

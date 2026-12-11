// SPDX-License-Identifier: GPL-3.0-or-later
// game/economy/business_catalog.cpp - see business_catalog.h
#include "game/economy/business_catalog.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"

#include <cstdlib>

namespace reborn {

namespace {

const char* const kFolder = "data/text/businessproperties/";

const char* const kKindNames[] = {"GENERAL",     "SAFEHOUSE",  "RESTAURANT", "FACTORY",       "CHURCH", "RESIDENTIAL",
                                  "ARMSDEALER", "DEMOLISHED", "POLICESTATION", "BANK", "MUSEUM", "PARKING"};

/// "(Type=GUNMAN, Cost=10000, Attraction=5)" -> key (lower case) / value pairs
std::vector<std::pair<std::string, std::string>> ParseGroup(const std::string& text) {
    std::string inner = Trim(text);
    if (!inner.empty() && inner.front() == '(') inner.erase(0, 1);
    if (!inner.empty() && inner.back() == ')') inner.pop_back();
    std::vector<std::pair<std::string, std::string>> result;
    for (const std::string& item : SplitList(inner)) {
        const size_t eq = item.find('=');
        if (eq == std::string::npos) continue;
        result.emplace_back(ToLower(Trim(item.substr(0, eq))), Trim(item.substr(eq + 1)));
    }
    return result;
}

void ReadPart(const IniFile::Section& s, BusinessPart& part) {
    part.type = ToUpper(Trim(s.Get("businesstype")));
    part.name = Trim(s.Get("name"));
    part.cost = s.GetInt("cost");
    part.tileStandard = s.GetInt("tileidstandard", -1);
    part.buildingMapFile = s.Get("buildingmapfile");
    part.tileLeftCorner = s.GetInt("tileidleftcorner", -1);
    part.tileRightCorner = s.GetInt("tileidrightcorner", -1);
    part.civilianEnter = s.GetInt("civilianenterprobability");
    part.civilianStay = s.GetInt("civilianstayprobability");
    part.baseRevenue = s.GetInt("civilianbaserevenue");
    part.maxHoodlums = s.GetInt("maxhoodlums");
    part.tableRecruitSize = s.GetInt("tablerecruitsize");
    part.liquorUsage = s.GetInt("liquorusage");
    part.npcBuilding = s.GetInt("npcbuilding") == 1;   // the original: NPCBuilding == 1
    part.storeManagerType = ToUpper(Trim(s.Get("storemanagertype")));
    part.hoodlumType = ToUpper(Trim(s.Get("hoodlumtype")));
    for (int n = 1; n <= 3; ++n) {
        const std::string value = s.Get("recruit" + std::to_string(n));
        if (value.empty()) continue;
        BusinessRecruit recruit;
        for (const auto& [key, v] : ParseGroup(value)) {
            if (key == "type") recruit.type = ToUpper(v);
            else if (key == "cost") recruit.cost = std::atoi(v.c_str());
            else if (key == "attraction") recruit.attraction = std::atoi(v.c_str());
        }
        if (!recruit.type.empty()) part.recruits.push_back(recruit);
    }
    for (const auto& [key, v] : ParseGroup(s.Get("production"))) {
        if (key == "type") part.production.type = ToUpper(v);
        else if (key == "base") part.production.base = std::atoi(v.c_str());
        else if (key == "worker") part.production.worker = std::atoi(v.c_str());
        else if (key == "civdependent") part.production.civilianDependent = std::atoi(v.c_str()) != 0;
    }
}

/// The business kind from the front's BusinessType (the original's own table is not in the data files).
BusinessKind KindOf(const BusinessPart& front) {
    const std::string& t = front.type;
    if (StartsWith(t, "SAFEHOUSE")) return BusinessKind::Safehouse;
    if (StartsWith(t, "RESTAURANT")) return BusinessKind::Restaurant;
    if (StartsWith(t, "ARMS_DEALER")) return BusinessKind::ArmsDealer;
    if (StartsWith(t, "CHURCH")) return BusinessKind::Church;
    if (StartsWith(t, "RESIDENTIAL")) return BusinessKind::Residential;
    if (StartsWith(t, "DEMOLISHED")) return BusinessKind::Demolished;
    if (StartsWith(t, "POLICESTATION")) return BusinessKind::PoliceStation;
    if (StartsWith(t, "BANK")) return BusinessKind::Bank;
    if (StartsWith(t, "MUSEUM")) return BusinessKind::Museum;
    if (StartsWith(t, "PARKING")) return BusinessKind::Parking;
    // factories make goods with workers (distillery, garage, warehouses)
    if (front.storeManagerType == "HEAVYSTOREMANAGER" || front.production.worker > 0) return BusinessKind::Factory;
    return BusinessKind::General;
}

}  // namespace

const char* BusinessKindName(BusinessKind kind) {
    const int index = (int)kind;
    return index >= 0 && index < (int)(sizeof(kKindNames) / sizeof(kKindNames[0])) ? kKindNames[index] : "GENERAL";
}

BusinessKind ParseBusinessKind(const std::string& name) {
    const std::string upper = ToUpper(Trim(name));
    for (int i = 0; i < (int)(sizeof(kKindNames) / sizeof(kKindNames[0])); ++i)
        if (upper == kKindNames[i]) return (BusinessKind)i;
    return BusinessKind::General;
}

bool BusinessCatalog::Load() {
    mDefs.clear();
    mByTile.clear();
    for (const std::string& path : GetVfs().List(kFolder)) {
        if (!EndsWith(ToLower(path), ".ini")) continue;
        IniFile ini;
        if (!ini.Load(path)) continue;
        const IniFile::Section* front = ini.Find("front");
        if (!front) continue;
        BusinessDef def;
        const size_t slash = path.find_last_of('/');
        def.file = ToLower(path.substr(slash + 1, path.size() - slash - 5));
        def.front.file = def.back.file = def.file;
        ReadPart(*front, def.front);
        def.back.front = false;
        if (const IniFile::Section* back = ini.Find("back")) ReadPart(*back, def.back);
        def.kind = KindOf(def.front);
        mDefs.push_back(std::move(def));
    }
    for (int i = 0; i < (int)mDefs.size(); ++i)
        for (const BusinessPart* part : {&mDefs[i].front, &mDefs[i].back})
            for (int tile : {part->tileStandard, part->tileLeftCorner, part->tileRightCorner})
                if (tile >= 0) mByTile.emplace(tile, std::make_pair(i, part->front));
    LogInfo("Businesses: %zu kinds (%zu building tiles)", mDefs.size(), mByTile.size());
    return !mDefs.empty();
}

const BusinessPart* BusinessCatalog::PartForTile(int tileId) const {
    const auto it = mByTile.find(tileId);
    if (it == mByTile.end()) return nullptr;
    const BusinessDef& def = mDefs[it->second.first];
    return it->second.second ? &def.front : &def.back;
}

const BusinessDef* BusinessCatalog::DefOf(const BusinessPart* part) const {
    for (const BusinessDef& def : mDefs)
        if (part == &def.front || part == &def.back) return &def;
    return nullptr;
}

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/economy/business_catalog.h - What every kind of building is worth: data/text/businessproperties/*.ini
// =====================================================================================================
//  Each file describes one business with a [FRONT] and a [BACK] part (the two halves of the building,
//  e.g. a restaurant with a speak-easy behind it). The original reads these keys (FUN_00579c70):
//
//      BusinessType       RESTAURANT_1, SPEAK_EASY_1 ...
//      Name               shown to the player
//      Cost               price to take the business over (front part)
//      TileIDStandard     the buildings.ini section of the model; TileIDLeftCorner / TileIDRightCorner
//                         are the corner variants. This is how a building of the map finds its data.
//      CivilianEnterProbability   % chance that a passing civilian walks in
//      CivilianStayProbability    % chance that a customer stays for another round
//      CivilianBaseRevenue        $ a customer spends per round (5 s), see game/economy/economy.h
//      MaxHoodlums        soldiers that can be stationed in the business      (milestone 7.3)
//      TableRecruitSize   recruits waiting at the tables at the same time      (milestone 7.3)
//      Recruit1..3        (Type=GUNMAN, Cost=10000, Attraction=5)               (milestone 7.3)
//      Production         (Type=LIQUOR, Base=2, Worker=4, CivDependent=0)       (milestone 7.3)
//      LiquorUsage        liquor the business needs                             (milestone 7.3)
//      StoreManagerType   the character working at the counter (NPCSTOREMANAGER, RECEPTIONIST ...)
//      HoodlumType        guards of the business (SECURITYGUARD)
//      NPCBuilding        1: belongs to the city (bank, church, police) and cannot be taken over
// =====================================================================================================
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

/// The original's twelve business kinds (string table at 0x690b68; Lua building.getbusinesskind).
enum class BusinessKind {
    General, Safehouse, Restaurant, Factory, Church, Residential, ArmsDealer, Demolished, PoliceStation, Bank,
    Museum, Parking
};
const char* BusinessKindName(BusinessKind kind);
/// "RESTAURANT" -> BusinessKind::Restaurant (unknown names give General).
BusinessKind ParseBusinessKind(const std::string& name);

struct BusinessRecruit {
    std::string type;      // character type
    int cost = 0;
    int attraction = 1;    // how often this recruit shows up
};

struct BusinessProduction {
    std::string type;      // LIQUOR, FOOD, ANTIQUES ...
    int base = 0, worker = 0;
    bool civilianDependent = false;
};

/// One half ([FRONT] or [BACK]) of a business file.
struct BusinessPart {
    std::string file;                  // e.g. restaurant_1 (without folder and .ini)
    bool front = true;
    std::string type, name;            // BusinessType, Name
    int cost = 0;
    int tileStandard = -1, tileLeftCorner = -1, tileRightCorner = -1;
    std::string buildingMapFile;       // BuildingMapFile: the interior's cost map (game/city/building_cost_map.h)
    int civilianEnter = 0, civilianStay = 0, baseRevenue = 0;
    int maxHoodlums = 0, tableRecruitSize = 0, liquorUsage = 0;
    bool npcBuilding = false;
    std::string storeManagerType, hoodlumType;
    std::vector<BusinessRecruit> recruits;
    BusinessProduction production;
};

/// The pair that makes one business file.
struct BusinessDef {
    std::string file;
    BusinessPart front, back;
    BusinessKind kind = BusinessKind::General;
};

class BusinessCatalog {
public:
    /// Reads every data/text/businessproperties/*.ini (through the VFS, so mods can change them).
    bool Load();
    /// The business part a buildings.ini id belongs to (any of its three tile ids), or null.
    const BusinessPart* PartForTile(int tileId) const;
    /// The file the part came from.
    const BusinessDef* DefOf(const BusinessPart* part) const;
    /// True if the tile id is one of the part's three (several businesses share a back, e.g. SPEAK_EASY_1).
    static bool HasTile(const BusinessPart& part, int tileId) {
        return tileId >= 0 && (tileId == part.tileStandard || tileId == part.tileLeftCorner || tileId == part.tileRightCorner);
    }
    const std::vector<BusinessDef>& Defs() const { return mDefs; }

private:
    std::vector<BusinessDef> mDefs;
    std::unordered_map<int, std::pair<int, bool>> mByTile;   // tile id -> (def index, front)
};

}  // namespace reborn

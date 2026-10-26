// =====================================================================================================
//  game/family.h - The player's family and which of the original's systems a scenario switches on
// =====================================================================================================
//  In Gangland every player is a family: a boss, capos who lead the soldiers, a safehouse, money and
//  ammunition stocks. In the first campaign chapter the family boss is Vincenzo (an NPC boss working
//  in his office); the player's hero is one of his capos. The original's map setup
//  (maps/conquest/little_italy/con1/_mapsetup.lua) gives a new family:
//
//      family.addmoney(player, 1000)          ->  Money = 1000
//      family.addammo(player, 0..5, ...)      ->  Ammo  = 100, 25, 0, 40, 0, 0
//      family.setbossmode(player, "ALL")      ->  the player's family has a boss; AI rivals use "NOBOSS"
//
//  A scenario decides which systems run ([Features], all off by default except where noted):
//
//      [Features]
//      Family     = 1       money, ammunition, leader bar and resource bar (this stage)
//      Economy    = 0       businesses, income                 (milestone 7.2)
//      Recruiting = 0       hiring at business tables, weapons (milestone 7.3)
//      Phone      = 0       the boss's telephone, side jobs     (milestone 7.4)
//      Dynasty    = 0       spouse, children                    (milestone 7.5)
//
//      [Family]
//      Money      = 1000    start money (default: the original's 1000)
//      Ammo       = 100,25,0,40,0,0
//      BossMode   = ALL     NOBOSS | ALL | PARTIAL | WAR (see BossMode)
// =====================================================================================================
#pragma once

#include <array>
#include <string>
#include <vector>

namespace reborn {

class IniFile;
class SaveWriter;

struct GameFeatures {
    bool family = false;
    bool economy = false;
    bool recruiting = false;
    bool phone = false;
    bool dynasty = false;

    static GameFeatures FromScenario(const IniFile& scenario);
    bool Any() const { return family || economy || recruiting || phone || dynasty; }
};

/// Who runs the family (gangland.exe Family+0x194; Lua setbossmode / getbossmode; the numbers are the original's).
/// It decides how much of the business income reaches the family (FUN_004f3ed0, Family::Share):
enum class BossMode {
    NoBoss = 0,    // the family has no boss above the player: you are the boss - all of the income
    All = 1,       // an NPC boss (Vincenzo) runs everything - the income goes to him
    Partial = 2,   // the boss lets you run a part (capo soto, chapter 4) - half of the income
    War = 3,       // you used force against your own boss's family - nothing
};
BossMode ParseBossMode(const std::string& name);   // "NOBOSS", "all" ... (unknown: All)
const char* BossModeName(BossMode mode);           // "NOBOSS", "ALL", "PARTIAL", "WAR"

struct Family {
    static constexpr int kAmmoTypes = 6;
    static constexpr int kMedikitPool = 3;   // ammo[3]: medikits (medickit.ini AmmoPool = 3)

    std::string name = "Family";
    int money = 0;
    std::array<int, kAmmoTypes> ammo{};
    BossMode bossMode = BossMode::All;
    /// The part of collected business income the family keeps under its boss mode (rewards from the
    /// scripts are paid in full - the original passes them with its "force" flag).
    int Share(int income) const {
        return bossMode == BossMode::NoBoss ? income : bossMode == BossMode::Partial ? income * 50 / 100 : 0;
    }
    int bossId = 0;               // agent id of the boss (an NPC boss such as Vincenzo, or 0)
    bool bossIsNpc = false;       // the boss is controlled by the game, not by the player
    std::vector<int> safehouses;  // building ids

    /// The original's starting family, then the scenario's [Family] section on top.
    void InitFromScenario(const IniFile& scenario);
    void Write(SaveWriter& out) const;
    void Read(const IniFile& save);
};

}  // namespace reborn

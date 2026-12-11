// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/families/family.h - The player's family and which of the original's systems a scenario switches on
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
//      Dynasty    = 0       wife and children (game/families/dynasty.h, milestone 7.5)
//
//      [Family]
//      Money      = 1000    start money (default: the original's 1000)
//      Ammo       = 100,25,0,40,0,0
//      BossMode   = ALL     NOBOSS | ALL | PARTIAL | WAR (see BossMode)
// =====================================================================================================
#pragma once

#include <array>
#include <deque>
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

/// One family (milestone 9.2: the only place a family's data lives - the HUD, the economy, the Dynasty and the
/// original scripts' ScriptFamily view all read this object; see FamilySystem below).
struct Family {
    static constexpr int kAmmoTypes = 6;
    static constexpr int kMedikitPool = 3;   // ammo[3]: medikits (medickit.ini AmmoPool = 3)

    int id = 0;                   // 0 = the human player's family, 1.. = rivals
    bool ai = false;              // run by the game
    // milestone 10: the player slot of a skirmish (gangland.exe World+0x3c, 0x20 bytes per player; Lua
    // family.getplayerinfo 0x586720): the capo's character type, the computer's level (0x56d310: 0 / 1 weak,
    // 2 non-expansive, 3 normal, 4 hard) and the colour index
    std::string capoType;         // MARIO, SONNY, ROMANO, ANGELO ... ("" in the campaign: its scripts decide)
    int aiLevel = 3;
    int color = 0;
    std::string name = "Family";
    int money = 0;
    std::array<int, kAmmoTypes> ammo{};
    /// Milestone Q.10: the bullets the family's guns fire (Family+0x148, family command 0x28; the X key):
    /// 0 normal, 1 dum-dum, 2 explosive.
    int bulletPool = 0;
    std::array<int, 10> goods{};  // the stock of goods by the original's type number (game/economy/goods.h; 1..9 used)
    BossMode bossMode = BossMode::All;
    /// The part of collected business income the family keeps under its boss mode (rewards from the
    /// scripts are paid in full - the original passes them with its "force" flag).
    int Share(int income) const {
        return bossMode == BossMode::NoBoss ? income : bossMode == BossMode::Partial ? income * 50 / 100 : 0;
    }
    int bossId = 0;               // agent id of the boss (an NPC boss such as Vincenzo, or 0)
    bool bossIsNpc = false;       // the boss is controlled by the game, not by the player
    std::vector<int> safehouses;  // building ids
    int capo = 0;                 // agent id of the capo, the leader in the field (the player's hero)
    std::array<int, 5> caposottos{};   // agent ids of the leaders under the capo, 0 = free (game/families/leaders.h)
    std::vector<int> members;     // agent ids: soldiers, workers, the household
    std::vector<int> group;       // the members the leaders command (family.addmember; the player: his gang)
    int spouse = 0;               // agent id of the capo's wife (the Dynasty)
    int kills = 0;                // enemies the family killed

    /// The original's starting family, then the scenario's [Family] section on top.
    void InitFromScenario(const IniFile& scenario);
    void Write(SaveWriter& out) const;
    void Read(const IniFile& save);
};

/// All families of a game. Family 0 (the player's) always exists; the others are added by the scenario or the
/// original scripts. Families keep their address (std::deque) - views hold pointers to them.
class FamilySystem {
public:
    FamilySystem() { mFamilies.emplace_back(); }
    Family& Player() { return mFamilies.front(); }
    const Family& Player() const { return mFamilies.front(); }
    /// The family with this id, null if there is none.
    Family* Find(int id);
    /// The family with this id, added when it does not exist yet (ai = true for ids above 0).
    Family& Ensure(int id);
    std::deque<Family>& All() { return mFamilies; }
    const std::deque<Family>& All() const { return mFamilies; }

private:
    std::deque<Family> mFamilies;
};

}  // namespace reborn

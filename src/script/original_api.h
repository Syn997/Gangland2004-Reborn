// =====================================================================================================
//  script/original_api.h - The original engine's Lua API, implemented on Reborn's engine
// =====================================================================================================
//  The original scripts (script/original_runtime.h) call functions in the tables
//      mm, fw, mission, family, character, charactercmd, building, buildingcmd, util, map, world, sound, ui
//  This file implements them with Reborn's world, level and economy. Characters are Reborn unit ids,
//  buildings are building ids (the front part of a business), families are numbers (0 = the human
//  player, 1.. = AI families). Lists returned to Lua start at index 0, like the original's.
//
//  The game mode that runs original scripts implements OriginalHost (world access and the things the
//  player sees: messages, the boss's dialogs, the mission description, splash screens ...).
// =====================================================================================================
#pragma once

#include "core/random.h"

#include <array>
#include <deque>
#include <set>
#include <string>
#include <vector>

struct lua_State;

namespace reborn {

class Economy;
class Level;
class OriginalRuntime;
class World;

/// A family as the original scripts see it.
struct ScriptFamily {
    int id = 0;
    std::string name;
    bool ai = false;
    int capo = 0;                      // unit id of the family's capo (the leader in the field)
    int boss = 0;                      // unit id of the boss (0: none)
    bool npcBossControlled = false;    // the boss is run by the game (Vincenzo in chapter 1)
    std::string bossMode = "ALL";      // NOBOSS | ALL | PARTIAL | WAR (getbossmode answers in lower case)
    int* money = nullptr;              // where the family's money lives (the player's: the game mode's Family)
    std::array<int, 6>* ammo = nullptr;
    int ownMoney = 0;
    std::array<int, 6> ownAmmo{};
    int kills = 0;
    int spouse = 0;
    std::vector<int> members;          // unit ids (soldiers, workers, the household ...)
    std::deque<std::string> events;    // mission events for the boss's job scripts ("StartMission" ...)
    std::string description;           // mission.setdescription: the current job's short text
    bool lost = false, won = false;
    // A job that was running when the game was saved starts again after loading and pays its rewards again.
    // jobPaid counts what the scripts gave this family during the current job (saved with the game);
    // after loading it becomes replayCredit, which the repeated payments use up instead of paying twice.
    int jobPaid = 0, replayCredit = 0;
    bool hadSafehouse = false;          // the family has owned a safehouse (the rule only applies then)
    float safehouseLostAt = -1;         // game seconds when its last safehouse was lost (-1: has one)
    std::array<int, 6> jobAmmoPaid{}, replayAmmoCredit{};

    int& Money() { return money ? *money : ownMoney; }
    std::array<int, 6>& Ammo() { return ammo ? *ammo : ownAmmo; }
};

class OriginalHost {
public:
    virtual ~OriginalHost() = default;

    virtual World& HostWorld() = 0;
    virtual const Level& HostLevel() = 0;
    virtual Economy* HostEconomy() = 0;
    virtual float HostTime() const = 0;                         // game seconds
    virtual std::vector<ScriptFamily>& HostFamilies() = 0;

    // --- what the player sees
    virtual void HostMessage(int family, const std::string& text) = 0;
    /// The boss talks (on the phone). withOk: the job offer ("I'm on it!" answers StartMission).
    virtual void HostBossDialog(int family, const std::string& text, bool withOk) = 0;
    virtual void HostDescription(int family, const std::string& text) = 0;
    virtual void HostSplash(const std::string& image, const std::string& text, const std::string& music,
                            const std::string& headline) = 0;
    virtual void HostSound(const std::string& path) = 0;
    virtual void HostAutosave(const std::string& title) = 0;
    virtual void HostBuildingMarker(int family, int building, bool on) = 0;
    virtual void HostContract(int unit, bool on) = 0;
    /// The chapter is over for the human player (reason: family.lose's text, may be empty).
    virtual void HostLevelEnd(bool won, const std::string& reason) = 0;
    /// A job script asked for another script to run (fw.startscript).
    virtual void HostStartScript(const std::string& path, int family, const std::vector<std::string>& args) = 0;
    /// ui.selectcharacter: the unit joins the player's selection.
    virtual void HostSelect(int unit) = 0;
    /// ui.addbluealert: a short blue ping on the map at (x, y).
    virtual void HostAlert(float x, float y) = 0;
    /// ui.lookat: the camera moves to (x, y).
    virtual void HostLookAt(float x, float y) = 0;
    /// ui.showminimap
    virtual void HostShowMinimap(bool on) = 0;
    /// ui.startvisualtimer / stopvisualtimer: the HUD clock (milliseconds; countUp: a stopwatch).
    virtual void HostTimer(bool on, float milliseconds, bool countUp) = 0;
    /// The job script ended (mission.endscript): the boss can give the next job.
    virtual void HostJobEnded(int family) = 0;
    /// family.setspouse / getspouse / getcapochildren: the Dynasty (game/dynasty.h). The defaults keep
    /// the spouse in ScriptFamily::spouse (married) and know no children.
    virtual void HostSetSpouse(int family, int unit) { (void)family; (void)unit; }
    virtual int HostGetSpouse(int family, bool& married) { (void)family; married = false; return 0; }
    virtual std::vector<int> HostCapoChildren(int family) { (void)family; return {}; }
};

class OriginalApi {
public:
    explicit OriginalApi(OriginalHost& host) : mHost(host) {}
    /// Installs the engine tables in a script's Lua state.
    void Register(lua_State* L, OriginalRuntime& runtime);
    OriginalHost& Host() { return mHost; }

    /// The original's building type name of a business ("ARMSDEALER_1", "RESTAURANT_1" ...).
    static std::string BuildingTypeName(const std::string& businessType);

    // state the scripts keep in the engine (one game; the host saves it)
    std::set<std::string> worldStateTags;   // fw.definewstag ("CON1_REWARD_GIVEN" ...)
    std::set<int> contracts;                // charactercmd.setcontract: units marked for a hit
    int currentFamily = 0;                  // the family the last family.* call named
    // World::UpdateWinningCriteria's switches (world+0xE4 / +0xE5, both on after World::Init)
    bool checkOtherFamilies = true;         // world.winlose_checkotherfamilies: the last family standing wins
    bool checkSafehouseLost = true;         // world.winlose_checksafehouselost: 5 min without a safehouse loses
    Random random{20041104};

private:
    OriginalHost& mHost;
};

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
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
#include "game/families/family.h"
#include "game/families/leaders.h"

#include <array>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

struct lua_State;

namespace reborn {

class Economy;
class Level;
class OriginalRuntime;
class World;

/// A family as the original scripts see it: the family itself (game/families/family.h, milestone 9.2) plus the state only
/// the original's scripts and rules need.
struct ScriptFamily {
    int id = 0;
    Family* core = nullptr;            // the family: name, boss, capo, members, money, ammunition, spouse, kills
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

    Family& F() { return *core; }
    const Family& F() const { return *core; }
    int& Money() { return core->money; }
    std::array<int, 6>& Ammo() { return core->ammo; }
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
    /// The boss talks (on the phone). withOk: the job offer (text 0x694e28 answers StartMission).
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
    /// mission.lockedge / unlockedge (0x5a3c20 / 0x5a3d80): an edge of the family's boss graph closed / opened.
    virtual void HostLockEdge(int family, const std::string& edge, bool locked) { (void)family; (void)edge; (void)locked; }
    /// mission.injectnode (0x5a4700): a job added to the family's boss graph after the current one.
    virtual void HostInjectJob(int family, const std::string& script, const std::string& guard, const std::string& arguments,
                               float weight) {
        (void)family; (void)script; (void)guard; (void)arguments; (void)weight;
    }
    /// family.setspouse / getspouse / getcapochildren: the Dynasty (game/families/dynasty.h). The defaults keep
    /// the spouse in ScriptFamily::spouse (married) and know no children.
    virtual void HostSetSpouse(int family, int unit) { (void)family; (void)unit; }
    virtual int HostGetSpouse(int family, bool& married) { (void)family; married = false; return 0; }
    virtual std::vector<int> HostCapoChildren(int family) { (void)family; return {}; }
    /// The family's leaders against the men they command (game/families/leaders.h).
    virtual leaders::Count HostLeaders(int family) { (void)family; return {}; }
    /// The experience the family's capo starts with (the campaign hero's, kept in the profile).
    virtual int HostCapoStartXp(int family) { (void)family; return 0; }
    /// world.activatevehicle (gangland.exe 0x58bcf0 -> World::ActivateVehicle): a parked car; 0 if the type is unknown.
    virtual int HostActivateVehicle(const std::string& type, float yaw, float x, float z, int family) {
        (void)type; (void)yaw; (void)x; (void)z; (void)family; return 0;
    }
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
    std::map<std::string, std::string> spKeys;           // fw.addspkey: the single player keys ("globalstatus" ...)
    std::map<int, std::string> alliedBossScripts;
    std::set<std::string> unlockedSuperUnits;            // world.addunlockedsuperunit (the challenges' reward)        // family.setalliedbossscript: talking to that family's capo runs it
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

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  script/mission_script.h - Missions written in Lua 5.0
// =====================================================================================================
//  A mission is a plain Lua script. It runs as a coroutine next to the game: it can wait for seconds,
//  for a dialog to be closed or for any condition, without freezing the game. The functions are
//  named after the original game's mission API where one exists (splashscreen, setobjective,
//  onscreenmessage, localize, wait ...), so the original scripts can be supported step by step.
//
//      splashscreen(levelsetting("Startup", "SplashImage"), levelsetting("Startup", "SplashText"),
//                   levelsetting("Startup", "SplashMusic"), levelsetting("Startup", "SplashHeadline"))
//      setobjective("meet", "Meet your contact at the docks")
//      waituntil(function() return distance(players()[1], contact) < 4 end)
//      completeobjective("meet")
//
//  The full function list with arguments is in docs/modding.md ("Mission scripts"); the Lua side of
//  the runtime (wait, waituntil, the scheduler) is kPrelude in mission_script.cpp.
//
//  Missions made of stages can be saved at any time between stages' setups:
//
//      stage("soldier", {
//          setup = function() state.soldier = spawn(...); setobjective(...) end,   -- once
//          run   = function() waituntil(function() return not isalive(state.soldier) end) end,
//          autosave = true,
//      })
//      play()
//
//  A saved game keeps the stage name and the `state` table; after loading, the world is restored by
//  the game mode and only `run` of the saved stage is called again.
//
//  The script talks to the game only through MissionHost, so any game mode can run missions.
// =====================================================================================================
#pragma once

#include "script/lua_vm.h"

#include <memory>
#include <string>
#include <vector>

namespace reborn {

struct Business;

/// What a mission can ask the game to do. Implemented by modes/mission_mode.cpp.
class MissionHost {
public:
    virtual ~MissionHost() = default;

    // --- presentation (splash and dialog are "modal": scripts wait until the player closes them)
    virtual void ShowSplash(const std::string& image, const std::string& headline, const std::string& text,
                            const std::string& music) = 0;
    virtual void ShowDialog(const std::string& speaker, const std::string& text, const std::string& portrait) = 0;
    virtual bool ModalOpen() const = 0;
    virtual void ShowMessage(const std::string& text, float seconds) = 0;
    enum class ObjectiveState { Open, Done, Failed };
    virtual void SetObjective(const std::string& id, const std::string& text, ObjectiveState state) = 0;
    virtual void SetTimer(float seconds) = 0;   // <= 0 hides the timer
    virtual float TimeLeft() const = 0;
    virtual void SetMarker(bool visible, float x, float z) = 0;
    virtual void SetCamera(float x, float z, float yaw, float pitch, float distance) = 0;
    virtual void PlayMusic(const std::string& path) = 0;
    virtual void PlaySound(const std::string& path) = 0;

    // --- units (ids are World agent ids; 0 = none)
    virtual int Spawn(const std::string& type, const std::string& team, float x, float z, float facingDegrees,
                      const std::string& weapon, const std::string& name) = 0;
    virtual std::vector<int> PlayerUnits() = 0;   // alive player units
    virtual bool IsAlive(int id) = 0;
    virtual bool Position(int id, float& x, float& z) = 0;
    virtual void MoveTo(int id, float x, float z, bool run) = 0;
    virtual void Attack(int id, int targetId) = 0;
    virtual void JoinPlayer(int id) = 0;          // the unit becomes one of yours
    virtual int EnemiesKilled() = 0;
    virtual int CountNear(float x, float z, float radius, const std::string& team) = 0;

    // --- city
    virtual bool OpenBuilding(int buildingId) = 0;
    virtual bool BuildingEntrance(int buildingId, float& x, float& z) = 0;   // in front of the door
    /// A value from the level ini of the original game, e.g. ("Startup", "SplashText").
    virtual std::string LevelSetting(const std::string& section, const std::string& key) = 0;

    // --- family (the original's family.* / building.* / charactercmd.* commands)
    virtual void AddMoney(int amount) = 0;
    virtual int Money() = 0;
    /// Hires one man waiting in a business of the family (as the HIRE button); false if none can be hired.
    virtual bool Hire() { return false; }
    /// The family's ammunition stocks (pool 0 bullets, 3 medikits, 4 explosives, 5 chemicals).
    virtual void AddAmmo(int pool, int amount) = 0;
    virtual int Ammo(int pool) = 0;
    /// Makes the unit the family's boss (an NPC boss such as Vincenzo).
    virtual void SetFamilyBoss(int id) = 0;
    /// The original's building coordinates (see Level::BuildingToWorld).
    virtual bool BuildingToWorld(int buildingId, float x, float y, float& worldX, float& worldZ) = 0;
    /// The unit works in the building's office: stands at its work point playing "in_office".
    virtual bool InOffice(int id, int buildingId) = 0;
    /// "NORTH" | "SOUTH" | "EAST" | "WEST" (the original's directions).
    virtual void SetDirection(int id, const std::string& direction) = 0;
    virtual void SetPosition(int id, float x, float z) = 0;
    /// The family's name in panels (player 0: yours, 1..: rival families).
    virtual void SetFamilyName(int player, const std::string& name) = 0;

    // --- the original's systems, switched on per scenario ([Features]) or by the script
    virtual bool SetFeature(const std::string& name, bool on) = 0;
    virtual bool HasFeature(const std::string& name) = 0;
    /// The businesses, to read (empty while [Features] Economy is off); building.* uses them.
    virtual const std::vector<Business>& Businesses() = 0;
    /// The business of a building (null: none, or the economy is off).
    virtual const Business* BusinessOf(int buildingId) = 0;
    /// buildingcmd.*: a family owns the business / extorts it (share in percent) / stops extorting it.
    virtual void SetBusinessOwner(int buildingId, int family) = 0;
    virtual void StartExtortion(int buildingId, int family, int sharePercent) = 0;
    virtual void StopExtortion(int buildingId) = 0;
    /// Opens the business panel (and with `deal` the store manager's dialog) - tutorials and tests.
    virtual void ShowBusiness(int buildingId, bool deal) = 0;
    /// Opens the "hire" dialog of a man waiting for hire (tutorials and tests).
    virtual void ShowHire(int unitId) = 0;

    // --- flow
    virtual void EndMission(bool won, const std::string& text) = 0;
    virtual float MissionTime() const = 0;        // seconds, stops while a modal is open
    /// Saves the game after this frame ("autosave" from the script's stages).
    virtual void RequestSave(const std::string& kind) = 0;
    virtual bool AutomatedTest() const = 0;
};

class MissionScript {
public:
    explicit MissionScript(MissionHost& host);
    ~MissionScript();

    /// Runs a script file (disk path, or a virtual path from the game / mods) as a new coroutine.
    bool Start(const std::string& path);
    /// Resumes every running coroutine once. Returns the number still running.
    int Update();
    bool Running() const { return mRunning > 0; }

    // --- saved games (the script's stages and its `state` table, see kPrelude)
    /// False while a stage's setup runs.
    bool CanSave();
    /// The running stage and the `state` table as Lua source text.
    bool SaveState(std::string& stage, std::string& state);
    /// Before Start(): continue at `stage` (its setup is skipped) with the saved `state`.
    bool PrepareResume(const std::string& stage, const std::string& state);

private:
    /// Calls a global Lua function with `arguments` values from the stack; leaves `results` on it.
    bool CallGlobal(const char* name, int arguments, int results);
    bool LoadSource(const std::string& path, std::string& source) const;
    void RegisterFunctions();

    MissionHost& mHost;
    LuaVm mVm;
    int mRunning = 0;
};

}  // namespace reborn

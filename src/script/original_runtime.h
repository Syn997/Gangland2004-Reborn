// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  script/original_runtime.h - Runs the ORIGINAL game's Lua scripts (data/lua, data/maps/**) unchanged
// =====================================================================================================
//  Gangland's chapters, boss jobs and map setups are Lua 5.0 bytecode written against the game's engine
//  API (tables mm, fw, mission, family, character, charactercmd, building, buildingcmd, util, map,
//  world, sound). Reborn runs those scripts as they are and provides that API on top of its own engine
//  (script/original_api.cpp).
//
//  * Every script gets its own Lua state (the original scripts keep their state in globals) and runs as
//    a coroutine: `mm.wait()` yields, the runtime resumes every script once per frame (Update).
//  * `mm.include(path)` runs another file in the same state ("data/x.lua" loads "data/x.luac").
//  * `arg[0]` is the family the script works for, `arg[1]..` its extra arguments (the original passes
//    the family as a userdata; Reborn uses its number as a string, fw.stringtouserdata converts back).
//  * Tables returned by the engine start at index 0, like the original's (scripts read t[0]).
//  * A function the original engine has but Reborn does not yet is reported once
//    ("original API: mission.foo is not implemented yet") and returns nothing, so scripts keep running.
// =====================================================================================================
#pragma once

#include <memory>
#include <set>
#include <string>
#include <vector>

struct lua_State;

namespace reborn {

class LuaVm;
class OriginalApi;

class OriginalRuntime {
public:
    explicit OriginalRuntime(OriginalApi& api);
    ~OriginalRuntime();

    /// Starts a script for a family; returns its handle (0 if it could not be loaded).
    int Start(const std::string& path, int family, const std::vector<std::string>& args = {});
    /// Runs a script until it ends or `maxSteps` frames of waiting have passed (map setups, guards).
    /// Returns the script's first return value (false if it failed).
    bool RunNow(const std::string& path, int family, const std::vector<std::string>& args = {}, int maxSteps = 1);
    /// Resumes every running script once.
    void Update();
    void Stop(int handle);
    bool Running(int handle) const;
    /// The first value the script returned (guard scripts answer "can this job be played?").
    bool Result(int handle) const;
    size_t Count() const { return mScripts.size(); }

    /// Called by the API for a function of the original engine that Reborn does not have yet.
    void ReportMissing(const std::string& name);
    const std::set<std::string>& Missing() const { return mMissing; }

private:
    struct Script;
    Script* Find(int handle);
    const Script* Find(int handle) const;
    bool Step(Script& s);

    OriginalApi& mApi;
    std::vector<std::unique_ptr<Script>> mScripts;
    std::set<std::string> mMissing;
    int mNextHandle = 1;
};

}  // namespace reborn

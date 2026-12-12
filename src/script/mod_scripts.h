// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  script/mod_scripts.h - the mods' own Lua scripts, run in every game (milestone T.7)
// =====================================================================================================
//  Each enabled mod's scripts/*.lua starts from the top when a game begins (conquest, skirmish, a mission, a
//  scenario) and runs as a coroutine, as a mission script does: wait(seconds) lets the game go on. Each script has
//  a Lua state of its own (Lua 5.0, no io / os). What a script can use:
//
//      wait(seconds)                 game seconds (the pause stops them)
//      on(event, function)           "gamestart", "second" (n), "keypressed" (key name), "mankilled" (type,
//                                    team: 0 yours 1 enemy 2 ally 3 civilian, byyou), "buildingtaken" (name, new
//                                    owner family: 0 yours, -1 nobody, previous owner)
//      bindkey(key, function)        "F7", "k" ... (SDL's key names): the key is the mod's from then on
//      gametime()                    seconds since this game began
//      modoption(name)               the player's choice for the mod's [Option.<name>] (MODS screen)
//      log(text)                     into reborn.log
//      ui.message(text)              the game's message line
//      family.getmoney(), family.addmoney(n)
//      gang.healall()                your men back to full health; returns how many
//      gang.spawn(type)              a man of that character type joins your gang next to your leader (id or nil)
//      gang.spawncar(type)           a car of that type next to your leader (true / false)
//      world.setweather(kind)        "clear", "fog", "rain", "snow" or "auto" (the weather of the day again)
//      world.getweather()            the kind set by a mod ("auto" when none)
//      world.settime(hour), world.gettime()
//
//  A script that fails to load or stops with an error is logged and named in the MODS screen; the game goes on.
// =====================================================================================================
#pragma once

#include "core/mod_manager.h"
#include "script/mod_event.h"

#include <SDL.h>

#include <memory>
#include <string>
#include <vector>

namespace reborn {

class LuaVm;

/// What the scripts act on (the App: the clock and the weather; the game mode: money, men, cars, messages).
class ModScriptHost {
public:
    virtual ~ModScriptHost() = default;
    virtual int ModMoney() = 0;
    virtual bool ModAddMoney(int amount) = 0;
    virtual int ModHealAll() = 0;
    virtual int ModSpawnMan(const std::string& type) = 0;
    virtual bool ModSpawnCar(const std::string& type) = 0;
    virtual void ModMessage(const std::string& text) = 0;
    virtual void ModSetWeather(const std::string& kind) = 0;   // "auto" | "clear" | "fog" | "rain" | "snow"
    virtual std::string ModWeather() = 0;
    virtual void ModSetHour(float hour) = 0;
    virtual float ModHour() = 0;
};

class ModScripts {
public:
    ModScripts();
    ~ModScripts();
    ModScripts(const ModScripts&) = delete;
    ModScripts& operator=(const ModScripts&) = delete;

    /// The scripts of the enabled mods (mods as mounted at this start), checked for syntax errors; a mod whose
    /// script does not load gets its `error` set.
    void Collect(std::vector<ModInfo>& mods);
    size_t ScriptCount() const { return mFiles.size(); }

    /// A game began: every script runs from the top, then "gamestart".
    void Start(ModScriptHost& host);
    /// The game ended (back to the menu, another game): every script stops.
    void Stop();
    bool Running() const { return !mRunning.empty(); }
    /// `dt` game seconds went by: "second" each whole second, then every waiting coroutine once.
    void Update(float dt);
    void Event(const ModEvent& event);
    /// A key went down in the game: "keypressed"; true when a script bound it (bindkey) - the game ignores it then.
    bool Key(SDL_Keycode key);

    struct File {
        std::string modId, modName, path;
        std::vector<ModOption> options;
        std::string error;   // the first error of this run (load or run time)
    };
    struct Script;   // one script's Lua state (mod_scripts.cpp)
    ModScriptHost* Host() { return mHost; }
    double Time() const { return mTime; }
    const File& FileOf(size_t index) const { return mFiles[index]; }
    void Fail(Script& script, const std::string& message);

private:
    void Call(Script& script, const char* function, int arguments);

    std::vector<File> mFiles;
    std::vector<std::unique_ptr<Script>> mRunning;
    ModScriptHost* mHost = nullptr;
    double mTime = 0;     // game seconds since Start
    int mSeconds = 0;     // whole seconds announced ("second")
    std::vector<ModInfo>* mMods = nullptr;   // to name a failing mod in the MODS screen
};

}  // namespace reborn

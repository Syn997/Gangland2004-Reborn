// SPDX-License-Identifier: GPL-3.0-or-later
// script/mod_scripts.cpp - see mod_scripts.h
#include "script/mod_scripts.h"

#include "core/log.h"
#include "core/strings.h"
#include "script/lua_vm.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace fs = std::filesystem;

namespace reborn {

struct ModScripts::Script {
    ModScripts* owner = nullptr;
    size_t file = 0;
    LuaVm vm;
    int failures = 0;
};

namespace {

// The Lua half: the coroutines, the events' handlers and the bound keys.
const char* const kPrelude = R"LUA(
__threads = {}
__handlers = {}
__keys = {}

-- runs fn as a coroutine up to its first wait; keeps it if it waits
function __run(fn, a, b, c)
    local co = coroutine.create(fn)
    local ok, err = coroutine.resume(co, a, b, c)
    if not ok then __error(tostring(err))
    elseif coroutine.status(co) ~= "dead" then table.insert(__threads, co) end
end

-- resumes every waiting coroutine once
function __step()
    for i = table.getn(__threads), 1, -1 do
        local co = __threads[i]
        local ok, err = coroutine.resume(co)
        if not ok then
            __error(tostring(err))
            table.remove(__threads, i)
        elseif coroutine.status(co) == "dead" then
            table.remove(__threads, i)
        end
    end
end

-- waits `seconds` of game time (the pause stops it)
function wait(seconds)
    local untilTime = gametime() + (seconds or 0)
    repeat coroutine.yield() until gametime() >= untilTime
end
sleep = wait

function on(event, fn)
    event = string.lower(event)
    if not __handlers[event] then __handlers[event] = {} end
    table.insert(__handlers[event], fn)
end

function bindkey(key, fn) __keys[string.lower(key)] = fn end

function __event(name, a, b, c)
    local list = __handlers[name]
    if not list then return end
    for i = 1, table.getn(list) do __run(list[i], a, b, c) end
end

function __key(name)
    __event("keypressed", name)
    local fn = __keys[name]
    if not fn then return false end
    __run(fn)
    return true
end
)LUA";

ModScripts::Script* ScriptOf(lua_State* L) {
    return static_cast<ModScripts::Script*>(lua_touserdata(L, lua_upvalueindex(1)));
}
ModScriptHost* HostOf(lua_State* L) {
    return ScriptOf(L)->owner->Host();
}

int LuaError(lua_State* L) {
    ModScripts::Script* s = ScriptOf(L);
    s->owner->Fail(*s, luaL_checkstring(L, 1));
    return 0;
}
int LuaGameTime(lua_State* L) {
    lua_pushnumber(L, ScriptOf(L)->owner->Time());
    return 1;
}
int LuaLog(lua_State* L) {
    const ModScripts::Script* s = ScriptOf(L);
    LogInfo("mod %s: %s", s->owner->FileOf(s->file).modId.c_str(), luaL_checkstring(L, 1));
    return 0;
}
int LuaModOption(lua_State* L) {
    const ModScripts::Script* s = ScriptOf(L);
    const std::string wanted = ToLower(luaL_checkstring(L, 1));
    for (const ModOption& o : s->owner->FileOf(s->file).options)
        if (ToLower(o.name) == wanted) {
            lua_pushstring(L, o.value.c_str());
            return 1;
        }
    lua_pushnil(L);
    return 1;
}
int LuaMessage(lua_State* L) {
    if (ModScriptHost* host = HostOf(L)) host->ModMessage(luaL_checkstring(L, 1));
    return 0;
}
int LuaGetMoney(lua_State* L) {
    ModScriptHost* host = HostOf(L);
    lua_pushnumber(L, host ? host->ModMoney() : 0);
    return 1;
}
int LuaAddMoney(lua_State* L) {
    ModScriptHost* host = HostOf(L);
    lua_pushboolean(L, host && host->ModAddMoney((int)luaL_checknumber(L, 1)));
    return 1;
}
int LuaHealAll(lua_State* L) {
    ModScriptHost* host = HostOf(L);
    lua_pushnumber(L, host ? host->ModHealAll() : 0);
    return 1;
}
int LuaSpawn(lua_State* L) {
    ModScriptHost* host = HostOf(L);
    const int id = host ? host->ModSpawnMan(luaL_checkstring(L, 1)) : 0;
    if (id) lua_pushnumber(L, id);
    else lua_pushnil(L);
    return 1;
}
int LuaSpawnCar(lua_State* L) {
    ModScriptHost* host = HostOf(L);
    lua_pushboolean(L, host && host->ModSpawnCar(luaL_checkstring(L, 1)));
    return 1;
}
int LuaSetWeather(lua_State* L) {
    if (ModScriptHost* host = HostOf(L)) host->ModSetWeather(ToLower(luaL_checkstring(L, 1)));
    return 0;
}
int LuaGetWeather(lua_State* L) {
    ModScriptHost* host = HostOf(L);
    lua_pushstring(L, host ? host->ModWeather().c_str() : "auto");
    return 1;
}
int LuaSetTime(lua_State* L) {
    if (ModScriptHost* host = HostOf(L)) host->ModSetHour((float)luaL_checknumber(L, 1));
    return 0;
}
int LuaGetTime(lua_State* L) {
    ModScriptHost* host = HostOf(L);
    lua_pushnumber(L, host ? host->ModHour() : 12.0);
    return 1;
}

void Register(lua_State* L, ModScripts::Script* script) {
    static const struct {
        const char* table;   // null: a global
        const char* name;
        lua_CFunction function;
    } kFunctions[] = {
        {nullptr, "__error", LuaError},          {nullptr, "gametime", LuaGameTime},
        {nullptr, "log", LuaLog},                {nullptr, "modoption", LuaModOption},
        {"ui", "message", LuaMessage},           {"family", "getmoney", LuaGetMoney},
        {"family", "addmoney", LuaAddMoney},     {"gang", "healall", LuaHealAll},
        {"gang", "spawn", LuaSpawn},             {"gang", "spawncar", LuaSpawnCar},
        {"world", "setweather", LuaSetWeather},  {"world", "getweather", LuaGetWeather},
        {"world", "settime", LuaSetTime},        {"world", "gettime", LuaGetTime},
    };
    for (const auto& f : kFunctions) {
        if (f.table) {
            lua_pushstring(L, f.table);
            lua_gettable(L, LUA_GLOBALSINDEX);
            if (!lua_istable(L, -1)) {   // the table, made once
                lua_pop(L, 1);
                lua_newtable(L);
                lua_pushstring(L, f.table);
                lua_pushvalue(L, -2);
                lua_settable(L, LUA_GLOBALSINDEX);
            }
        }
        lua_pushstring(L, f.name);
        lua_pushlightuserdata(L, script);
        lua_pushcclosure(L, f.function, 1);
        lua_settable(L, f.table ? -3 : LUA_GLOBALSINDEX);
        if (f.table) lua_pop(L, 1);
    }
}

bool ReadFile(const std::string& path, std::string& text) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (!in) return false;
    std::stringstream buffer;
    buffer << in.rdbuf();
    text = buffer.str();
    return true;
}

}  // namespace

ModScripts::ModScripts() = default;
ModScripts::~ModScripts() = default;

void ModScripts::Collect(std::vector<ModInfo>& mods) {
    mFiles.clear();
    mMods = &mods;
    for (ModInfo& mod : mods) {
        if (!mod.enabledAtStart) continue;   // as mounted: a mod switched on in the MODS screen runs after a restart
        std::vector<std::string> paths;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(fs::u8path(mod.ScriptDirectory()), ec))
            if (entry.is_regular_file(ec) && ToLower(entry.path().extension().u8string()) == ".lua")
                paths.push_back(entry.path().u8string());
        std::sort(paths.begin(), paths.end());
        for (const std::string& path : paths) {
            File file;
            file.modId = mod.id;
            file.modName = mod.name;
            file.path = path;
            // a syntax error is found now, so the MODS screen can name it before a game starts
            std::string source;
            LuaVm check;
            const std::string chunk = "@" + mod.id + "/" + fs::u8path(path).filename().u8string();
            if (!ReadFile(path, source)) file.error = "cannot be read";
            else if (luaL_loadbuffer(check.State(), source.data(), source.size(), chunk.c_str()) != 0)
                file.error = lua_tostring(check.State(), -1) ? lua_tostring(check.State(), -1) : "load error";
            if (!file.error.empty()) {
                LogWarn("mod %s: %s: %s", mod.id.c_str(), path.c_str(), file.error.c_str());
                if (mod.error.empty()) mod.error = file.error;
                continue;
            }
            LogInfo("mod %s: script %s", mod.id.c_str(), fs::u8path(path).filename().u8string().c_str());
            mFiles.push_back(std::move(file));
        }
    }
}

void ModScripts::Fail(Script& script, const std::string& message) {
    File& file = mFiles[script.file];
    if (++script.failures <= 5) LogWarn("mod %s: %s", file.modId.c_str(), message.c_str());
    if (file.error.empty()) file.error = message;
    if (mMods)
        for (ModInfo& mod : *mMods)
            if (mod.id == file.modId && mod.error.empty()) mod.error = message;
}

void ModScripts::Call(Script& script, const char* function, int arguments) {
    lua_State* L = script.vm.State();
    lua_pushstring(L, function);
    lua_gettable(L, LUA_GLOBALSINDEX);
    if (arguments > 0) lua_insert(L, -1 - arguments);
    if (lua_pcall(L, arguments, 0, 0) != 0) {
        Fail(script, lua_tostring(L, -1) ? lua_tostring(L, -1) : "error");
        lua_pop(L, 1);
    }
}

void ModScripts::Start(ModScriptHost& host) {
    Stop();
    mHost = &host;
    mTime = 0;
    mSeconds = 0;
    for (size_t i = 0; i < mFiles.size(); ++i) {
        File& file = mFiles[i];
        file.error.clear();
        if (mMods)   // the options as chosen now (the MODS screen changes them between games)
            for (const ModInfo& mod : *mMods)
                if (mod.id == file.modId) file.options = mod.options;
        auto script = std::make_unique<Script>();
        script->owner = this;
        script->file = i;
        lua_State* L = script->vm.State();
        Register(L, script.get());
        if (luaL_loadbuffer(L, kPrelude, std::strlen(kPrelude), "=mod prelude") != 0 || lua_pcall(L, 0, 0, 0) != 0) {
            LogError("mod prelude: %s", lua_tostring(L, -1));
            return;
        }
        std::string source;
        const std::string chunk = "@" + file.modId + "/" + fs::u8path(file.path).filename().u8string();
        if (!ReadFile(file.path, source) || luaL_loadbuffer(L, source.data(), source.size(), chunk.c_str()) != 0) {
            Fail(*script, lua_isstring(L, -1) ? lua_tostring(L, -1) : "cannot be read");
            continue;
        }
        // the script's top runs as a coroutine (it may wait at once, or only set up its handlers and keys)
        mRunning.push_back(std::move(script));
        Call(*mRunning.back(), "__run", 1);
    }
    Event({"gamestart", "", 0, 0});
    if (!mRunning.empty()) LogInfo("mod scripts: %zu running", mRunning.size());
}

void ModScripts::Stop() {
    mRunning.clear();
    mHost = nullptr;
}

void ModScripts::Update(float dt) {
    if (mRunning.empty()) return;
    mTime += dt;
    while (mTime >= mSeconds + 1) {
        ++mSeconds;
        for (auto& script : mRunning) {
            lua_State* L = script->vm.State();
            lua_pushstring(L, "second");
            lua_pushnumber(L, mSeconds);
            Call(*script, "__event", 2);
        }
    }
    for (auto& script : mRunning) Call(*script, "__step", 0);
}

void ModScripts::Event(const ModEvent& event) {
    for (auto& script : mRunning) {
        lua_State* L = script->vm.State();
        lua_pushstring(L, event.name.c_str());
        if (event.name == "gamestart") {
            Call(*script, "__event", 1);
            continue;
        }
        lua_pushstring(L, event.text.c_str());
        lua_pushnumber(L, event.a);
        lua_pushnumber(L, event.b);
        Call(*script, "__event", 4);
    }
}

bool ModScripts::Key(SDL_Keycode key) {
    if (mRunning.empty()) return false;
    const std::string name = ToLower(SDL_GetKeyName(key));
    if (name.empty()) return false;
    bool bound = false;
    for (auto& script : mRunning) {
        lua_State* L = script->vm.State();
        lua_pushstring(L, "__key");
        lua_gettable(L, LUA_GLOBALSINDEX);
        lua_pushstring(L, name.c_str());
        if (lua_pcall(L, 1, 1, 0) != 0) {
            Fail(*script, lua_tostring(L, -1) ? lua_tostring(L, -1) : "error");
            lua_pop(L, 1);
            continue;
        }
        bound |= lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
    }
    return bound;
}

}  // namespace reborn

// script/mission_script.cpp - see mission_script.h
#include "script/mission_script.h"

#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace fs = std::filesystem;

namespace reborn {

namespace {

// The Lua half of the runtime. Every script runs as a coroutine; __step() (called once per frame)
// resumes each of them. Waiting happens in Lua: a coroutine yields until its condition holds.
const char* const kPrelude = R"LUA(
__threads = {}

-- starts fn as a coroutine (scripts are started this way by the engine)
function __start(fn, name)
    table.insert(__threads, { co = coroutine.create(fn), name = name })
end

-- resumes every coroutine once; returns how many are still running
function __step()
    for i = table.getn(__threads), 1, -1 do
        local t = __threads[i]
        local ok, err = coroutine.resume(t.co)
        if not ok then
            __error(t.name, tostring(err))
            table.remove(__threads, i)
        elseif coroutine.status(t.co) == "dead" then
            table.remove(__threads, i)
        end
    end
    return table.getn(__threads)
end

-- waits `seconds` of mission time (the clock stops while a splash screen or dialog is open)
function wait(seconds)
    local untilTime = missiontime() + (seconds or 0)
    repeat coroutine.yield() until missiontime() >= untilTime and not __modal()
end
sleep = wait

-- waits until condition() returns true (checked every frame, or every `step` seconds)
function waituntil(condition, step)
    while not condition() do wait(step or 0) end
end

-- like the original: a full screen picture with a text, the script continues when it is closed
-- (headline is optional, shown above the text)
function splashscreen(image, text, music, headline)
    __splash(image or "", headline or "", text or "", music or "")
    repeat coroutine.yield() until not __modal()
end

-- a boss talking to the player (portrait: optional 128 x 128 picture); continues when closed
function dialog(speaker, text, portrait)
    __dialog(speaker or "", text or "", portrait or "")
    repeat coroutine.yield() until not __modal()
end

-- the original passes every text through localize(); Reborn shows it as written
function localize(text) return text end

-- runs fn as an additional coroutine next to the mission (e.g. a check that runs all the time)
function parallel(fn) __start(fn, "parallel") end

function completeobjective(id) __objective(id, nil, 1) end
function failobjective(id) __objective(id, nil, 2) end
function setobjective(id, text) __objective(id, text, 0) end

function distance(a, b)
    local ax, az = getposition(a)
    local bx, bz = getposition(b)
    if not ax or not bx then return 100000 end
    return math.sqrt((ax - bx) * (ax - bx) + (az - bz) * (az - bz))
end

function distanceto(unit, x, z)
    local ux, uz = getposition(unit)
    if not ux then return 100000 end
    return math.sqrt((ux - x) * (ux - x) + (uz - z) * (uz - z))
end

-- true while at least one of the units lives
function anyalive(units)
    for _, id in units do if isalive(id) then return true end end
    return false
end
)LUA";

MissionHost* HostOf(lua_State* L) {
    return static_cast<MissionHost*>(lua_touserdata(L, lua_upvalueindex(1)));
}

std::string OptString(lua_State* L, int index) {
    return lua_isstring(L, index) ? lua_tostring(L, index) : "";
}

// ------------------------------------------------------------------ functions callable from Lua
// Each receives the host as upvalue 1. Arguments are checked with luaL_check*, which raises a Lua error
// (reported with the script name and line) instead of crashing.

int LuaSplash(lua_State* L) {
    HostOf(L)->ShowSplash(luaL_checkstring(L, 1), luaL_checkstring(L, 2), luaL_checkstring(L, 3),
                          luaL_checkstring(L, 4));
    return 0;
}
int LuaDialog(lua_State* L) {
    HostOf(L)->ShowDialog(luaL_checkstring(L, 1), luaL_checkstring(L, 2), luaL_checkstring(L, 3));
    return 0;
}
int LuaModal(lua_State* L) {
    lua_pushboolean(L, HostOf(L)->ModalOpen());
    return 1;
}
int LuaMessage(lua_State* L) {
    HostOf(L)->ShowMessage(luaL_checkstring(L, 1), (float)luaL_optnumber(L, 2, 4));
    return 0;
}
int LuaObjective(lua_State* L) {
    const int state = luaL_checkint(L, 3);
    HostOf(L)->SetObjective(luaL_checkstring(L, 1), OptString(L, 2), (MissionHost::ObjectiveState)state);
    return 0;
}
int LuaSetTimer(lua_State* L) {
    HostOf(L)->SetTimer((float)luaL_checknumber(L, 1));
    return 0;
}
int LuaTimeLeft(lua_State* L) {
    lua_pushnumber(L, HostOf(L)->TimeLeft());
    return 1;
}
int LuaSetMarker(lua_State* L) {
    if (lua_isnoneornil(L, 1)) HostOf(L)->SetMarker(false, 0, 0);
    else HostOf(L)->SetMarker(true, (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2));
    return 0;
}
int LuaCamera(lua_State* L) {
    HostOf(L)->SetCamera((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), (float)luaL_optnumber(L, 3, 0),
                         (float)luaL_optnumber(L, 4, 0.9), (float)luaL_optnumber(L, 5, 40));
    return 0;
}
int LuaMusic(lua_State* L) {
    HostOf(L)->PlayMusic(OptString(L, 1));
    return 0;
}
int LuaSound(lua_State* L) {
    HostOf(L)->PlaySound(luaL_checkstring(L, 1));
    return 0;
}
int LuaSpawn(lua_State* L) {
    const int id = HostOf(L)->Spawn(luaL_checkstring(L, 1), luaL_checkstring(L, 2), (float)luaL_checknumber(L, 3),
                                    (float)luaL_checknumber(L, 4), (float)luaL_optnumber(L, 5, 0), OptString(L, 6),
                                    OptString(L, 7));
    lua_pushnumber(L, id);
    return 1;
}
int LuaPlayers(lua_State* L) {
    lua_newtable(L);
    int index = 1;
    for (int id : HostOf(L)->PlayerUnits()) {
        lua_pushnumber(L, id);
        lua_rawseti(L, -2, index++);
    }
    return 1;
}
int LuaIsAlive(lua_State* L) {
    lua_pushboolean(L, HostOf(L)->IsAlive(luaL_checkint(L, 1)));
    return 1;
}
int LuaGetPosition(lua_State* L) {
    float x, z;
    if (!HostOf(L)->Position(luaL_checkint(L, 1), x, z)) return 0;
    lua_pushnumber(L, x);
    lua_pushnumber(L, z);
    return 2;
}
int LuaMoveTo(lua_State* L) {
    HostOf(L)->MoveTo(luaL_checkint(L, 1), (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
                      lua_toboolean(L, 4) != 0);
    return 0;
}
int LuaAttack(lua_State* L) {
    HostOf(L)->Attack(luaL_checkint(L, 1), luaL_checkint(L, 2));
    return 0;
}
int LuaJoin(lua_State* L) {
    HostOf(L)->JoinPlayer(luaL_checkint(L, 1));
    return 0;
}
int LuaKills(lua_State* L) {
    lua_pushnumber(L, HostOf(L)->EnemiesKilled());
    return 1;
}
int LuaCountNear(lua_State* L) {
    lua_pushnumber(L, HostOf(L)->CountNear((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
                                           (float)luaL_checknumber(L, 3), luaL_checkstring(L, 4)));
    return 1;
}
int LuaOpenBuilding(lua_State* L) {
    lua_pushboolean(L, HostOf(L)->OpenBuilding(luaL_checkint(L, 1)));
    return 1;
}
int LuaEntrance(lua_State* L) {
    float x, z;
    if (!HostOf(L)->BuildingEntrance(luaL_checkint(L, 1), x, z)) return 0;
    lua_pushnumber(L, x);
    lua_pushnumber(L, z);
    return 2;
}
int LuaWin(lua_State* L) {
    HostOf(L)->EndMission(true, OptString(L, 1));
    return 0;
}
int LuaLose(lua_State* L) {
    HostOf(L)->EndMission(false, OptString(L, 1));
    return 0;
}
int LuaMissionTime(lua_State* L) {
    lua_pushnumber(L, HostOf(L)->MissionTime());
    return 1;
}
int LuaTestRun(lua_State* L) {
    lua_pushboolean(L, HostOf(L)->AutomatedTest());
    return 1;
}
int LuaLevelSetting(lua_State* L) {
    const std::string value = HostOf(L)->LevelSetting(luaL_checkstring(L, 1), luaL_checkstring(L, 2));
    if (value.empty()) return 0;
    lua_pushstring(L, value.c_str());
    return 1;
}
int LuaLog(lua_State* L) {
    LogInfo("mission: %s", luaL_checkstring(L, 1));
    return 0;
}
int LuaError(lua_State* L) {
    LogError("mission script '%s' stopped: %s", luaL_checkstring(L, 1), luaL_checkstring(L, 2));
    return 0;
}

}  // namespace

MissionScript::MissionScript(MissionHost& host) : mHost(host) {
    RegisterFunctions();
    lua_State* L = mVm.State();
    if (luaL_loadbuffer(L, kPrelude, std::strlen(kPrelude), "=mission prelude") || lua_pcall(L, 0, 0, 0)) {
        LogError("mission prelude: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
    }
}

MissionScript::~MissionScript() = default;

void MissionScript::RegisterFunctions() {
    static const struct {
        const char* name;
        lua_CFunction function;
    } kFunctions[] = {
        {"__splash", LuaSplash},       {"__dialog", LuaDialog},       {"__modal", LuaModal},
        {"__objective", LuaObjective}, {"__error", LuaError},         {"onscreenmessage", LuaMessage},
        {"settimer", LuaSetTimer},     {"timeleft", LuaTimeLeft},     {"setmarker", LuaSetMarker},
        {"camera", LuaCamera},         {"music", LuaMusic},           {"sound", LuaSound},
        {"spawn", LuaSpawn},           {"players", LuaPlayers},       {"isalive", LuaIsAlive},
        {"getposition", LuaGetPosition}, {"moveto", LuaMoveTo},       {"attack", LuaAttack},
        {"joingang", LuaJoin},         {"killcount", LuaKills},       {"countnear", LuaCountNear},
        {"openbuilding", LuaOpenBuilding}, {"entrance", LuaEntrance}, {"win", LuaWin},
        {"lose", LuaLose},             {"missiontime", LuaMissionTime}, {"testrun", LuaTestRun},
        {"levelsetting", LuaLevelSetting}, {"log", LuaLog},
    };
    lua_State* L = mVm.State();
    for (const auto& f : kFunctions) {
        lua_pushstring(L, f.name);
        lua_pushlightuserdata(L, &mHost);
        lua_pushcclosure(L, f.function, 1);
        lua_settable(L, LUA_GLOBALSINDEX);
    }
}

bool MissionScript::LoadSource(const std::string& path, std::string& source) const {
    // a file on disk (scenario folders) or a virtual path (game files and mods)
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (in) {
        std::stringstream text;
        text << in.rdbuf();
        source = text.str();
        return true;
    }
    return GetVfs().ReadText(path, source);
}

bool MissionScript::Start(const std::string& path) {
    std::string source;
    if (!LoadSource(path, source)) {
        LogError("mission script not found: %s", path.c_str());
        return false;
    }
    lua_State* L = mVm.State();
    const std::string chunkName = "@" + fs::u8path(path).filename().u8string();
    if (luaL_loadbuffer(L, source.data(), source.size(), chunkName.c_str()) != 0) {
        LogError("mission script %s: %s", path.c_str(), lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    // __start(chunk, name)
    lua_pushstring(L, "__start");
    lua_gettable(L, LUA_GLOBALSINDEX);
    lua_insert(L, -2);
    lua_pushstring(L, chunkName.c_str() + 1);
    if (lua_pcall(L, 2, 0, 0) != 0) {
        LogError("mission script %s: %s", path.c_str(), lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    ++mRunning;
    LogInfo("Mission script started: %s", path.c_str());
    return true;
}

int MissionScript::Update() {
    if (mRunning <= 0) return 0;
    lua_State* L = mVm.State();
    lua_pushstring(L, "__step");
    lua_gettable(L, LUA_GLOBALSINDEX);
    if (lua_pcall(L, 0, 1, 0) != 0) {
        LogError("mission scheduler: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        mRunning = 0;
        return 0;
    }
    mRunning = (int)lua_tonumber(L, -1);
    lua_pop(L, 1);
    return mRunning;
}

}  // namespace reborn

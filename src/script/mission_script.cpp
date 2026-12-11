// SPDX-License-Identifier: GPL-3.0-or-later
// script/mission_script.cpp - see mission_script.h
#include "script/mission_script.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "game/economy/economy.h"

#include <algorithm>
#include <cmath>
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

-- ---------------------------------------------------------------------------- stages and saved games
-- A mission is a list of stages. Each stage has a `setup` (runs once when the stage begins: spawns,
-- dialogs, objectives) and a `run` (waits until the stage is done). A saved game remembers the stage
-- and the `state` table; loading restores the world and calls only `run` of that stage again.
-- Saving is not possible while a setup runs (or a splash screen / dialog is open).
state = {}
__stages = {}
__always = {}
__stage = nil
__insetup = false
__resume = nil

function stage(name, def)
    table.insert(__stages, { name = name, setup = def.setup, run = def.run, autosave = def.autosave })
end

-- runs fn as a coroutine for the whole mission, also after loading a saved game (watchdogs)
function always(fn) table.insert(__always, fn) end

function currentstage() return __stage end

function play()
    for _, fn in ipairs(__always) do __start(fn, "always") end
    local first = 1
    if __resume then
        for i, s in ipairs(__stages) do
            if s.name == __resume then first = i end
        end
    end
    for i = first, table.getn(__stages) do
        local s = __stages[i]
        __stage = s.name
        if not (__resume and i == first) then
            if s.setup then
                __insetup = true
                s.setup()
                __insetup = false
            end
            if s.autosave then __requestsave("autosave") end
        end
        if s.run then s.run() end
    end
    __stage = "finished"
end

function __cansave()
    return __stage ~= nil and __stage ~= "finished" and not __insetup
end

local function serialize(value, depth)
    local t = type(value)
    if t == "number" then return string.format("%.17g", value) end
    if t == "boolean" then return tostring(value) end
    if t == "string" then return string.format("%q", value) end
    if t == "table" and depth < 16 then
        local parts = {}
        for k, v in pairs(value) do
            local kt = type(k)
            local text = serialize(v, depth + 1)
            if text and (kt == "number" or kt == "string" or kt == "boolean") then
                table.insert(parts, "[" .. serialize(k, depth + 1) .. "]=" .. text)
            end
        end
        return "{" .. table.concat(parts, ",") .. "}"
    end
    return nil   -- functions, coroutines and userdata cannot be saved
end

function __savestate()
    return __stage or "", serialize(state, 0) or "{}"
end

function __restorestate(text)
    local chunk = loadstring("return " .. text)
    if not chunk then return false end
    setfenv(chunk, {})   -- data only: the saved text cannot call anything
    local ok, value = pcall(chunk)
    if ok and type(value) == "table" then state = value end
    return ok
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
    // nil (a unit that was never spawned) is simply not alive
    lua_pushboolean(L, lua_isnumber(L, 1) && HostOf(L)->IsAlive((int)lua_tonumber(L, 1)));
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
int LuaHire(lua_State* L) {
    // hire(): one man waiting in one of your businesses joins the gang (as the HIRE button); false if none can
    lua_pushboolean(L, HostOf(L)->Hire());
    return 1;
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
int LuaRequestSave(lua_State* L) {
    HostOf(L)->RequestSave(luaL_optstring(L, 1, "autosave"));
    return 0;
}
// --- the original's namespaced commands (family.*, building.*, charactercmd.*), same names and arguments
//     where the original's scripts use them; the player argument of the original is implied.
int LuaFamilyAddMoney(lua_State* L) {
    // family.addmoney([player,] amount)
    const int index = lua_gettop(L) >= 2 ? 2 : 1;
    HostOf(L)->AddMoney((int)luaL_checknumber(L, index));
    return 0;
}
int LuaFamilyGetMoney(lua_State* L) {
    lua_pushnumber(L, HostOf(L)->Money());
    return 1;
}
int LuaFamilyAddAmmo(lua_State* L) {
    // family.addammo([player,] pool, amount) - like the original's map setups
    const int first = lua_gettop(L) >= 3 ? 2 : 1;
    HostOf(L)->AddAmmo(luaL_checkint(L, first), luaL_checkint(L, first + 1));
    return 0;
}
int LuaFamilyGetAmmo(lua_State* L) {
    lua_pushnumber(L, HostOf(L)->Ammo(luaL_checkint(L, lua_gettop(L) >= 2 ? 2 : 1)));
    return 1;
}
int LuaFamilySetBoss(lua_State* L) {
    HostOf(L)->SetFamilyBoss(luaL_checkint(L, 1));
    return 0;
}
int LuaBuildingToWorld(lua_State* L) {
    float x, z;
    if (!HostOf(L)->BuildingToWorld(luaL_checkint(L, 1), (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3), x, z))
        return 0;
    lua_pushnumber(L, x);
    lua_pushnumber(L, z);
    return 2;
}
int LuaInOffice(lua_State* L) {
    // charactercmd.inoffice([player,] character, building)
    const int first = lua_gettop(L) >= 3 ? 2 : 1;
    lua_pushboolean(L, HostOf(L)->InOffice(luaL_checkint(L, first), luaL_checkint(L, first + 1)));
    return 1;
}
int LuaSetDirection(lua_State* L) {
    HostOf(L)->SetDirection(luaL_checkint(L, 1), luaL_checkstring(L, 2));
    return 0;
}
int LuaSetPosition(lua_State* L) {
    HostOf(L)->SetPosition(luaL_checkint(L, 1), (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3));
    return 0;
}
int LuaFamilySetName(lua_State* L) {
    // family.setname([player,] name)
    const int player = lua_gettop(L) >= 2 ? luaL_checkint(L, 1) : 0;
    HostOf(L)->SetFamilyName(player, luaL_checkstring(L, lua_gettop(L) >= 2 ? 2 : 1));
    return 0;
}

// --- businesses (milestone 7.2). Players are numbers: 0 is you, 1.. are rival families.
Business* BusinessArg(lua_State* L, int index) {
    Economy* economy = HostOf(L)->GetEconomy();
    return economy ? economy->OfBuilding(luaL_checkint(L, index)) : nullptr;
}
int PlayerArg(lua_State* L, int index) {
    return lua_isnumber(L, index) ? (int)lua_tonumber(L, index) : kPlayerFamily;
}
int PushFamily(lua_State* L, int family) {
    if (family == kNoFamily) return 0;
    lua_pushnumber(L, family);
    return 1;
}
int LuaBuildingBuy(lua_State* L) {
    // buildingcmd.buildingbuy(building [, player]) - the family owns it (free, like the original's setups)
    Business* b = BusinessArg(L, 1);
    if (b) HostOf(L)->GetEconomy()->SetOwner(*b, PlayerArg(L, 2));
    lua_pushboolean(L, b != nullptr);
    return 1;
}
int LuaStartExtortion(lua_State* L) {
    // buildingcmd.startextortion(building, player, share percent)
    Business* b = BusinessArg(L, 1);
    if (b) HostOf(L)->GetEconomy()->StartExtortion(*b, PlayerArg(L, 2), (int)luaL_optnumber(L, 3, 25));
    lua_pushboolean(L, b != nullptr);
    return 1;
}
int LuaStopExtortion(lua_State* L) {
    if (Business* b = BusinessArg(L, 1)) HostOf(L)->GetEconomy()->StopExtortion(*b);
    return 0;
}
int LuaGetOwner(lua_State* L) {
    const Business* b = BusinessArg(L, 1);
    return b ? PushFamily(L, b->owner) : 0;
}
int LuaGetExtortioner(lua_State* L) {
    const Business* b = BusinessArg(L, 1);
    return b ? PushFamily(L, b->extortioner) : 0;
}
int LuaGetRevenue(lua_State* L) {
    const Business* b = BusinessArg(L, 1);
    lua_pushnumber(L, b ? b->earnedPeriod : 0);
    return 1;
}
int LuaGetBusinessKind(lua_State* L) {
    const Business* b = BusinessArg(L, 1);
    if (!b) return 0;
    lua_pushstring(L, BusinessKindName(b->kind));
    return 1;
}
int LuaCanBeOwned(lua_State* L) {
    const Business* b = BusinessArg(L, 1);
    lua_pushboolean(L, b && b->CanBeOwned());
    return 1;
}
int LuaBusinessName(lua_State* L) {
    const Business* b = BusinessArg(L, 1);
    if (!b) return 0;
    lua_pushstring(L, b->Name().c_str());
    return 1;
}
int LuaFindBusinesses(lua_State* L) {
    // building.findbusinesses(kind, x, z [, radius]) -> front building ids, nearest first ("ANY": all kinds)
    lua_newtable(L);
    Economy* economy = HostOf(L)->GetEconomy();
    if (!economy) return 1;
    const std::string kind = ToUpper(luaL_checkstring(L, 1));
    const Vec3 centre((float)luaL_checknumber(L, 2), 0, (float)luaL_checknumber(L, 3));
    const float radius = (float)luaL_optnumber(L, 4, 1e9);
    std::vector<std::pair<float, int>> found;
    for (const Business& b : economy->Businesses()) {
        if (kind != "ANY" && kind != BusinessKindName(b.kind)) continue;
        const float d = DistanceXZ(b.entrance, centre);
        if (d <= radius) found.emplace_back(d, b.front);
    }
    std::sort(found.begin(), found.end());
    for (size_t i = 0; i < found.size(); ++i) {
        lua_pushnumber(L, found[i].second);
        lua_rawseti(L, -2, (int)i + 1);
    }
    return 1;
}
int PushBuildings(lua_State* L, bool owned) {
    lua_newtable(L);
    Economy* economy = HostOf(L)->GetEconomy();
    if (!economy) return 1;
    const int player = PlayerArg(L, 1);
    int index = 1;
    for (const Business& b : economy->Businesses())
        if ((owned ? b.owner : b.extortioner) == player) {
            lua_pushnumber(L, b.front);
            lua_rawseti(L, -2, index++);
        }
    return 1;
}
int LuaOwnedBuildings(lua_State* L) { return PushBuildings(L, true); }
int LuaExtortedBuildings(lua_State* L) { return PushBuildings(L, false); }
int LuaSetFeature(lua_State* L) {
    // reborn.setfeature(name, on) - e.g. reborn.setfeature("phone", true) once you are the boss
    lua_pushboolean(L, HostOf(L)->SetFeature(luaL_checkstring(L, 1), lua_isnoneornil(L, 2) || lua_toboolean(L, 2)));
    return 1;
}
int LuaHasFeature(lua_State* L) {
    lua_pushboolean(L, HostOf(L)->HasFeature(luaL_checkstring(L, 1)));
    return 1;
}
int LuaGetStoreManager(lua_State* L) {
    // building.getstoremanager(building) -> the store manager's unit id (nil if none / dead)
    const Business* b = BusinessArg(L, 1);
    if (!b || !b->storeManagerId || !HostOf(L)->IsAlive(b->storeManagerId)) return 0;
    lua_pushnumber(L, b->storeManagerId);
    return 1;
}
int LuaGetCounter(lua_State* L) {
    // building.getcounter(building) -> x, z where a customer stands at the store manager's counter
    const Business* b = BusinessArg(L, 1);
    if (!b || !b->hasCounter) return 0;
    lua_pushnumber(L, b->customerSpot.x);
    lua_pushnumber(L, b->customerSpot.z);
    return 2;
}
int LuaTableRecruits(lua_State* L) {
    // building.gettablerecruits(building) -> unit ids of the men for hire at its tables (the original's name)
    lua_newtable(L);
    const Business* b = BusinessArg(L, 1);
    if (!b) return 1;
    int index = 1;
    for (const Business::Recruit& r : b->recruits) {
        lua_pushnumber(L, r.agentId);
        lua_rawseti(L, -2, index++);
    }
    return 1;
}
int LuaShowHire(lua_State* L) {
    HostOf(L)->ShowHire(luaL_checkint(L, 1));
    return 0;
}
int LuaShowBusiness(lua_State* L) {
    // reborn.showbusiness(building [, dialog])
    HostOf(L)->ShowBusiness(luaL_checkint(L, 1), lua_toboolean(L, 2) != 0);
    return 0;
}
int LuaTranslate(lua_State* L) {   // translate(english, german): the mission's own German
    GetLocalization().AddGerman(luaL_checkstring(L, 1), luaL_checkstring(L, 2));
    return 0;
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
        {"joingang", LuaJoin},         {"hire", LuaHire},             {"killcount", LuaKills},       {"countnear", LuaCountNear},
        {"openbuilding", LuaOpenBuilding}, {"entrance", LuaEntrance}, {"win", LuaWin},
        {"lose", LuaLose},             {"missiontime", LuaMissionTime}, {"testrun", LuaTestRun},
        {"levelsetting", LuaLevelSetting}, {"log", LuaLog}, {"translate", LuaTranslate},
        {"__requestsave", LuaRequestSave}, {"autosave", LuaRequestSave},
    };
    lua_State* L = mVm.State();
    for (const auto& f : kFunctions) {
        lua_pushstring(L, f.name);
        lua_pushlightuserdata(L, &mHost);
        lua_pushcclosure(L, f.function, 1);
        lua_settable(L, LUA_GLOBALSINDEX);
    }
    // the original's namespaces
    static const struct {
        const char* table;
        const char* name;
        lua_CFunction function;
    } kNamespaced[] = {
        {"family", "addmoney", LuaFamilyAddMoney},   {"family", "getmoney", LuaFamilyGetMoney},
        {"family", "setboss", LuaFamilySetBoss},     {"building", "buildingtoworld", LuaBuildingToWorld},
        {"charactercmd", "inoffice", LuaInOffice},   {"charactercmd", "setdirection", LuaSetDirection},
        {"charactercmd", "setposition", LuaSetPosition},
        {"family", "setname", LuaFamilySetName},
        {"family", "addammo", LuaFamilyAddAmmo},         {"family", "getammo", LuaFamilyGetAmmo},
        {"family", "getownedbuildings", LuaOwnedBuildings}, {"family", "getextortedbuildings", LuaExtortedBuildings},
        {"buildingcmd", "buildingbuy", LuaBuildingBuy},  {"buildingcmd", "startextortion", LuaStartExtortion},
        {"buildingcmd", "stopextortion", LuaStopExtortion},
        {"building", "getowner", LuaGetOwner},           {"building", "getextortioner", LuaGetExtortioner},
        {"building", "getrevenue", LuaGetRevenue},       {"building", "getbusinesskind", LuaGetBusinessKind},
        {"building", "canbeowned", LuaCanBeOwned},       {"building", "getname", LuaBusinessName},
        {"building", "findbusinesses", LuaFindBusinesses},
        {"reborn", "setfeature", LuaSetFeature},         {"reborn", "feature", LuaHasFeature},
        {"reborn", "showbusiness", LuaShowBusiness},     {"building", "getstoremanager", LuaGetStoreManager},
        {"building", "getcounter", LuaGetCounter},
        {"building", "gettablerecruits", LuaTableRecruits}, {"reborn", "showhire", LuaShowHire},
    };
    for (const auto& f : kNamespaced) {
        lua_pushstring(L, f.table);
        lua_gettable(L, LUA_GLOBALSINDEX);
        if (!lua_istable(L, -1)) {   // create the table once
            lua_pop(L, 1);
            lua_newtable(L);
            lua_pushstring(L, f.table);
            lua_pushvalue(L, -2);
            lua_settable(L, LUA_GLOBALSINDEX);
        }
        lua_pushstring(L, f.name);
        lua_pushlightuserdata(L, &mHost);
        lua_pushcclosure(L, f.function, 1);
        lua_settable(L, -3);
        lua_pop(L, 1);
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

bool MissionScript::CallGlobal(const char* name, int arguments, int results) {
    lua_State* L = mVm.State();
    lua_pushstring(L, name);
    lua_gettable(L, LUA_GLOBALSINDEX);
    if (arguments > 0) lua_insert(L, -1 - arguments);
    if (lua_pcall(L, arguments, results, 0) != 0) {
        LogError("mission %s: %s", name, lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    return true;
}

bool MissionScript::CanSave() {
    if (!CallGlobal("__cansave", 0, 1)) return false;
    lua_State* L = mVm.State();
    const bool can = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return can;
}

bool MissionScript::SaveState(std::string& stage, std::string& state) {
    if (!CallGlobal("__savestate", 0, 2)) return false;
    lua_State* L = mVm.State();
    stage = lua_isstring(L, -2) ? lua_tostring(L, -2) : "";
    state = lua_isstring(L, -1) ? lua_tostring(L, -1) : "{}";
    lua_pop(L, 2);
    return true;
}

bool MissionScript::PrepareResume(const std::string& stage, const std::string& state) {
    lua_State* L = mVm.State();
    lua_pushstring(L, "__resume");
    lua_pushstring(L, stage.c_str());
    lua_settable(L, LUA_GLOBALSINDEX);
    lua_pushstring(L, state.c_str());
    if (!CallGlobal("__restorestate", 1, 1)) return false;
    const bool ok = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    if (!ok) LogError("mission: the saved state could not be read");
    return ok;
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

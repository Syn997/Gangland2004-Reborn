// SPDX-License-Identifier: GPL-3.0-or-later
// script/original_api.cpp - see original_api.h
//
// Each function below names the original call it implements and its arguments as the original scripts
// pass them (read from their bytecode). "x, y" are the original's ground coordinates = Reborn's x, z.
#include "script/original_api.h"

#include "core/log.h"
#include "core/localization.h"
#include "core/random.h"
#include "core/strings.h"
#include "game/city/building_cost_map.h"
#include "game/city/guard_posts.h"
#include "game/characters/character_library.h"
#include "game/economy/economy.h"
#include "game/families/family.h"
#include "game/economy/goods.h"
#include "game/world/speech.h"
#include "game/city/level.h"
#include "game/world/world.h"
#include "script/original_runtime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace reborn {

namespace {

// The character type names of gangland.exe (table at 0x6904dc): the scripts compare what character.gettype gives
// with these ("HOODLUMLEADER", "FBIAGENT"); Reborn's types are named after their folders ("HOODLUM_LEADER").
std::string OriginalTypeName(const std::string& id) {
    static const char* const kNames[] = {
        "GUNMAN", "HENCHMAN", "BOUNCER", "STREETGIRL", "NPCSTOREMANAGER", "MARIO", "MARIO_1", "MARIO_2", "FAMILYHENCHMAN",
        "LAWYER", "SEDUCTRESS", "NPCBOSS", "ASSASSIN", "BOMBER", "SNIPER", "THIEF", "INFILTRATOR", "STOREMANAGER",
        "CHIEFOFPOLICE", "CONSTRUCTIONWORKER", "HOODLUM", "HOODLUMLEADER", "STREETCOP", "FBIAGENT", "PRIEST",
        "CIVILIAN_FEMALE", "CIVILIAN_MALE", "PROSPECT", "NEWSPAPERBOY", "SPOUSE", "BOYLAWYER", "GIRLSEDUCTRESS",
        "BOYENFORCER", "DISTILLER", "CROUPIER", "DANCER", "LOANSHARK", "COLLECTER", "SUPERBOUNCER", "BODYGUARD",
        "BLACKWIDOW", "BAZOOKAUNIT", "NINJA", "ANGELO", "SONNY", "ROMANO", "BLACKBOSS", "CHINESEBOSS", "COLUMBIANBOSS",
        "JAPANESEBOSS", "JEWISHBOSS", "RUSSIANBOSS", "SICILIANBOSS", "BUSINESSMAN", "SPOUSESEDUCTIVE",
        "SPOUSEINTELLECTUAL", "SPOUSESPORTY", "SUPERNINJA", "BLACKPRIEST", "RECEPTIONIST", "HEAVYSTOREMANAGER",
        "PROSTITUTE", "SECURITYGUARD", "FAKECOP"};
    const std::string upper = ToUpper(id);
    std::string joined = upper;
    joined.erase(std::remove(joined.begin(), joined.end(), '_'), joined.end());
    for (const char* name : kNames)
        if (upper == name) return upper;
    for (const char* name : kNames)
        if (joined == name) return joined;
    return upper;
}

// ------------------------------------------------------------------------------------------ helpers

struct ApiContext {
    OriginalApi* api;
    OriginalRuntime* runtime;
};

OriginalApi& Api(lua_State* L) { return *static_cast<ApiContext*>(lua_touserdata(L, lua_upvalueindex(1)))->api; }
OriginalHost& Host(lua_State* L) { return Api(L).Host(); }
World& W(lua_State* L) { return Host(L).HostWorld(); }
const Level& Lv(lua_State* L) { return Host(L).HostLevel(); }

Random& Rng(lua_State* L) { return Api(L).random; }

/// The family set by the last family.* call (world.familysetup does not name it).
int& CurrentFamily(lua_State* L) { return Api(L).currentFamily; }

/// Numbers may arrive as strings (arg[0] is a string in the original too).
bool ToInt(lua_State* L, int index, int& out) {
    if (lua_isnumber(L, index)) {
        out = (int)lua_tonumber(L, index);
        return true;
    }
    return false;
}

ScriptFamily* FamilyArg(lua_State* L, int index) {
    int id;
    if (!ToInt(L, index, id)) return nullptr;
    std::vector<ScriptFamily>& families = Host(L).HostFamilies();
    for (ScriptFamily& f : families)
        if (f.id == id) {
            CurrentFamily(L) = id;
            return &f;
        }
    return nullptr;
}

Agent* UnitArg(lua_State* L, int index) {
    int id;
    if (!ToInt(L, index, id) || id <= 0) return nullptr;
    return W(L).FindAgent(id);
}

Business* BusinessArg(lua_State* L, int index) {
    int id;
    Economy* economy = Host(L).HostEconomy();
    if (!economy || !ToInt(L, index, id)) return nullptr;
    return economy->OfBuilding(id);
}

std::string StringArg(lua_State* L, int index) { return lua_isstring(L, index) ? lua_tostring(L, index) : ""; }

/// A list for Lua: index 0, 1, 2 ...
void PushList(lua_State* L, const std::vector<int>& ids) {
    lua_newtable(L);
    for (size_t i = 0; i < ids.size(); ++i) {
        lua_pushnumber(L, ids[i]);
        lua_rawseti(L, -2, (int)i);
    }
}

int PushIdOrNil(lua_State* L, int id) {
    if (id <= 0) lua_pushnil(L);
    else lua_pushnumber(L, id);
    return 1;
}

int PushBuildingOrNil(lua_State* L, int building) {
    if (building < 0) lua_pushnil(L);
    else lua_pushnumber(L, building);
    return 1;
}

int PushFamilyOrNil(lua_State* L, int family) {
    if (family < 0) lua_pushnil(L);
    else lua_pushnumber(L, family);
    return 1;
}

std::string KindOf(const Business& b) { return BusinessKindName(b.kind); }

/// "ARMS_DEALER_1" -> "ARMSDEALER_1", "POLICESTATION_FRONT" -> "POLICESTATION"
std::string TypeOf(const Business& b) { return OriginalApi::BuildingTypeName(b.frontPart->type); }

/// "BUILDING_TYPE_ARMSDEALER_1" -> "ARMSDEALER_1": a few scripts spell the type with the constant's prefix.
std::string BareName(const std::string& name, const char* prefix) {
    const std::string upper = ToUpper(Trim(name));
    return StartsWith(upper, prefix) ? upper.substr(std::string(prefix).size()) : upper;
}

bool BusinessMatches(const Business& b, const std::string& kind, const std::string& type, int notExtortedBy,
                     int notOwnedBy) {
    if (!kind.empty() && KindOf(b) != BareName(kind, "BUILDING_KIND_")) return false;
    if (!type.empty() && TypeOf(b) != BareName(type, "BUILDING_TYPE_")) return false;
    if (notExtortedBy >= 0 && b.extortioner == notExtortedBy) return false;
    if (notOwnedBy >= 0 && b.owner == notOwnedBy) return false;
    return true;
}

int OptFamily(lua_State* L, int index) {
    int id;
    return ToInt(L, index, id) ? id : -1;
}

Vec3 BusinessPoint(lua_State* L, const Business& b) {
    Vec3 p;
    Lv(L).BuildingToWorld(b.front, 5, 5, p);   // the original measures from building coordinates (5, 5)
    return p;
}

/// `group`: the character joins the capo's group (the player controls it); otherwise he is one of the
/// family's soldiers (the boss's household, guards ...).
void JoinFamily(lua_State* L, ScriptFamily& f, Agent& a, bool group) {
    a.family = f.id;
    a.team = f.id == 0 ? (group || a.id == f.F().capo ? Team::Player : Team::Ally) : Team::Enemy;
    a.stationary = false;
    if (std::find(f.F().members.begin(), f.F().members.end(), a.id) == f.F().members.end()) f.F().members.push_back(a.id);
    if (group && std::find(f.F().group.begin(), f.F().group.end(), a.id) == f.F().group.end()) f.F().group.push_back(a.id);
    (void)L;
}

// ------------------------------------------------------------------------------------------ mm / fw

int MmCdebug(lua_State* L) {
    LogInfo("original script: %s", StringArg(L, 1).c_str());
    return 0;
}

int FwGetGameTime(lua_State* L) {
    lua_pushnumber(L, Host(L).HostTime() * 1000.0);
    return 1;
}

int FwLocalize(lua_State* L) {
    // fw.localize(text, category, arg1, arg2 ...) -> the text in the copy's language (data/locale/*.lcl, the English
    // text is the key) with %1, %2 ... replaced
    std::string text = GetLocalization().Get(lua_isstring(L, 2) ? lua_tostring(L, 2) : "", StringArg(L, 1));
    const int args = lua_gettop(L);
    for (int i = args; i >= 3; --i) {   // %10 before %1
        const std::string key = "%" + std::to_string(i - 2);
        const std::string value = lua_isstring(L, i) ? lua_tostring(L, i) : "";
        for (size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + value.size()))
            text.replace(at, key.size(), value);
    }
    lua_pushstring(L, text.c_str());
    return 1;
}

int FwOnScreenMessage(lua_State* L) {
    // fw.onscreenmessage(family, text)
    Host(L).HostMessage(OptFamily(L, 1), StringArg(L, 2));
    return 0;
}

int FwRand(lua_State* L) {
    lua_pushnumber(L, Rng(L).Next01());
    return 1;
}

int FwFormatSeconds(lua_State* L) {
    const int seconds = std::max(0, (int)luaL_checknumber(L, 1));
    char text[32];
    std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
    lua_pushstring(L, text);
    return 1;
}

int FwAutosave(lua_State* L) {
    // fw.autosave(slot, title, picture)
    Host(L).HostAutosave(StringArg(L, 2));
    return 0;
}

int FwStringToUserdata(lua_State* L) {
    // the original turns arg[0] back into its family userdata; Reborn's handles are numbers
    if (lua_isnumber(L, 1)) lua_pushnumber(L, lua_tonumber(L, 1));
    else lua_pushvalue(L, 1);
    return 1;
}

int FwUserdataToString(lua_State* L) {
    if (lua_isnumber(L, 1)) lua_pushstring(L, std::to_string((long long)lua_tonumber(L, 1)).c_str());
    else lua_pushstring(L, StringArg(L, 1).c_str());
    return 1;
}

int FwStartScript(lua_State* L) {
    // fw.startscript(path, family, arguments ...)
    std::vector<std::string> args;
    for (int i = 3; i <= lua_gettop(L); ++i) args.push_back(StringArg(L, i));
    Host(L).HostStartScript(StringArg(L, 1), OptFamily(L, 2), args);
    return 0;
}

int FwSetObjective(lua_State* L) {
    // fw.setobjective(family, text ...)
    Host(L).HostDescription(OptFamily(L, 1), StringArg(L, 2));
    return 0;
}

int FwSplashScreen(lua_State* L) {
    // fw.splashscreen(picture, headline, text, music): the order every call in the chapters and challenges uses
    // (their string constants: picture, headline, story text, music; music may be left out)
    Host(L).HostSplash(StringArg(L, 1), StringArg(L, 3), StringArg(L, 4), StringArg(L, 2));
    return 0;
}

int FwEndGame(lua_State* L) {
    Host(L).HostLevelEnd(true, "");
    return 0;
}

std::set<std::string>& WorldStateTags(lua_State* L) { return Api(L).worldStateTags; }
int FwDefineWsTag(lua_State* L) {
    WorldStateTags(L).insert(StringArg(L, 1));
    return 0;
}

int FwIsWsTagDefined(lua_State* L) {
    lua_pushboolean(L, WorldStateTags(L).count(StringArg(L, 1)) != 0);
    return 1;
}

// ------------------------------------------------------------------------------------------ mission

int MissionGetLastEvent(lua_State* L) {
    // mission.getlastevent(family) -> the oldest event not read yet ("StartMission" ...), nil if none
    ScriptFamily* f = FamilyArg(L, 1);
    if (!f || f->events.empty()) return 0;
    lua_pushstring(L, f->events.front().c_str());
    f->events.pop_front();
    return 1;
}

int MissionShowOkCloseDialog(lua_State* L) {
    // mission.showokclosedialog(family, text, picture): a job offer
    Host(L).HostBossDialog(OptFamily(L, 1), StringArg(L, 2), true);
    return 0;
}

int MissionShowCloseDialog(lua_State* L) {
    // mission.showclosedialog(family, text, ?)
    Host(L).HostBossDialog(OptFamily(L, 1), StringArg(L, 2), false);
    return 0;
}

int MissionAcceptMission(lua_State* L) {
    if (ScriptFamily* f = FamilyArg(L, 1)) f->events.push_back("StartMission");
    return 0;
}

int MissionEndMission(lua_State* L) {
    if (ScriptFamily* f = FamilyArg(L, 1)) f->events.push_back("MissionComplete");
    return 0;
}

int MissionEndScript(lua_State* L) {
    Host(L).HostJobEnded(OptFamily(L, 1));
    return 0;
}

int MissionSetDescription(lua_State* L) {
    // mission.setdescription(family, short text, long text, ?)
    if (ScriptFamily* f = FamilyArg(L, 1)) f->description = StringArg(L, 2);
    Host(L).HostDescription(OptFamily(L, 1), StringArg(L, 2));
    return 0;
}

int MissionLockEdge(lua_State* L) {
    // mission.lockedge(family, edge name) (0x5a3c20): the edge of the family's boss graph is not taken any more
    if (FamilyArg(L, 1) && lua_isstring(L, 2)) Host(L).HostLockEdge(OptFamily(L, 1), StringArg(L, 2), true);
    return 0;
}

int MissionUnlockEdge(lua_State* L) {
    // mission.unlockedge(family, edge name) (0x5a3d80): a locked edge ("Locked = true" in _bossgraph.ini) opens
    if (FamilyArg(L, 1) && lua_isstring(L, 2)) Host(L).HostLockEdge(OptFamily(L, 1), StringArg(L, 2), false);
    return 0;
}

int MissionInjectNode(lua_State* L) {
    // mission.injectnode(family, script, guard script, extra arguments, weight) (0x5a4700): all five checked, then
    // EventEngine::injectDynamicNode (0x5a2dc0) - a job after the current one (reactive_1_protect_prospect.lua)
    if (!FamilyArg(L, 1) || !lua_isstring(L, 2) || !lua_isstring(L, 3) || !lua_isstring(L, 4) || !lua_isnumber(L, 5))
        return 0;
    Host(L).HostInjectJob(OptFamily(L, 1), StringArg(L, 2), StringArg(L, 3), StringArg(L, 4), (float)lua_tonumber(L, 5));
    return 0;
}

int MissionRegisterContract(lua_State*) { return 0; }   // the contract marker is set by charactercmd.setcontract

int MissionSetWarMode(lua_State* L) {
    LogInfo("original script: family %d is at war", OptFamily(L, 1));
    return 0;
}

int MissionAddBuildingMarker(lua_State* L) {
    int building;
    if (ToInt(L, 2, building)) Host(L).HostBuildingMarker(OptFamily(L, 1), building, true);
    return 0;
}

int MissionRemoveBuildingMarker(lua_State* L) {
    int building;
    if (ToInt(L, 2, building)) Host(L).HostBuildingMarker(OptFamily(L, 1), building, false);
    return 0;
}

// ------------------------------------------------------------------------------------------ family

int FamilyGetFamilies(lua_State* L) {
    std::vector<int> ids;
    for (const ScriptFamily& f : Host(L).HostFamilies()) ids.push_back(f.id);
    lua_newtable(L);   // family 0 is a valid family: push the numbers themselves
    for (size_t i = 0; i < ids.size(); ++i) {
        lua_pushnumber(L, ids[i]);
        lua_rawseti(L, -2, (int)i);
    }
    return 1;
}

int FamilyGetPlayerInfo(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    lua_newtable(L);
    lua_pushstring(L, "ai");
    lua_pushboolean(L, f && f->F().ai);
    lua_settable(L, -3);
    lua_pushstring(L, "name");
    lua_pushstring(L, f ? f->F().name.c_str() : "");
    lua_settable(L, -3);
    // milestone 10: the capo's character type and the colour of the player slot (0x586720: type, coloridx)
    if (f && !f->F().capoType.empty()) {
        lua_pushstring(L, "type");
        lua_pushstring(L, f->F().capoType.c_str());
        lua_settable(L, -3);
    }
    lua_pushstring(L, "coloridx");
    lua_pushnumber(L, f ? f->F().color : 0);
    lua_settable(L, -3);
    return 1;
}

int FamilyUseMoney(lua_State* L) {
    // family.usemoney(family, amount) -> true and the money is spent, or false when the family has too little
    ScriptFamily* f = FamilyArg(L, 1);
    const int amount = (int)luaL_checknumber(L, 2);
    const bool ok = f && amount >= 0 && f->Money() >= amount;
    if (ok) f->Money() -= amount;
    lua_pushboolean(L, ok);
    return 1;
}

int FamilyGetCapo(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    return PushIdOrNil(L, f ? f->F().capo : 0);
}

int FamilySetCapo(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    Agent* a = UnitArg(L, 2);
    if (f && a) {
        f->F().capo = a->id;
        JoinFamily(L, *f, *a, true);
    }
    return 0;
}

int FamilyGetCaposottos(lua_State* L) {
    // the leaders under the capo (0x585150: the five slots that are taken)
    ScriptFamily* f = FamilyArg(L, 1);
    std::vector<int> ids;
    if (f)
        for (int id : f->F().caposottos)
            if (id) ids.push_back(id);
    PushList(L, ids);
    return 1;
}

int FamilyGetKillCount(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    lua_pushnumber(L, f ? f->F().kills : 0);
    return 1;
}

int FamilyGetMoney(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    lua_pushnumber(L, f ? f->Money() : 0);
    return 1;
}

int FamilyAddMoney(lua_State* L) {
    // family.addmoney(family, amount, ?)
    // family.addmoney(family, amount, force): without force the family's boss mode decides how much it
    // keeps (FUN_004f3ed0; rewards pass force, as Give_MoneyAndXP does)
    ScriptFamily* f = FamilyArg(L, 1);
    if (!f) return 0;
    int amount = (int)luaL_checknumber(L, 2);
    if (amount > 0 && !lua_toboolean(L, 3)) {
        Family share;
        share.bossMode = f->F().bossMode;
        amount = share.Share(amount);
    }
    if (amount > 0) {
        f->jobPaid += amount;
        const int repeated = std::min(amount, f->replayCredit);   // already paid before the game was saved
        f->replayCredit -= repeated;
        amount -= repeated;
    }
    f->Money() += amount;
    return 0;
}

// Milestone Q.10: the family's bullets (Family+0x148; Lua 0x584f50 getcurrentammopool, 0x586120 setammopool)
int FamilyGetCurrentAmmoPool(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    lua_pushnumber(L, f ? f->F().bulletPool : 0);
    return 1;
}

int FamilySetAmmoPool(lua_State* L) {
    // family.setammopool(family, pool): 0 normal, 1 dum-dum, 2 explosive bullets
    ScriptFamily* f = FamilyArg(L, 1);
    const int pool = (int)luaL_checknumber(L, 2);
    if (f && pool >= 0 && pool < 3) f->F().bulletPool = pool;
    return 0;
}

int FamilyGetAmmoPoolValue(lua_State* L) {
    // family.getammopoolvalue(family, pool): the stock of that pool
    ScriptFamily* f = FamilyArg(L, 1);
    const int pool = (int)luaL_checknumber(L, 2);
    lua_pushnumber(L, f && pool >= 0 && pool < 6 ? f->Ammo()[pool] : 0);
    return 1;
}

int FamilyAddAmmo(lua_State* L) {
    // family.addammo(family, pool, amount)
    ScriptFamily* f = FamilyArg(L, 1);
    const int pool = (int)luaL_checknumber(L, 2);
    if (!f || pool < 0 || pool >= 6) return 0;
    int amount = (int)luaL_checknumber(L, 3);
    if (amount > 0) {
        f->jobAmmoPaid[pool] += amount;
        const int repeated = std::min(amount, f->replayAmmoCredit[pool]);
        f->replayAmmoCredit[pool] -= repeated;
        amount -= repeated;
    }
    f->Ammo()[pool] = std::max(0, f->Ammo()[pool] + amount);
    return 0;
}

int FamilyAddMember(lua_State* L) {
    // family.addmember (family, character): joins the capo's group - while the family's leaders can command one
    // more man (0x586db0); else he stays what he was (the map setups add him as a soldier first)
    ScriptFamily* f = FamilyArg(L, 1);
    Agent* a = UnitArg(L, 2);
    if (f && a && Host(L).HostLeaders(f->id).CanAddMan()) JoinFamily(L, *f, *a, true);
    return 0;
}

int FamilyAddSuperUnitMember(lua_State* L) {
    // family.addsuperunitmember (family, character): a specialist joins the group, at most 8 (0x586eb0)
    ScriptFamily* f = FamilyArg(L, 1);
    Agent* a = UnitArg(L, 2);
    if (f && a && Host(L).HostLeaders(f->id).CanAddSuperUnit()) JoinFamily(L, *f, *a, true);
    return 0;
}

int FamilyAddSoldier(lua_State* L) {
    // family.addsoldier(family, character): one of the family's soldiers
    ScriptFamily* f = FamilyArg(L, 1);
    Agent* a = UnitArg(L, 2);
    if (f && a) JoinFamily(L, *f, *a, false);
    return 0;
}

int FamilyCanAddMember(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    lua_pushboolean(L, f && Host(L).HostLeaders(f->id).CanAddMan());
    return 1;
}

int FamilyGetSoldiers(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    std::vector<int> ids;
    if (f)
        for (int id : f->F().members)
            if (const Agent* a = W(L).FindAgent(id); a && a->alive && id != f->F().capo && id != f->F().bossId) ids.push_back(id);
    PushList(L, ids);
    return 1;
}

int FamilyBusinesses(lua_State* L, bool owned) {
    ScriptFamily* f = FamilyArg(L, 1);
    std::vector<int> ids;
    if (Economy* economy = Host(L).HostEconomy(); economy && f)
        for (const Business& b : economy->Businesses())
            if ((owned ? b.owner : b.extortioner) == f->id) ids.push_back(b.front);
    PushList(L, ids);
    return 1;
}
// --- goods (game/economy/goods.h): family.getresourceamount / useresource / getliquor / addliquor / useliquor /
// getavailableresourcetypes / getworkers, world.getresourceunitdescription
int FamilyGetResourceAmount(lua_State* L) {
    // family.getresourceamount(family, "LIQUOR") (0x5870d0)
    ScriptFamily* f = FamilyArg(L, 1);
    const int type = goods::Parse(StringArg(L, 2));
    lua_pushnumber(L, f && goods::Valid(type) ? f->F().goods[(size_t)type] : 0);
    return 1;
}

int FamilyUseResource(lua_State* L) {
    // family.useresource(family, "LIQUOR", amount) (0x587170): only if there is enough
    ScriptFamily* f = FamilyArg(L, 1);
    const int type = goods::Parse(StringArg(L, 2));
    const int amount = (int)luaL_optnumber(L, 3, 0);
    const bool done = f && goods::Valid(type) && f->F().goods[(size_t)type] >= amount;
    if (done) f->F().goods[(size_t)type] -= amount;
    lua_pushboolean(L, done);
    return 1;
}

int FamilyGetLiquor(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    lua_pushnumber(L, f ? f->F().goods[goods::kLiquor] : 0);
    return 1;
}

int FamilyAddLiquor(lua_State* L) {
    // family.addliquor(family, amount) (0x585cd0)
    if (ScriptFamily* f = FamilyArg(L, 1)) f->F().goods[goods::kLiquor] += (int)luaL_optnumber(L, 2, 0);
    return 0;
}

int FamilyUseLiquor(lua_State* L) {
    // family.useliquor(family, amount) (0x585d80)
    ScriptFamily* f = FamilyArg(L, 1);
    const int amount = (int)luaL_optnumber(L, 2, 0);
    const bool done = f && f->F().goods[goods::kLiquor] >= amount;
    if (done) f->F().goods[goods::kLiquor] -= amount;
    lua_pushboolean(L, done);
    return 1;
}

int FamilyGetAvailableResourceTypes(lua_State* L) {
    // the map's goods by name, from index 0, and n = their number (0x586ff0)
    lua_newtable(L);
    int n = 0;
    if (Economy* economy = Host(L).HostEconomy())
        for (int type : economy->AvailableGoods()) {
            lua_pushstring(L, goods::Name(type));
            lua_rawseti(L, -2, n++);
        }
    lua_pushstring(L, "n");
    lua_pushnumber(L, n);
    lua_settable(L, -3);
    return 1;
}

int FamilyGetWorkers(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    std::vector<int> ids;
    if (Economy* economy = Host(L).HostEconomy(); economy && f)
        for (const Business& b : economy->Businesses())
            if (b.owner == f->id || (b.owner == kNoFamily && b.extortioner == f->id))
                for (int id : b.workers) ids.push_back(id);
    PushList(L, ids);
    return 1;
}

int WorldGetResourceUnitDescription(lua_State* L) {
    // world.getresourceunitdescription("FOOD") -> "PACKETS" (0x58caa0)
    lua_pushstring(L, goods::Unit(goods::Parse(StringArg(L, 1))));
    return 1;
}

int FamilyGetOwnedBuildings(lua_State* L) { return FamilyBusinesses(L, true); }
int FamilyGetExtortedBuildings(lua_State* L) { return FamilyBusinesses(L, false); }

int FamilyGetWantedLevel(lua_State* L) {
    lua_pushnumber(L, 0);   // no police yet
    return 1;
}

int FamilySetBossMode(lua_State* L) {
    if (ScriptFamily* f = FamilyArg(L, 1)) f->F().bossMode = ParseBossMode(StringArg(L, 2));
    return 0;
}

// family.makealliance(a, b) / family.breakalliance(a, b) (gangland.exe's family table, used from chapter 5 on):
// allied families do not fight each other (game/families/family_relations.h)
int FamilyMakeAlliance(lua_State* L) {
    int a, b;
    if (ToInt(L, 1, a) && ToInt(L, 2, b)) W(L).Relations().SetAllied(a, b, true);
    return 0;
}

int FamilyBreakAlliance(lua_State* L) {
    int a, b;
    if (ToInt(L, 1, a) && ToInt(L, 2, b)) W(L).Relations().SetAllied(a, b, false);
    return 0;
}

int FamilyGetBossMode(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    // the engine answers "noboss", "all", "partial" or "war" (FUN_00584e90)
    lua_pushstring(L, ToLower(BossModeName(f ? f->F().bossMode : BossMode::All)).c_str());
    return 1;
}

int FamilySetSpouse(lua_State* L) {
    // family.setspouse(family, character): the map setup's setupSpouse gives a family its wife
    ScriptFamily* f = FamilyArg(L, 1);
    Agent* a = UnitArg(L, 2);
    if (!f || !a) return 0;
    f->F().spouse = a->id;
    Host(L).HostSetSpouse(f->id, a->id);
    return 0;
}

int FamilyGetSpouse(lua_State* L) {
    // family.getspouse(family) -> spouse (nil: none), married (the chapters 12 - 14 check both)
    ScriptFamily* f = FamilyArg(L, 1);
    bool married = false;
    int id = f ? Host(L).HostGetSpouse(f->id, married) : 0;
    if (!id && f && f->F().spouse) {
        const Agent* a = W(L).FindAgent(f->F().spouse);
        if (a && a->alive) id = f->F().spouse, married = true;
    }
    PushIdOrNil(L, id);
    lua_pushboolean(L, id && married);
    return 2;
}

int FamilyGetCapoChildren(lua_State* L) {
    // family.getcapochildren(family) -> the capo's children (chapter 5's child objective)
    ScriptFamily* f = FamilyArg(L, 1);
    PushList(L, f ? Host(L).HostCapoChildren(f->id) : std::vector<int>{});
    return 1;
}

int FamilyWin(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    if (f) f->won = true;
    if (f && f->id == 0) Host(L).HostLevelEnd(true, lua_isstring(L, 2) ? lua_tostring(L, 2) : "");
    return 0;
}

int FamilyLose(lua_State* L) {
    ScriptFamily* f = FamilyArg(L, 1);
    if (f) f->lost = true;
    if (f && f->id == 0) Host(L).HostLevelEnd(false, lua_isstring(L, 2) ? lua_tostring(L, 2) : "");
    return 0;
}

// ------------------------------------------------------------------------------------------ character

int CharGetPosition(lua_State* L) {
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    lua_pushnumber(L, a->position.x);
    lua_pushnumber(L, a->position.z);
    return 2;
}

int CharGetLife(lua_State* L) {
    Agent* a = UnitArg(L, 1);
    lua_pushnumber(L, a && a->alive ? a->health : 0);
    return 1;
}

int CharIsActive(lua_State* L) {
    Agent* a = UnitArg(L, 1);
    lua_pushboolean(L, a && a->alive);
    return 1;
}

int CharGetType(lua_State* L) {
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    lua_pushstring(L, OriginalTypeName(a->type->Id()).c_str());
    return 1;
}

int CharGetUiName(lua_State* L) {
    // character.getuiname(type name) -> "Henchman" (the scripts pass string.upper(character.gettype(c)));
    // a character works too
    if (lua_type(L, 1) == LUA_TSTRING) {
        const std::string typeName = lua_tostring(L, 1);
        CharacterType* type = GetCharacters().Get(typeName);
        std::string name = type ? type->Stats().uiName : "";
        if (name.empty()) name = ToUpper(typeName.substr(0, 1)) + ToLower(typeName.substr(1));
        lua_pushstring(L, name.c_str());
        return 1;
    }
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    const std::string& uiName = a->type->Stats().uiName;
    lua_pushstring(L, uiName.empty() ? a->name.c_str() : uiName.c_str());
    return 1;
}

int CharGetFamily(lua_State* L) {
    Agent* a = UnitArg(L, 1);
    return PushFamilyOrNil(L, a ? Economy::FamilyOf(*a) : -1);
}

int CharGetVisualType(lua_State* L) {
    // the character type the model shows ("BOYLAWYER", "BLACKBOSS" ... - chapter 5, the challenges)
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    lua_pushstring(L, ToUpper(a->Look()->Id()).c_str());
    return 1;
}

int CharIsSuperUnit(lua_State* L) {
    // character.issuperunit(type name): assassin, sniper ... (character types 0x16-0x23)
    lua_pushboolean(L, leaders::IsSuperUnit(StringArg(L, 1)));
    return 1;
}

// ------------------------------------------------------------------------------------------ charactercmd

std::set<int>& Contracts(lua_State* L) { return Api(L).contracts; }

int CmdSetContract(lua_State* L) {
    // charactercmd.setcontract(character, on, reward, family)
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    const bool on = lua_toboolean(L, 2) != 0;
    if (on) Contracts(L).insert(a->id);
    else Contracts(L).erase(a->id);
    Host(L).HostContract(a->id, on);
    return 0;
}

int CmdHasContract(lua_State* L) {
    Agent* a = UnitArg(L, 1);
    lua_pushboolean(L, a && Contracts(L).count(a->id));
    return 1;
}

int CmdRemoveContract(lua_State* L) {
    if (Agent* a = UnitArg(L, 1)) {
        Contracts(L).erase(a->id);
        Host(L).HostContract(a->id, false);
    }
    return 0;
}

int CmdNothing(lua_State*) { return 0; }

int CmdSetAvailableToUnitManager(lua_State* L) {
    // charactercmd.setavailabletounitmanager(character, on): an AI family's managers may (not) send him
    // (the map setups keep their seated guards out of it)
    if (Agent* a = UnitArg(L, 1)) a->aiAvailable = lua_toboolean(L, 2) != 0;
    return 0;
}

int CmdAddCombatXp(lua_State* L) {
    // charactercmd.addcombatxp(character, xp): experience for a leader (heroes, heirs; 0x584680)
    Agent* a = UnitArg(L, 1);
    if (a && a->alive && leaders::CanLead(a->type)) W(L).AddXp(*a, (float)luaL_checknumber(L, 2));
    return 0;
}

int CharGetLevel(lua_State* L) {
    // character.getlevel(character): his level, 0-based like the original (0x582870)
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    lua_pushnumber(L, a->level);
    return 1;
}

int WorldWinLoseCheckOtherFamilies(lua_State* L) {
    // world.winlose_checkotherfamilies(on) (FUN_0058c330: world+0xE4)
    Api(L).checkOtherFamilies = lua_toboolean(L, 1) != 0;
    return 0;
}

int WorldWinLoseCheckSafehouseLost(lua_State* L) {
    // world.winlose_checksafehouselost(on) (FUN_0058c390: world+0xE5)
    Api(L).checkSafehouseLost = lua_toboolean(L, 1) != 0;
    return 0;
}

/// The engine's weapon numbers (the name table at 0x68c5d0 in gangland.exe; 0 = none).
const char* const kWeaponByNumber[] = {
    "NONE", "DYNAMITE", "HANDGRENADE", "HANDGUN", "HANDGUNSCOPE", "HANDGUN2X", "HANDGUN2XSCOPE", "SHOTGUN",
    "SHOTGUNDOUBLEBARRELED", "TOMMYGUN", "TOMMYGUNSILENCER", "TOMMYGUN2X", "TOMMYGUN2XSILENCER", "BODYSACK",
    "PEPPERSPRAY", "ACIDSPRAY", "SUITCASE", "SEMIHANDGUN", "SEMIHANDGUNSCOPE", "SEMIHANDGUN2X", "WOODENBOX",
    "MEDICKIT", "SNIPERRIFLE", "SNIPERRIFLESCOPE", "SNIPERRIFLESCOPESILENCER", "BASEBALLBAT", "BASEBALLBAT_STUN",
    "BASEBALLBATSPIKED", "BASEBALLBATSPIKED_STUN", "NEWSPAPER_MALE", "NEWSPAPER_FEMALE", "NEWSPAPER_NEWSPAPERBOY",
    "SEDUCE", "FIST", "FIST_STUN", "DERRINGER", "BAZOOKA", "CALCULATOR", "UZI", "NINJASAI", "NINJAFIST", "POISON",
    "GASGRENADE", "BATON", "KNIFE"};

int CmdSetWeapon(lua_State* L) {
    // charactercmd.setweapon(character, weapon): a number of the engine's table (3 = HANDGUN) or a name
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    std::string id;
    if (lua_type(L, 2) == LUA_TNUMBER) {
        const int n = (int)lua_tonumber(L, 2);
        if (n < 0 || n >= (int)(sizeof kWeaponByNumber / sizeof *kWeaponByNumber)) return 0;
        id = n == 0 ? "" : kWeaponByNumber[n];
    } else {
        id = ToUpper(StringArg(L, 2));
        if (id == "NONE") id.clear();
    }
    W(L).GiveWeapon(*a, id);
    if (!id.empty() && !a->weapon) LogWarn("original API: weapon %s not found", id.c_str());
    return 0;
}

int CmdSetPosition(lua_State* L) {
    // charactercmd.setposition(character, x, y)
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    W(L).PlaceAgent(*a, Vec3((float)luaL_checknumber(L, 2), 0, (float)luaL_checknumber(L, 3)));   // off furniture and walls
    return 0;
}

int CmdSetDirection(lua_State* L) {
    // charactercmd.setdirection([family,] character, NORTH | SOUTH | EAST | WEST): the map setups give the family
    // first (setupNPCBoss: "0, 352, EAST" - milestone Q.11: Reborn took the family's number for the character and
    // turned a civilian), the missions leave it out
    const bool withFamily = lua_gettop(L) >= 3;
    Agent* a = UnitArg(L, withFamily ? 2 : 1);
    if (!a) return 0;
    const std::string d = ToUpper(StringArg(L, withFamily ? 3 : 2));
    a->yaw = d == "WEST" ? kPi * 0.5f : d == "EAST" ? -kPi * 0.5f : d == "SOUTH" ? kPi : 0.f;
    return 0;
}

int CmdSetName(lua_State* L) {
    if (Agent* a = UnitArg(L, 1)) a->name = StringArg(L, 2);
    return 0;
}

int CmdSetNpcBossControlled(lua_State* L) {
    // charactercmd.setnpcbosscontrolled(character, on): the character works for the family's NPC boss (his
    // household and guards - lualib's hireSoldier sets it for every man it hires), not in the player's group.
    // The family's boss is its NPCBOSS (character type 0x0E in gangland.exe).
    Agent* a = UnitArg(L, 1);
    if (!a) return 0;
    for (ScriptFamily& f : Host(L).HostFamilies())
        if (std::find(f.F().members.begin(), f.F().members.end(), a->id) != f.F().members.end() &&
            ToUpper(a->type->Id()) == "NPCBOSS") {
            f.F().bossId = a->id;
            f.F().bossIsNpc = lua_toboolean(L, 2) != 0;
        }
    return 0;
}

int CmdInOffice(lua_State* L) {
    // charactercmd.inoffice(family, character, building): the boss works at the building's work point
    Agent* a = UnitArg(L, 2);
    int building;
    if (!a || !ToInt(L, 3, building)) return 0;
    const Level& level = Lv(L);
    Vec3 point;
    int office = building;
    if (!level.BusinessWorkPoint(building, point, &office)) return 0;
    const Vec3 centre = level.Buildings()[office].centre;
    Vec3 toRoom(centre.x - point.x, 0, centre.z - point.z);
    toRoom = toRoom * (1.f / std::max(0.001f, Length(toRoom)));
    a->path.clear();
    a->pathIndex = 0;
    a->position = Vec3(point.x + toRoom.x * 0.75f, a->position.y, point.z + toRoom.z * 0.75f);
    a->yaw = std::atan2(toRoom.x, toRoom.z);
    // the original's own place for him: the work spot of the office's cost map (bit 2: his chair behind the desk),
    // facing the desk ("workzone") - the IN_OFFICE animation sits him down there
    for (int id : {office, building, level.BuildingPartner(building)}) {
        if (id < 0) continue;
        const LevelBuilding& part = level.Buildings()[id];
        BuildingCostMap costMap;
        Vec3 chair, desk;
        if (!costMap.Load(part) || !costMap.WorkSpot(chair)) continue;
        chair = BuildingCostMap::ToWorld(part, chair);
        a->position = Vec3(chair.x, a->position.y, chair.z);
        if (level.LayerBoxCentre(id, "workzone", desk)) {
            const Vec3 toDesk(desk.x - chair.x, 0, desk.z - chair.z);   // facing = (-sin yaw, -cos yaw)
            a->yaw = std::atan2(-toDesk.x, -toDesk.z);
        }
        LogInfo("inoffice: %s sits in building %d at %.1f, %.1f", a->name.c_str(), id, chair.x, chair.z);
        break;
    }
    W(L).SitDown(*a);   // on his chair: nobody pushes him off, nobody walks through him
    return 0;
}

int CmdCharacterClick(lua_State* L) {
    // charactercmd.characterclick(family, character, target, ?): like the player's right click
    Agent* a = UnitArg(L, 2);
    Agent* target = UnitArg(L, 3);
    if (!a || !target) return 0;
    if (Economy::FamilyOf(*target) != Economy::FamilyOf(*a) && target->team != Team::Civilian)
        W(L).Attack(*a, *target, true);
    else
        W(L).MoveTo(*a, target->position, false);
    return 0;
}

int CmdPositionClick(lua_State* L) {
    // charactercmd.positionclick(family, character, x, y, run)
    Agent* a = UnitArg(L, 2);
    if (a) W(L).MoveTo(*a, Vec3((float)luaL_checknumber(L, 3), 0, (float)luaL_checknumber(L, 4)), lua_toboolean(L, 5) != 0);
    return 0;
}

int CmdFortify(lua_State* L) {
    // charactercmd.fortify(family, character, building) (gangland.exe 0x5840a0: a guard order in a building of
    // the family): he guards a spot inside it (a business) or its door, and returns there after fights
    Agent* a = UnitArg(L, 2);
    int building;
    if (!a || !ToInt(L, 3, building)) return 0;
    // milestone Q.11: a free defend spot at its windows first, then a spot inside the business, then its door
    // (game/city/guard_posts.h)
    GuardPost post;
    if (!FindGuardPost(W(L), Lv(L), Host(L).HostEconomy(), building, *a, post)) return 0;
    if (post.hasYaw && Host(L).HostTime() < 1.f) {   // the map's setup: he is at his window from the start
        a->path.clear();
        a->pathIndex = 0;
        a->position = Vec3(post.spot.x, a->position.y, post.spot.z);
    }
    W(L).Guard(*a, post.spot);
    if (post.hasYaw) {
        a->hasPostYaw = true;
        a->postYaw = post.yaw;
        a->yaw = a->postYaw;
    }
    return 0;
}

int CmdUseSecondaryWeapon(lua_State* L) {
    // charactercmd.usesecondaryweapon(family, character) (0x583b80: family command 0x1D): the secondary attack on
    if (Agent* a = UnitArg(L, 2)) W(L).SetSecondary(*a, true);
    return 0;
}

int CmdPatrolClick(lua_State* L) {
    // charactercmd.patrolclick(family, character, x, y, run) (0x583f50: patrol order 0x1A): he patrols between
    // where he stands and x, y
    Agent* a = UnitArg(L, 2);
    if (a && lua_isnumber(L, 3) && lua_isnumber(L, 4))
        W(L).Patrol(*a, Vec3((float)lua_tonumber(L, 3), 0, (float)lua_tonumber(L, 4)), lua_toboolean(L, 5) != 0);
    return 0;
}

// ------------------------------------------------------------------------------------------ building

int BldBuildingToWorld(lua_State* L) {
    int building;
    Vec3 p;
    if (!ToInt(L, 1, building) || !Lv(L).BuildingToWorld(building, (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3), p))
        return 0;
    lua_pushnumber(L, p.x);
    lua_pushnumber(L, p.z);
    return 2;
}

int BldGetBusinessKind(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    if (!b) return 0;
    lua_pushstring(L, KindOf(*b).c_str());
    return 1;
}

int BldGetType(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    if (!b) return 0;
    lua_pushstring(L, TypeOf(*b).c_str());
    return 1;
}

int BldGetUiName(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    if (!b) return 0;
    lua_pushstring(L, b->Name().c_str());
    return 1;
}

int BldGetOwner(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    return PushFamilyOrNil(L, b ? b->owner : -1);
}

int BldGetExtortioner(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    return PushFamilyOrNil(L, b ? b->extortioner : -1);
}

int BldGetStoreManager(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    if (!b) return 0;
    const Agent* m = W(L).FindAgent(b->storeManagerId);
    return PushIdOrNil(L, m && m->alive ? m->id : 0);
}

int BldGetCost(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    lua_pushnumber(L, b ? b->Cost() : 0);
    return 1;
}

int BldHasBack(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    lua_pushboolean(L, b && b->back >= 0);
    return 1;
}

int BldGetSizes(lua_State* L) {
    // building.getsizes(building) -> width, depth of the front, depth of the back (tiles)
    Business* b = BusinessArg(L, 1);
    if (!b) return 0;
    const LevelBuilding& front = Lv(L).Buildings()[b->front];
    const int width = std::min(front.tilesX, front.tilesZ), depth = std::max(front.tilesX, front.tilesZ);
    int backDepth = 0;
    if (b->back >= 0) {
        const LevelBuilding& back = Lv(L).Buildings()[b->back];
        backDepth = std::max(back.tilesX, back.tilesZ);
    }
    lua_pushnumber(L, width);
    lua_pushnumber(L, depth);
    lua_pushnumber(L, backDepth);
    return 3;
}

int BldGetCharactersInside(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    std::vector<int> ids;
    if (b)
        for (const Agent& a : W(L).Agents()) {
            if (!a.alive || a.InVehicle()) continue;
            if (Lv(L).InsideBuilding(b->front, a.position) || (b->back >= 0 && Lv(L).InsideBuilding(b->back, a.position)))
                ids.push_back(a.id);
        }
    PushList(L, ids);
    return 1;
}

int BldCanBeOwned(lua_State* L) {
    Business* b = BusinessArg(L, 1);
    lua_pushboolean(L, b && b->CanBeOwned());
    return 1;
}

int CmdBuildingBuy(lua_State* L) {
    // buildingcmd.buildingbuy(building, family)
    Business* b = BusinessArg(L, 1);
    int family;
    if (b && ToInt(L, 2, family)) Host(L).HostEconomy()->SetOwner(*b, family);
    return 0;
}

int CmdBuildingSell(lua_State* L) {
    if (Business* b = BusinessArg(L, 1)) Host(L).HostEconomy()->SetOwner(*b, kNoFamily);
    return 0;
}

int CmdStartExtortion(lua_State* L) {
    // buildingcmd.startextortion(building, family, share percent)
    Business* b = BusinessArg(L, 1);
    int family;
    if (b && ToInt(L, 2, family)) Host(L).HostEconomy()->StartExtortion(*b, family, (int)luaL_optnumber(L, 3, 25));
    return 0;
}

// ------------------------------------------------------------------------------------------ util

std::vector<Business*> FindBusinesses(lua_State* L, float x, float y, float radius, const std::string& kind,
                                      const std::string& type, int notExtortedBy, int notOwnedBy) {
    std::vector<std::pair<float, Business*>> found;
    if (Economy* economy = Host(L).HostEconomy())
        for (Business& b : economy->Businesses()) {
            if (!BusinessMatches(b, kind, type, notExtortedBy, notOwnedBy)) continue;
            const Vec3 p = BusinessPoint(L, b);
            const float d = DistanceXZ(p, Vec3(x, 0, y));
            if (d <= radius) found.emplace_back(d, &b);
        }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Business*> result;
    for (const auto& f : found) result.push_back(f.second);
    return result;
}

int UtilGetNearestBuilding(lua_State* L) {
    // util.getnearestbuilding(x, y, business kind, building type, not extorted by, not owned by)
    const std::vector<Business*> found = FindBusinesses(L, (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
                                                        1e9f, StringArg(L, 3), StringArg(L, 4), OptFamily(L, 5),
                                                        OptFamily(L, 6));
    if (found.empty()) return 0;
    lua_pushnumber(L, found.front()->front);
    return 1;
}

int UtilGetBuildingsInRange(lua_State* L) {
    // util.getbuildingsinrange(x, y, radius, business kind, building type, not extorted by, not owned by)
    std::vector<int> ids;
    for (Business* b : FindBusinesses(L, (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
                                      (float)luaL_checknumber(L, 3), StringArg(L, 4), StringArg(L, 5), OptFamily(L, 6),
                                      OptFamily(L, 7)))
        ids.push_back(b->front);
    PushList(L, ids);
    return 1;
}

std::vector<int> NearestUnits(lua_State* L, float x, float y, int count, bool civilians, int family,
                              const std::string& type) {
    std::vector<std::pair<float, int>> found;
    Economy* economy = Host(L).HostEconomy();
    for (const Agent& a : W(L).Agents()) {
        if (!a.alive || a.InVehicle()) continue;
        if (civilians) {
            if (a.team != Team::Civilian || a.stationary || a.police || a.Muscle()) continue;   // shop staff, customers, recruits, cops, muscle
            if (economy && (economy->ManagedBy(a.id) || economy->HiringAt(a.id))) continue;
            if (Contracts(L).count(a.id)) continue;
        } else {
            if (Economy::FamilyOf(a) != family) continue;
            if (!type.empty() && OriginalTypeName(a.type->Id()) != OriginalTypeName(type)) continue;
        }
        found.emplace_back(DistanceXZ(a.position, Vec3(x, 0, y)), a.id);
    }
    std::sort(found.begin(), found.end());
    std::vector<int> ids;
    for (size_t i = 0; i < found.size() && (int)i < count; ++i) ids.push_back(found[i].second);
    return ids;
}

int UtilGetNearestCivilian(lua_State* L) {
    // util.getnearestcivilian(x, y, family, visual type)
    const std::vector<int> ids = NearestUnits(L, (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), 1, true, -1, "");
    return PushIdOrNil(L, ids.empty() ? 0 : ids.front());
}

int UtilGetNearestCivilians(lua_State* L) {
    // util.getnearestcivilians(x, y, count, family, visual type)
    PushList(L, NearestUnits(L, (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), (int)luaL_checknumber(L, 3),
                             true, -1, ""));
    return 1;
}

int UtilGetNearestMafioso(lua_State* L) {
    // util.getnearestmafioso(x, y, family, type) -> character
    const std::vector<int> ids = NearestUnits(L, (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), 1, false,
                                              OptFamily(L, 3), StringArg(L, 4));
    return PushIdOrNil(L, ids.empty() ? 0 : ids.front());
}

int UtilGetNearestMafiosos(lua_State* L) {
    // util.getnearestmafiosos(x, y, count, family, type)
    PushList(L, NearestUnits(L, (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), (int)luaL_checknumber(L, 3),
                             false, OptFamily(L, 4), StringArg(L, 5)));
    return 1;
}

int UtilGetPathfindingDistance(lua_State* L) {
    // util.getpathfindingdistance(x1, y1, x2, y2)
    const float dx = (float)(luaL_checknumber(L, 3) - luaL_checknumber(L, 1));
    const float dy = (float)(luaL_checknumber(L, 4) - luaL_checknumber(L, 2));
    lua_pushnumber(L, std::sqrt(dx * dx + dy * dy));
    return 1;
}

// ------------------------------------------------------------------------------------------ map / world / sound

int MapGetMapPoints(lua_State* L) {
    // map.getmappoints(layer) -> x, y, z, angle per point, from index 0
    const std::vector<FmpMapPoint> points = Lv(L).Map().MapPoints(StringArg(L, 1));
    lua_newtable(L);
    int i = 0;
    for (const FmpMapPoint& p : points)
        for (float v : {p.x, p.y, p.z, p.angle}) {
            lua_pushnumber(L, v);
            lua_rawseti(L, -2, i++);
        }
    // 0x58a130 also sets n = the count (table.getn: the challenges' setups check the start positions with it)
    lua_pushstring(L, "n");
    lua_pushnumber(L, i);
    lua_settable(L, -3);
    return 1;
}

int MapGetNearestAccessible(lua_State* L) {
    // map.getnearestaccessible(x, y) -> x, y of the nearest place somebody can stand (the map setups put the
    // starting points of the families there)
    const Vec3 p = W(L).Nav().NearestWalkable(Vec3((float)luaL_checknumber(L, 1), 0, (float)luaL_checknumber(L, 2)), 30.f);
    lua_pushnumber(L, p.x);
    lua_pushnumber(L, p.z);
    return 2;
}

int MapGetSize(lua_State* L) {
    lua_pushnumber(L, Lv(L).WidthMetres());
    lua_pushnumber(L, Lv(L).DepthMetres());
    return 2;
}

int MapGetBuilding(lua_State* L) {
    // map.getbuilding(x, y) -> the business standing there
    Economy* economy = Host(L).HostEconomy();
    if (!economy) return 0;
    const Business* b = economy->At(Vec3((float)luaL_checknumber(L, 1), 0, (float)luaL_checknumber(L, 2)));
    return PushBuildingOrNil(L, b ? b->front : -1);
}

int MapIsExploredBy(lua_State* L) {
    lua_pushboolean(L, 1);
    return 1;
}

// ------------------------------------------------------------------------------------------ the campaign's missing calls
// (milestone 12: every chapter's scripts; the bindings' addresses are in gangland.exe's Lua tables 0x673e00 ...)

int WorldActivateVehicle(lua_State* L) {
    // world.activatevehicle(type, yaw, x, y[, family]) -> vehicle (0x58bcf0: World::ActivateVehicle, the family owns it)
    const int family = lua_gettop(L) >= 5 ? OptFamily(L, 5) : -1;
    const int id = Host(L).HostActivateVehicle(StringArg(L, 1), (float)luaL_optnumber(L, 2, 0), (float)luaL_checknumber(L, 3),
                                               (float)luaL_checknumber(L, 4), family);
    return PushIdOrNil(L, id);
}

int FamilyGetVehicles(lua_State* L) {
    // family.getvehicles(family) -> the family's cars
    const int family = OptFamily(L, 1);
    std::vector<int> ids;
    for (const Car& c : W(L).Cars())
        if (c.family == family && family >= 0) ids.push_back(c.id);
    PushList(L, ids);
    return 1;
}

int FwIsVehicleValid(lua_State* L) {
    int id;
    lua_pushboolean(L, ToInt(L, 1, id) && W(L).FindCar(id) != nullptr && !W(L).FindCar(id)->wrecked);   // a burnt-out wreck is gone
    return 1;
}

int FwGetVehiclePosition(lua_State* L) {
    int id;
    const Car* car = ToInt(L, 1, id) ? W(L).FindCar(id) : nullptr;
    if (!car) return 0;
    lua_pushnumber(L, car->vehicle.position.x);
    lua_pushnumber(L, car->vehicle.position.z);
    return 2;
}

int MapIsWatchedBy(lua_State* L) {
    // map.iswatchedby(family, x, y) (0x5892d0): the map tile there is in sight of the family's men right now.
    // Reborn: one of its men (alive, not in a car) stands within his sight range of the point.
    constexpr float kSight = 30.f;   // the men's FindVisibleEnemy reach (World)
    const int family = OptFamily(L, 1);
    const Vec3 at((float)luaL_checknumber(L, 2), 0, (float)luaL_checknumber(L, 3));
    bool seen = false;
    for (const Agent& a : W(L).Agents())
        if (a.alive && Economy::FamilyOf(a) == family && DistanceXZ(a.position, at) < kSight) {
            seen = true;
            break;
        }
    lua_pushboolean(L, seen);
    return 1;
}

int CmdHireCop(lua_State* L) {
    // buildingcmd.hirecop(police station[, fbi]) -> a STREETCOP (or FBIAGENT) at the station (0x581d00)
    int building;
    Vec3 door;
    if (!ToInt(L, 1, building) || !Lv(L).BuildingEntrance(building, door)) return 0;
    const bool fbi = lua_gettop(L) >= 2 && lua_toboolean(L, 2);
    Agent* cop = W(L).Spawn(fbi ? "FBIAGENT" : "STREETCOP", Team::Civilian, door);
    if (!cop) return 0;
    cop->police = true;
    return PushIdOrNil(L, cop->id);
}

int BldAddBuildingMarker(lua_State* L) {
    // building.addbuildingmarker(family, building): the green arrows over it for that family (0x582110)
    int building;
    if (ToInt(L, 2, building)) Host(L).HostBuildingMarker(OptFamily(L, 1), building, true);
    return 0;
}

int BldRemoveBuildingMarker(lua_State* L) {
    int building;
    if (ToInt(L, 2, building)) Host(L).HostBuildingMarker(OptFamily(L, 1), building, false);
    return 0;
}

int BldWorldToBuilding(lua_State* L) {
    // building.worldtobuilding(building, x, y) -> x, y in the building's coordinates (0x581200)
    int building;
    float x, y;
    if (!ToInt(L, 1, building) ||
        !Lv(L).WorldToBuilding(building, Vec3((float)luaL_checknumber(L, 2), 0, (float)luaL_checknumber(L, 3)), x, y))
        return 0;
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int CharIsMafioso(lua_State* L) {
    // character.ismafioso(character) (0x582db0): one of the families' men - not a civilian, cop or store muscle
    const Agent* a = UnitArg(L, 1);
    lua_pushboolean(L, a && Economy::FamilyOf(*a) >= 0 && !a->police);
    return 1;
}

int FamilySetAlliedBossScript(lua_State* L) {
    // family.setalliedbossscript(family, script) (0x586b50): talking to that family's capo runs the script
    const int family = OptFamily(L, 1);
    if (family >= 0) Api(L).alliedBossScripts[family] = StringArg(L, 2);
    return 0;
}

int CmdTalk(lua_State* L) {
    // charactercmd.talk / character.talk(family, character, event[, listener]) (0x583890 / 0x583990 -> 0x5838a0):
    // he says speech event `event` (data/text/speech/NN.ini; (int) of the number); without one his greeting
    if (Agent* a = UnitArg(L, 2)) {
        const int event = lua_isnumber(L, 3) ? (int)lua_tonumber(L, 3) : speech::kBossGreets;
        LogInfo("script: %s says speech event %d", a->name.c_str(), event);
        W(L).Say(*a, event, true);
    }
    return 0;
}

int FwAddSpKey(lua_State* L) {
    // fw.addspkey(key, value) (0x588670): a single player key, kept with the game
    Api(L).spKeys[StringArg(L, 1)] = StringArg(L, 2);
    return 0;
}

int FwGetSpKey(lua_State* L) {
    // fw.getspkey(key) -> the value, nil if there is none (0x588860)
    const auto it = Api(L).spKeys.find(StringArg(L, 1));
    if (it == Api(L).spKeys.end() || it->second.empty()) return 0;
    lua_pushstring(L, it->second.c_str());
    return 1;
}

int FwDeleteSpKey(lua_State* L) {
    Api(L).spKeys.erase(StringArg(L, 1));
    return 0;
}

// ------------------------------------------------------------------------------------------ the challenges' calls
// (milestone 12: the twelve challenge maps of singleplayer.ini)

int CharGetState(lua_State* L) {
    // character.getstate(character) (0x582b90): the name of what he does now - Reborn's reading of his animation
    const Agent* a = UnitArg(L, 1);
    const char* state = "IDLING";
    if (!a || !a->alive) state = "DEAD";
    else if (a->reloading && a->oneShotPlaying) state = "RELOADING";
    else if (a->targetId && a->oneShotPlaying) state = "ATTACKING";
    else if (a->IsMoving()) state = a->running ? "RUNNING" : "WALKING";
    lua_pushstring(L, state);
    return 1;
}

int CharGetHitPoints(lua_State* L) {
    // character.gethitpoints(character) (0x582be0): his type's HitPoints
    const Agent* a = UnitArg(L, 1);
    lua_pushnumber(L, a ? a->maxHealth : 0);
    return 1;
}

int CharIsInStealthMode(lua_State* L) {
    const Agent* a = UnitArg(L, 1);
    lua_pushboolean(L, a && a->hidden);
    return 1;
}

int CmdHeal(lua_State* L) {
    // charactercmd.heal(family, character[, amount]): back to full health (Reborn: or by the amount)
    if (Agent* a = UnitArg(L, 2); a && a->alive) {
        const float amount = lua_isnumber(L, 3) ? (float)lua_tonumber(L, 3) : a->maxHealth;
        a->health = std::min(a->maxHealth, a->health + amount);
    }
    return 0;
}

int CmdUsePrimaryWeapon(lua_State* L) {
    // charactercmd.useprimaryweapon(family, character) (0x583ac0: command 0x1c)
    if (Agent* a = UnitArg(L, 2); a && a->secondary) W(L).SetSecondary(*a, false);
    return 0;
}

int CmdToggleAutoAttack(lua_State* L) {
    // charactercmd.toggleautoattack(family, character) (command 0x1E): he holds his fire / attacks by himself again
    if (Agent* a = UnitArg(L, 2)) {
        a->holdFire = !a->holdFire;
        if (a->holdFire && !a->orderedAttack) a->targetId = 0;
    }
    return 0;
}

int MapIsVisible(lua_State* L) {
    // map.isvisible(character, x, y) (0x589b00): the point is within his sight range and in his line of sight
    const Agent* a = UnitArg(L, 1);
    const Vec3 at((float)luaL_checknumber(L, 2), 0, (float)luaL_checknumber(L, 3));
    lua_pushboolean(L, a && DistanceXZ(a->position, at) <= a->type->Stats().visualRange + 1.f && W(L).Nav().LineOfSight(a->position, at));
    return 1;
}

int FamilySetAutoAttack(lua_State* L) {
    // family.setautoattack(family, on) (0x5862a0)
    const int family = OptFamily(L, 1);
    if (family >= 0) W(L).SetAutoAttack(family, lua_toboolean(L, 2) != 0);
    return 0;
}

int WorldSpawnAmmoPack(lua_State* L) {
    // world.spawnammopack(x, y, pool 0 .. pool 4[, money]) (0x58c090): an ammunition box that stays until taken
    std::array<int, 6> contents{};
    for (int i = 0; i < 5; ++i) contents[(size_t)i] = (int)luaL_optnumber(L, 3 + i, 0);
    const int money = (int)luaL_optnumber(L, 8, 0);
    const int id = W(L).AddPack(Vec3((float)luaL_checknumber(L, 1), 0, (float)luaL_checknumber(L, 2)), contents, money);
    return PushIdOrNil(L, id);
}

int WorldSpawnMagicPack(lua_State* L) {
    // world.spawnmagicpack(x, y, model, script, argument) (0x58c1c0): picked up, it runs the script
    const int id = W(L).AddPack(Vec3((float)luaL_checknumber(L, 1), 0, (float)luaL_checknumber(L, 2)), {}, 0,
                                StringArg(L, 3), StringArg(L, 4), StringArg(L, 5));
    return PushIdOrNil(L, id);
}

int WorldAddUnlockedSuperUnit(lua_State* L) {
    // world.addunlockedsuperunit(?, type) (0x58c3f0): the profile may use this super unit from now on
    Api(L).unlockedSuperUnits.insert(ToUpper(StringArg(L, 2)));
    return 0;
}

int WorldActivateCharacter(lua_State* L) {
    // world.activatecharacter(type, building, visual type) -> a new character at the building's door
    // (scripts usually place him with setposition afterwards; without a building: the middle of the map)
    Vec3 at(Lv(L).WidthMetres() * 0.5f, 0, Lv(L).DepthMetres() * 0.5f);
    int building;
    Vec3 door;
    if (ToInt(L, 2, building) && Lv(L).BuildingEntrance(building, door)) at = door;
    Agent* a = W(L).Spawn(StringArg(L, 1), Team::Civilian, at);
    if (!a) {
        LogWarn("original script: no character type %s", StringArg(L, 1).c_str());
        return 0;
    }
    a->stationary = true;
    if (lua_isstring(L, 3)) {
        a->visualType = ToUpper(StringArg(L, 3));
        World::SetLook(*a, a->visualType);
    }
    return PushIdOrNil(L, a->id);
}

int WorldFamilySetup(lua_State* L) {
    // world.familysetup(x, y, ?): the family being set up gets its capo (and his gang) at x, y
    ScriptFamily* f = nullptr;
    for (ScriptFamily& family : Host(L).HostFamilies())
        if (family.id == CurrentFamily(L)) f = &family;
    if (!f) return 0;
    const Vec3 at((float)luaL_checknumber(L, 1), 0, (float)luaL_checknumber(L, 2));
    Agent* capo = W(L).Spawn(f->F().ai ? "HOODLUM_LEADER" : "HERO", f->F().ai ? Team::Enemy : Team::Player, at, 0);
    if (!capo) return 0;
    f->F().capo = capo->id;
    capo->xp = Host(L).HostCapoStartXp(f->id);   // the hero's experience from the chapters before (0x509140)
    JoinFamily(L, *f, *capo, true);
    capo->selected = !f->F().ai;
    return 0;
}

int WorldEndOfLevel(lua_State* L) {
    Host(L).HostLevelEnd(lua_toboolean(L, 1) != 0 || lua_isnoneornil(L, 1), "");
    return 0;
}

int SoundPlayUiSound(lua_State* L) {
    // sound.playuisound(family, path)
    if (OptFamily(L, 1) <= 0) Host(L).HostSound(StringArg(L, 2));
    return 0;
}

int UiGetUiPlayer(lua_State* L) {
    // ui.getuiplayer() -> the family at this screen (always the human player's, family 0)
    lua_pushnumber(L, 0);
    return 1;
}

int UiSelectCharacter(lua_State* L) {
    // ui.selectcharacter(character): select one of your units
    int id;
    if (ToInt(L, 1, id)) Host(L).HostSelect(id);
    return 0;
}

int UiAddBlueAlert(lua_State* L) {
    // ui.addbluealert(x, y)
    Host(L).HostAlert((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2));
    return 0;
}

int UiLookAt(lua_State* L) {
    // ui.lookat(x, y)
    Host(L).HostLookAt((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2));
    return 0;
}

int UiShowMinimap(lua_State* L) {
    // ui.showminimap(on)
    Host(L).HostShowMinimap(lua_isnoneornil(L, 1) || lua_toboolean(L, 1) != 0);
    return 0;
}

int UiStartVisualTimer(lua_State* L) {
    // ui.startvisualtimer(milliseconds, countup: 0 | 1)
    Host(L).HostTimer(true, (float)luaL_checknumber(L, 1), lua_isnumber(L, 2) && lua_tonumber(L, 2) == 1);
    return 0;
}

int UiStopVisualTimer(lua_State* L) {
    Host(L).HostTimer(false, 0, false);
    return 0;
}

int CharIsMoving(lua_State* L) {
    // character.ismoving(c)
    Agent* a = UnitArg(L, 1);
    lua_pushboolean(L, a && a->alive && a->IsMoving());
    return 1;
}

int CharPathDone(lua_State* L) {
    // character.pathdone(c): the character has walked its whole path (or has none)
    Agent* a = UnitArg(L, 1);
    lua_pushboolean(L, !a || !a->IsMoving());
    return 1;
}

int CharGoalReached(lua_State* L) {
    // character.goalreached(c): ... and stands where the path was going (not stopped half way)
    Agent* a = UnitArg(L, 1);
    lua_pushboolean(L, a && !a->IsMoving() && (a->path.empty() || DistanceXZ(a->position, a->path.back()) < 1.5f));
    return 1;
}

int CharIsAutoAttacking(lua_State* L) {
    // character.isautoattacking(c): fighting a target he picked himself (not ordered to)
    Agent* a = UnitArg(L, 1);
    lua_pushboolean(L, a && a->alive && a->targetId != 0 && !a->orderedAttack);
    return 1;
}

int CmdDamage(lua_State* L) {
    // charactercmd.damage(c, amount): the task force scripts kill stuck units with 9999
    if (Agent* a = UnitArg(L, 1); a && a->alive) W(L).Hurt(*a, (float)luaL_checknumber(L, 2));
    return 0;
}

int CmdSetTaskForceIndex(lua_State*) {
    // charactercmd.settaskforceindex(c, index): bookkeeping of the original's AI; nothing to do here
    return 0;
}

int MapHasLineOfSight(lua_State* L) {
    // map.haslineofsight(x1, y1, x2, y2)
    const Vec3 a((float)luaL_checknumber(L, 1), 1.4f, (float)luaL_checknumber(L, 2));
    const Vec3 b((float)luaL_checknumber(L, 3), 1.4f, (float)luaL_checknumber(L, 4));
    lua_pushboolean(L, W(L).Nav().LineOfSight(a, b));
    return 1;
}

int BuildingGetBuildings(lua_State* L) {
    // building.getbuildings(...) -> every business building
    std::vector<int> ids;
    if (Economy* economy = Host(L).HostEconomy())
        for (const Business& b : economy->Businesses()) ids.push_back(b.front);
    PushList(L, ids);
    return 1;
}

int BuildingIsOutsideDoor(lua_State* L) {
    // building.isoutsidedoor(b, x, y): (x, y) is at the building's street door
    int id;
    Vec3 door;
    const bool at = ToInt(L, 1, id) && Lv(L).BuildingEntrance(id, door) &&
                    DistanceXZ(door, Vec3((float)luaL_checknumber(L, 2), 0, (float)luaL_checknumber(L, 3))) < 2.5f;
    lua_pushboolean(L, at);
    return 1;
}

int FamilyCanAddSuperUnit(lua_State* L) {
    // family.canaddsuperunit(f): fewer than 8 specialists (0x587230)
    ScriptFamily* f = FamilyArg(L, 1);
    lua_pushboolean(L, f && Host(L).HostLeaders(f->id).CanAddSuperUnit());
    return 1;
}

int WorldSetHeroControllableUnits(lua_State* L) {
    // world.setherocontrollableunits(family, n): the map setups give the capo the experience to command the n
    // men they start him with, at least 2 (0x58cb00)
    ScriptFamily* f = FamilyArg(L, 1);
    if (!f) return 0;
    if (Agent* capo = W(L).FindAgent(f->F().capo)) leaders::SetCapoMen(*capo, (int)luaL_checknumber(L, 2));
    return 0;
}

int WorldGetUnlockedSuperUnits(lua_State* L) {
    // world.getunlockedsuperunits() -> the super unit types the challenges unlocked (this game's and the profile's)
    lua_newtable(L);
    int i = 0;
    for (const std::string& type : Api(L).unlockedSuperUnits) {
        lua_pushstring(L, type.c_str());
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

}  // namespace

std::string OriginalApi::BuildingTypeName(const std::string& businessType) {
    std::string t = ToUpper(businessType);
    if (EndsWith(t, "_FRONT")) t.erase(t.size() - 6);
    if (StartsWith(t, "ARMS_DEALER")) t = "ARMSDEALER" + t.substr(11);
    if (StartsWith(t, "POLICESTATION")) t = "POLICESTATION";
    return t;
}

void OriginalApi::Register(lua_State* L, OriginalRuntime& runtime) {
    // the context lives as long as the Lua state (a userdata owned by the state)
    auto* context = static_cast<ApiContext*>(lua_newuserdata(L, sizeof(ApiContext)));
    context->api = this;
    context->runtime = &runtime;
    lua_pushstring(L, "__apicontext");
    lua_insert(L, -2);
    lua_settable(L, LUA_REGISTRYINDEX);

    static const struct {
        const char* table;
        const char* name;
        lua_CFunction function;
    } kFunctions[] = {
        {"mm", "cdebug", MmCdebug},
        {"fw", "getgametime", FwGetGameTime}, {"fw", "localize", FwLocalize},
        {"fw", "onscreenmessage", FwOnScreenMessage}, {"fw", "rand", FwRand},
        {"fw", "formatseconds", FwFormatSeconds}, {"fw", "autosave", FwAutosave},
        {"fw", "stringtouserdata", FwStringToUserdata}, {"fw", "userdatatostring", FwUserdataToString},
        {"fw", "startscript", FwStartScript}, {"fw", "startdeterministicscript", FwStartScript},
        {"fw", "setobjective", FwSetObjective}, {"fw", "splashscreen", FwSplashScreen},
        {"fw", "endgame", FwEndGame}, {"fw", "definewstag", FwDefineWsTag}, {"fw", "iswstagdefined", FwIsWsTagDefined},
        {"mission", "getlastevent", MissionGetLastEvent}, {"mission", "showokclosedialog", MissionShowOkCloseDialog},
        {"mission", "showclosedialog", MissionShowCloseDialog}, {"mission", "acceptmission", MissionAcceptMission},
        {"mission", "endmission", MissionEndMission}, {"mission", "endscript", MissionEndScript},
        {"mission", "setdescription", MissionSetDescription}, {"mission", "registercontract", MissionRegisterContract},
        {"mission", "setwarmode", MissionSetWarMode}, {"mission", "addbuildingmarker", MissionAddBuildingMarker},
        {"mission", "removebuildingmarker", MissionRemoveBuildingMarker}, {"mission", "injectnode", MissionInjectNode},
        {"mission", "lockedge", MissionLockEdge}, {"mission", "unlockedge", MissionUnlockEdge},
        {"family", "getfamilies", FamilyGetFamilies}, {"family", "getplayerinfo", FamilyGetPlayerInfo},
        {"family", "getcapo", FamilyGetCapo}, {"family", "setcapo", FamilySetCapo},
        {"family", "getcaposottos", FamilyGetCaposottos}, {"family", "getkillcount", FamilyGetKillCount},
        {"family", "getmoney", FamilyGetMoney}, {"family", "addmoney", FamilyAddMoney},
        {"family", "usemoney", FamilyUseMoney}, {"map", "getnearestaccessible", MapGetNearestAccessible},
        {"family", "addammo", FamilyAddAmmo}, {"family", "addmember", FamilyAddMember},
        {"family", "getcurrentammopool", FamilyGetCurrentAmmoPool}, {"family", "setammopool", FamilySetAmmoPool},
        {"family", "getammopoolvalue", FamilyGetAmmoPoolValue},
        {"family", "addsoldier", FamilyAddSoldier}, {"family", "addsuperunitmember", FamilyAddSuperUnitMember},
        {"family", "canaddmember", FamilyCanAddMember}, {"family", "getsoldiers", FamilyGetSoldiers},
        {"family", "getownedbuildings", FamilyGetOwnedBuildings},
        {"family", "getextortedbuildings", FamilyGetExtortedBuildings},
        {"family", "getwantedlevel", FamilyGetWantedLevel}, {"family", "setbossmode", FamilySetBossMode},
        {"family", "getbossmode", FamilyGetBossMode}, {"family", "setspouse", FamilySetSpouse},
        {"family", "getspouse", FamilyGetSpouse}, {"family", "getcapochildren", FamilyGetCapoChildren},
        {"family", "getavailableresourcetypes", FamilyGetAvailableResourceTypes}, {"family", "getvehicles", FamilyGetVehicles},
        {"family", "getworkers", FamilyGetWorkers}, {"family", "isallied", CharIsSuperUnit},
        {"family", "getresourceamount", FamilyGetResourceAmount}, {"family", "useresource", FamilyUseResource},
        {"family", "getliquor", FamilyGetLiquor}, {"family", "addliquor", FamilyAddLiquor},
        {"family", "useliquor", FamilyUseLiquor}, {"world", "getresourceunitdescription", WorldGetResourceUnitDescription},
        {"family", "win", FamilyWin}, {"family", "lose", FamilyLose},
        {"family", "makealliance", FamilyMakeAlliance}, {"family", "breakalliance", FamilyBreakAlliance},
        {"character", "getposition", CharGetPosition}, {"character", "getlife", CharGetLife},
        {"character", "isactive", CharIsActive}, {"character", "gettype", CharGetType},
        {"character", "getuiname", CharGetUiName}, {"character", "getfamily", CharGetFamily},
        {"character", "getvisualtype", CharGetVisualType}, {"character", "getlevel", CharGetLevel}, {"character", "issuperunit", CharIsSuperUnit},
        {"character", "hascontract", CmdHasContract},
        {"charactercmd", "setcontract", CmdSetContract}, {"charactercmd", "hascontract", CmdHasContract},
        {"charactercmd", "removecontract", CmdRemoveContract}, {"charactercmd", "addcombatxp", CmdAddCombatXp},
        {"charactercmd", "setavailabletounitmanager", CmdSetAvailableToUnitManager}, {"charactercmd", "setweapon", CmdSetWeapon},
        {"charactercmd", "setposition", CmdSetPosition}, {"charactercmd", "setdirection", CmdSetDirection},
        {"charactercmd", "setname", CmdSetName}, {"charactercmd", "setnpcbosscontrolled", CmdSetNpcBossControlled},
        {"charactercmd", "inoffice", CmdInOffice}, {"charactercmd", "characterclick", CmdCharacterClick},
        {"charactercmd", "positionclick", CmdPositionClick}, {"charactercmd", "fortify", CmdFortify},
        {"charactercmd", "patrolclick", CmdPatrolClick}, {"charactercmd", "sitdown", CmdNothing},
        {"charactercmd", "usesecondaryweapon", CmdUseSecondaryWeapon},
        {"charactercmd", "toggleautoattack", CmdToggleAutoAttack},
        {"building", "buildingtoworld", BldBuildingToWorld}, {"building", "getbusinesskind", BldGetBusinessKind},
        {"building", "gettype", BldGetType}, {"building", "getuiname", BldGetUiName},
        {"building", "getowner", BldGetOwner}, {"building", "getextortioner", BldGetExtortioner},
        {"building", "getstoremanager", BldGetStoreManager}, {"building", "getcost", BldGetCost},
        {"building", "hasback", BldHasBack}, {"building", "getsizes", BldGetSizes},
        {"building", "getcharactersinside", BldGetCharactersInside}, {"building", "canbeowned", BldCanBeOwned},
        {"buildingcmd", "buildingbuy", CmdBuildingBuy}, {"buildingcmd", "buildingsell", CmdBuildingSell},
        {"buildingcmd", "startextortion", CmdStartExtortion},
        {"util", "getnearestbuilding", UtilGetNearestBuilding}, {"util", "getbuildingsinrange", UtilGetBuildingsInRange},
        {"util", "getnearestcivilian", UtilGetNearestCivilian}, {"util", "getnearestcivilians", UtilGetNearestCivilians},
        {"util", "getnearestmafioso", UtilGetNearestMafioso}, {"util", "getnearestmafiosos", UtilGetNearestMafiosos},
        {"util", "getpathfindingdistance", UtilGetPathfindingDistance},
        {"map", "getmappoints", MapGetMapPoints}, {"map", "getsize", MapGetSize}, {"map", "getbuilding", MapGetBuilding},
        {"map", "setexploredby", CmdNothing}, {"map", "isexploredby", MapIsExploredBy},
        {"world", "activatecharacter", WorldActivateCharacter}, {"world", "familysetup", WorldFamilySetup},
        {"world", "endoflevel", WorldEndOfLevel}, {"world", "unlocklevel", CmdNothing},
        {"world", "winlose_checkotherfamilies", WorldWinLoseCheckOtherFamilies},
        {"world", "winlose_checksafehouselost", WorldWinLoseCheckSafehouseLost},
        {"sound", "playuisound", SoundPlayUiSound},
        {"ui", "getuiplayer", UiGetUiPlayer}, {"ui", "selectcharacter", UiSelectCharacter},
        {"ui", "addbluealert", UiAddBlueAlert}, {"ui", "lookat", UiLookAt}, {"ui", "showminimap", UiShowMinimap},
        {"ui", "startvisualtimer", UiStartVisualTimer}, {"ui", "stopvisualtimer", UiStopVisualTimer},
        {"character", "ismoving", CharIsMoving}, {"character", "pathdone", CharPathDone},
        {"character", "goalreached", CharGoalReached}, {"character", "isautoattacking", CharIsAutoAttacking},
        {"charactercmd", "damage", CmdDamage}, {"charactercmd", "settaskforceindex", CmdSetTaskForceIndex},
        {"map", "haslineofsight", MapHasLineOfSight}, {"building", "getbuildings", BuildingGetBuildings},
        {"building", "isoutsidedoor", BuildingIsOutsideDoor}, {"family", "canaddsuperunit", FamilyCanAddSuperUnit},
        {"world", "getunlockedsuperunits", WorldGetUnlockedSuperUnits},
        {"world", "setherocontrollableunits", WorldSetHeroControllableUnits},
        {"world", "activatevehicle", WorldActivateVehicle}, {"fw", "isvehiclevalid", FwIsVehicleValid},
        {"fw", "getvehicleposition", FwGetVehiclePosition}, {"map", "iswatchedby", MapIsWatchedBy},
        {"buildingcmd", "hirecop", CmdHireCop}, {"building", "addbuildingmarker", BldAddBuildingMarker},
        {"building", "removebuildingmarker", BldRemoveBuildingMarker}, {"building", "worldtobuilding", BldWorldToBuilding},
        {"character", "ismafioso", CharIsMafioso}, {"family", "setalliedbossscript", FamilySetAlliedBossScript},
        {"charactercmd", "talk", CmdTalk}, {"character", "talk", CmdTalk}, {"fw", "addspkey", FwAddSpKey}, {"fw", "getspkey", FwGetSpKey},
        {"fw", "deletespkey", FwDeleteSpKey},
        {"character", "getstate", CharGetState}, {"character", "gethitpoints", CharGetHitPoints},
        {"character", "isinstealthmode", CharIsInStealthMode}, {"charactercmd", "heal", CmdHeal},
        {"charactercmd", "useprimaryweapon", CmdUsePrimaryWeapon}, {"map", "isvisible", MapIsVisible},
        {"family", "setautoattack", FamilySetAutoAttack}, {"world", "spawnammopack", WorldSpawnAmmoPack},
        {"world", "spawnmagicpack", WorldSpawnMagicPack}, {"world", "addunlockedsuperunit", WorldAddUnlockedSuperUnit},
    };
    for (const auto& f : kFunctions) {
        lua_pushstring(L, f.table);
        lua_gettable(L, LUA_GLOBALSINDEX);
        if (!lua_istable(L, -1)) {
            lua_pop(L, 1);
            lua_newtable(L);
            lua_pushstring(L, f.table);
            lua_pushvalue(L, -2);
            lua_settable(L, LUA_GLOBALSINDEX);
        }
        lua_pushstring(L, f.name);
        lua_pushlightuserdata(L, context);
        lua_pushcclosure(L, f.function, 1);
        lua_settable(L, -3);
        lua_pop(L, 1);
    }
}

}  // namespace reborn

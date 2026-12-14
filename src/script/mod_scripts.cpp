// SPDX-License-Identifier: GPL-3.0-or-later
// script/mod_scripts.cpp - see mod_scripts.h
#include "script/mod_scripts.h"

#include "core/log.h"
#include "core/strings.h"
#include "script/lua_vm.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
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
    int lastWidget = 0;   // the ids of its widgets (ui.panel ...)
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

-- the widgets live in C++ (ModScripts::Widget); their click functions stay here
__uifns = {}
local function __uimake(kind, t)
    t = t or {}
    local id, err = __uinew(kind, t)
    if not id then error(err, 3) end   -- (3: the script's line that called ui.panel ...; no tail calls
                                       -- below, they would hide that line)
    if type(t.onclick) == "function" then __uifns[id] = t.onclick end
    return id
end
function ui.panel(t) local id = __uimake("panel", t) return id end
function ui.button(t) local id = __uimake("button", t) return id end
function ui.label(t) local id = __uimake("label", t) return id end
function ui.set(id, t)
    t = t or {}
    local ok, err = __uiset(id, t)
    if not ok then error(err, 2) end
    if t.onclick == false then __uifns[id] = nil
    elseif type(t.onclick) == "function" then __uifns[id] = t.onclick end
end
function ui.show(id)
    local ok, err = __uiset(id, { visible = true })
    if not ok then error(err, 2) end
end
function ui.hide(id)
    local ok, err = __uiset(id, { visible = false })
    if not ok then error(err, 2) end
end
function ui.remove(id)
    __uiremove(id)
    __uifns[id] = nil
end
function __uiclick(id)
    local fn = __uifns[id]
    if fn then __run(fn, id) end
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
int LuaSetGodMode(lua_State* L) {
    if (ModScriptHost* host = HostOf(L)) host->ModSetGodMode(lua_toboolean(L, 1) != 0);
    return 0;
}
int LuaSetInfiniteAmmo(lua_State* L) {
    if (ModScriptHost* host = HostOf(L)) host->ModSetInfiniteAmmo(lua_toboolean(L, 1) != 0);
    return 0;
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

// --- the widgets (ui.panel / ui.button / ui.label, ui.set). A bad field is not raised here (lua_error would jump
// over the C++ strings): the functions return nil and the message, and the prelude raises it at the script's line.

/// Pushes t[name]; false (and nothing pushed) when it is nil.
bool PushField(lua_State* L, int table, const char* name) {
    lua_pushstring(L, name);
    lua_gettable(L, table);
    if (!lua_isnil(L, -1)) return true;
    lua_pop(L, 1);
    return false;
}

/// The value on top of the stack as a colour: "#rrggbb", "#rrggbbaa" or {r, g, b[, a]} from 0 to 1.
bool ToColor(lua_State* L, ModScripts::Color& c) {
    c = {0, 0, 0, 1};
    if (lua_istable(L, -1)) {
        float* parts[4] = {&c.r, &c.g, &c.b, &c.a};
        bool ok = true;
        for (int i = 0; i < 4; ++i) {
            lua_rawgeti(L, -1, i + 1);
            if (lua_isnumber(L, -1)) *parts[i] = std::clamp((float)lua_tonumber(L, -1), 0.f, 1.f);
            else if (i < 3) ok = false;
            lua_pop(L, 1);
        }
        return ok;
    }
    const char* text = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
    const size_t length = std::strlen(text);
    if (text[0] != '#' || (length != 7 && length != 9)) return false;
    float* parts[4] = {&c.r, &c.g, &c.b, &c.a};
    for (size_t i = 0; 1 + 2 * i < length; ++i) {
        const char pair[3] = {text[1 + 2 * i], text[2 + 2 * i], 0};
        if (!std::isxdigit((unsigned char)pair[0]) || !std::isxdigit((unsigned char)pair[1])) return false;
        *parts[i] = (float)std::strtol(pair, nullptr, 16) / 255.f;
    }
    return true;
}

/// Sets the widget's fields from the table at `table`; the error, or "". A parent must be a panel of the same
/// script made before the widget, so the App lays the widgets out in one pass and no panel sits on itself.
std::string ApplyFields(lua_State* L, ModScripts::Script& script, int id, int table) {
    if (!lua_istable(L, table)) return "the fields go in a table: ui.button{x = 10, ...}";
    ModScripts& owner = *script.owner;
    ModScripts::Widget* w = owner.WidgetFind(script, id);
    if (!w) return "there is no widget " + std::to_string(id) + " (removed?)";
    const struct {
        const char* name;
        float* value;
    } numbers[] = {{"x", &w->x}, {"y", &w->y}, {"w", &w->w}, {"h", &w->h}, {"borderwidth", &w->borderWidth}, {"radius", &w->radius}};
    for (const auto& n : numbers)
        if (PushField(L, table, n.name)) {
            const bool ok = lua_type(L, -1) == LUA_TNUMBER;
            if (ok) *n.value = (float)lua_tonumber(L, -1);
            lua_pop(L, 1);
            if (!ok) return std::string(n.name) + " must be a number";
        }
    w->w = std::max(0.f, w->w);
    w->h = std::max(0.f, w->h);
    if (PushField(L, table, "fontsize")) {
        w->fontSize = std::clamp((int)lua_tonumber(L, -1), 8, 60);
        lua_pop(L, 1);
    }
    const struct {
        const char* name;
        std::string* value;
    } texts[] = {{"text", &w->text}, {"image", &w->image}};
    for (const auto& t : texts)
        if (PushField(L, table, t.name)) {
            const bool ok = lua_isstring(L, -1) != 0;   // (a number is shown as one)
            if (ok) *t.value = lua_tostring(L, -1);
            lua_pop(L, 1);
            if (!ok) return std::string(t.name) + " must be a string";
        }
    const struct {
        const char* name;
        ModScripts::Color* value;
    } colours[] = {{"textcolor", &w->textColor}, {"color", &w->color}, {"hovercolor", &w->hoverColor}, {"border", &w->border}};
    for (const auto& c : colours)
        if (PushField(L, table, c.name)) {
            ModScripts::Color colour;   // false: none
            const bool ok = !lua_toboolean(L, -1) || ToColor(L, colour);
            lua_pop(L, 1);
            if (!ok) return std::string(c.name) + " is not a colour: \"#rrggbb\", \"#rrggbbaa\" or {r, g, b, a} from 0 to 1";
            *c.value = colour;
        }
    if (PushField(L, table, "anchor")) {
        static const struct {
            const char* name;
            int x, y;
        } kAnchors[] = {{"topleft", 0, 0}, {"top", 1, 0},    {"topright", 2, 0},   {"left", 0, 1},
                        {"centre", 1, 1},  {"center", 1, 1}, {"right", 2, 1},      {"bottomleft", 0, 2},
                        {"bottom", 1, 2},  {"bottomright", 2, 2}};
        const std::string name = ToLower(lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 1);
        bool known = false;
        for (const auto& a : kAnchors)
            if (name == a.name) {
                w->anchorX = a.x;
                w->anchorY = a.y;
                known = true;
            }
        if (!known) return "anchor \"" + name + "\": topleft, top, topright, left, centre, right, bottomleft, bottom or bottomright";
    }
    if (PushField(L, table, "align")) {
        const std::string name = ToLower(lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 1);
        if (name == "left") w->align = 0;
        else if (name == "centre" || name == "center") w->align = 1;
        else if (name == "right") w->align = 2;
        else return "align \"" + name + "\": left, centre or right";
    }
    if (PushField(L, table, "visible")) {
        w->visible = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
    }
    if (PushField(L, table, "onclick")) {
        w->clickable = lua_isfunction(L, -1);   // (the function itself stays in Lua: __uifns)
        lua_pop(L, 1);
    }
    if (PushField(L, table, "parent")) {
        const int parent = lua_toboolean(L, -1) ? (int)lua_tonumber(L, -1) : 0;   // false: on the screen again
        lua_pop(L, 1);
        if (parent != 0) {
            const std::vector<ModScripts::Widget>& all = owner.Widgets();
            size_t self = all.size(), at = all.size();
            for (size_t i = 0; i < all.size(); ++i) {
                if (all[i].script != &script) continue;
                if (all[i].id == id) self = i;
                if (all[i].id == parent) at = i;
            }
            if (at >= self || all[at].kind != ModScripts::WidgetKind::Panel)
                return "parent " + std::to_string(parent) + " must be a panel made before widget " + std::to_string(id);
        }
        w->parent = parent;
    }
    return "";
}

/// nil and the message (the prelude raises it).
int PushFailure(lua_State* L, const std::string& message) {
    lua_pushnil(L);
    lua_pushstring(L, ("ui: " + message).c_str());
    return 2;
}

int LuaUiNew(lua_State* L) {
    ModScripts::Script* s = ScriptOf(L);
    const char* kind = luaL_checkstring(L, 1);
    const ModScripts::WidgetKind k = std::strcmp(kind, "panel") == 0    ? ModScripts::WidgetKind::Panel
                                     : std::strcmp(kind, "button") == 0 ? ModScripts::WidgetKind::Button
                                                                        : ModScripts::WidgetKind::Label;
    const int id = s->owner->WidgetAdd(*s, k);
    const std::string error = ApplyFields(L, *s, id, 2);
    if (!error.empty()) {
        s->owner->WidgetRemove(*s, id);
        return PushFailure(L, error);
    }
    lua_pushnumber(L, id);
    return 1;
}
int LuaUiSet(lua_State* L) {
    ModScripts::Script* s = ScriptOf(L);
    const std::string error = ApplyFields(L, *s, (int)luaL_checknumber(L, 1), 2);
    if (!error.empty()) return PushFailure(L, error);
    lua_pushboolean(L, 1);
    return 1;
}
int LuaUiRemove(lua_State* L) {
    ModScripts::Script* s = ScriptOf(L);
    s->owner->WidgetRemove(*s, (int)luaL_checknumber(L, 1));
    return 0;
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
        {"gang", "setgodmode", LuaSetGodMode}, {"gang", "setinfiniteammo", LuaSetInfiniteAmmo},
        {nullptr, "__uinew", LuaUiNew},        {nullptr, "__uiset", LuaUiSet},
        {nullptr, "__uiremove", LuaUiRemove},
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
    mWidgets.clear();   // (they point at the scripts)
    mRunning.clear();
    mHost = nullptr;
}

int ModScripts::WidgetAdd(Script& script, WidgetKind kind) {
    Widget w;
    w.script = &script;
    w.id = ++script.lastWidget;
    w.kind = kind;
    // a plain look of its own until the script says otherwise: dark glass with a blue edge, light text
    w.textColor = {0.92f, 0.9f, 0.86f, 1.f};
    if (kind != WidgetKind::Label) {
        w.color = {0.02f, 0.05f, 0.08f, 0.88f};
        w.border = {0.25f, 0.75f, 0.95f, 1.f};
        w.radius = kind == WidgetKind::Panel ? 6.f : 4.f;
    }
    if (kind == WidgetKind::Button) {
        w.hoverColor = {0.12f, 0.3f, 0.4f, 0.95f};
        w.align = 1;
    }
    mWidgets.push_back(std::move(w));
    return mWidgets.back().id;
}

ModScripts::Widget* ModScripts::WidgetFind(Script& script, int id) {
    for (Widget& w : mWidgets)
        if (w.script == &script && w.id == id) return &w;
    return nullptr;
}

int ModScripts::ParentIndex(size_t index) const {
    const Widget& w = mWidgets[index];
    if (w.parent == 0) return -1;
    for (size_t i = 0; i < index; ++i)   // (a parent comes first)
        if (mWidgets[i].script == w.script && mWidgets[i].id == w.parent) return (int)i;
    return -1;
}

void ModScripts::WidgetRemove(Script& script, int id) {
    // a parent comes before what is on it, so one pass in order finds the children's children too
    std::vector<int> gone{id};
    for (size_t i = 0; i < mWidgets.size();) {
        const Widget& w = mWidgets[i];
        const bool on = w.script == &script && (w.id == id || std::find(gone.begin(), gone.end(), w.parent) != gone.end());
        if (!on) {
            ++i;
            continue;
        }
        if (w.id != id) gone.push_back(w.id);
        mWidgets.erase(mWidgets.begin() + (std::ptrdiff_t)i);
    }
}

void ModScripts::WidgetClick(size_t index) {
    if (index >= mWidgets.size()) return;
    Script& script = *mWidgets[index].script;
    lua_pushnumber(script.vm.State(), mWidgets[index].id);
    Call(script, "__uiclick", 1);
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

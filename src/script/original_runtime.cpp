// SPDX-License-Identifier: GPL-3.0-or-later
// script/original_runtime.cpp - see original_runtime.h
#include "script/original_runtime.h"

#include "core/log.h"
#include "core/vfs.h"
#include "script/lua_vm.h"
#include "script/original_api.h"

#include <cstring>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace reborn {

namespace {

// Lua side of every original script's state: the coroutine driver, mm.wait / mm.include, and the
// "missing function" stubs for the engine tables.
const char* const kPrelude = R"LUA(
mm = mm or {}
function mm.wait() coroutine.yield() end
function mm.include(path)
    local chunk = __loadscript(path)
    if chunk then chunk() end
end

-- engine functions Reborn does not have yet: report once, return nothing
local function stubbed(t, name)
    setmetatable(t, { __index = function(_, key)
        local f = function() __missing(name .. "." .. key) end
        rawset(t, key, f)
        return f
    end })
end
for _, name in { "mm", "fw", "mission", "family", "character", "charactercmd", "building", "buildingcmd",
                 "util", "map", "world", "sound", "vehicle", "vehiclecmd", "minimap", "camera", "ui" } do
    _G[name] = _G[name] or {}
    stubbed(_G[name], name)
end

function __begin(chunk)
    __co = coroutine.create(chunk)
end

-- resumes the script once: returns running (bool), result (first return value), error text
function __step()
    if not __co or coroutine.status(__co) == "dead" then return false, __result end
    local ok, value = coroutine.resume(__co)
    if not ok then return false, nil, tostring(value) end
    if coroutine.status(__co) == "dead" then
        __result = value
        return false, value
    end
    return true
end
)LUA";

OriginalRuntime* RuntimeOf(lua_State* L) {
    return static_cast<OriginalRuntime*>(lua_touserdata(L, lua_upvalueindex(1)));
}

int LuaMissing(lua_State* L) {
    RuntimeOf(L)->ReportMissing(luaL_checkstring(L, 1));
    return 0;
}

int LuaLoadScript(lua_State* L) {
    // __loadscript(path) -> chunk (nil and a log line if it does not exist)
    const std::string path = LuaVm::ResolveScript(luaL_checkstring(L, 1));
    std::vector<uint8_t> bytes;
    if (!GetVfs().Read(path, bytes)) {
        LogError("original script: include %s not found", path.c_str());
        return 0;
    }
    const std::string chunkName = "@" + path;
    if (luaL_loadbuffer(L, reinterpret_cast<const char*>(bytes.data()), bytes.size(), chunkName.c_str()) != 0) {
        LogError("original script: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return 0;
    }
    return 1;
}

}  // namespace

struct OriginalRuntime::Script {
    int handle = 0;
    std::string path;
    int family = -1;
    std::unique_ptr<LuaVm> vm;
    bool done = false, failed = false, result = false;
};

OriginalRuntime::OriginalRuntime(OriginalApi& api) : mApi(api) {}
OriginalRuntime::~OriginalRuntime() = default;

int OriginalRuntime::Start(const std::string& path, int family, const std::vector<std::string>& args) {
    auto s = std::make_unique<Script>();
    s->handle = mNextHandle++;
    s->path = path;
    s->family = family;
    s->vm = std::make_unique<LuaVm>();
    lua_State* L = s->vm->State();

    // runtime helpers (upvalue: this runtime)
    for (const auto& [name, fn] : {std::pair<const char*, lua_CFunction>{"__missing", LuaMissing},
                                   std::pair<const char*, lua_CFunction>{"__loadscript", LuaLoadScript}}) {
        lua_pushstring(L, name);
        lua_pushlightuserdata(L, this);
        lua_pushcclosure(L, fn, 1);
        lua_settable(L, LUA_GLOBALSINDEX);
    }
    mApi.Register(L, *this);   // the engine tables (before the prelude adds the stubs)
    if (luaL_loadbuffer(L, kPrelude, std::strlen(kPrelude), "=original prelude") || lua_pcall(L, 0, 0, 0)) {
        LogError("original prelude: %s", lua_tostring(L, -1));
        return 0;
    }
    // arg[0] = family, arg[1..] = extra arguments
    lua_pushstring(L, "arg");
    lua_newtable(L);
    lua_pushstring(L, std::to_string(family).c_str());
    lua_rawseti(L, -2, 0);
    for (size_t i = 0; i < args.size(); ++i) {
        lua_pushstring(L, args[i].c_str());
        lua_rawseti(L, -2, (int)i + 1);
    }
    lua_settable(L, LUA_GLOBALSINDEX);

    std::string error;
    if (!s->vm->Load(path, &error)) {
        LogError("original script %s: %s", path.c_str(), error.c_str());
        return 0;
    }
    lua_pushstring(L, "__begin");
    lua_gettable(L, LUA_GLOBALSINDEX);
    lua_insert(L, -2);
    if (lua_pcall(L, 1, 0, 0) != 0) {
        LogError("original script %s: %s", path.c_str(), lua_tostring(L, -1));
        return 0;
    }
    LogInfo("original script started: %s (family %d)", path.c_str(), family);
    mScripts.push_back(std::move(s));
    return mScripts.back()->handle;
}

bool OriginalRuntime::Step(Script& s) {
    if (s.done) return false;
    lua_State* L = s.vm->State();
    lua_pushstring(L, "__step");
    lua_gettable(L, LUA_GLOBALSINDEX);
    if (lua_pcall(L, 0, 3, 0) != 0) {
        LogError("original script %s: %s", s.path.c_str(), lua_tostring(L, -1));
        lua_settop(L, 0);
        s.done = s.failed = true;
        return false;
    }
    const bool running = lua_toboolean(L, -3) != 0;
    if (!running) {
        s.done = true;
        s.result = lua_toboolean(L, -2) != 0;
        if (lua_isstring(L, -1)) {
            s.failed = true;
            LogError("original script %s stopped: %s", s.path.c_str(), lua_tostring(L, -1));
        } else {
            LogInfo("original script finished: %s", s.path.c_str());
        }
    }
    lua_settop(L, 0);
    return running;
}

bool OriginalRuntime::RunNow(const std::string& path, int family, const std::vector<std::string>& args, int maxSteps) {
    const int handle = Start(path, family, args);
    Script* s = Find(handle);
    if (!s) return false;
    for (int i = 0; i < maxSteps && Step(*s); ++i) {
    }
    const bool result = s->result && !s->failed;
    if (s->done) Stop(handle);
    return result;
}

void OriginalRuntime::Update() {
    // a script may start another one while it runs: iterate by index
    for (size_t i = 0; i < mScripts.size(); ++i) Step(*mScripts[i]);
}

void OriginalRuntime::Stop(int handle) {
    for (size_t i = 0; i < mScripts.size(); ++i)
        if (mScripts[i]->handle == handle) {
            mScripts.erase(mScripts.begin() + i);
            return;
        }
}

OriginalRuntime::Script* OriginalRuntime::Find(int handle) {
    for (auto& s : mScripts)
        if (s->handle == handle) return s.get();
    return nullptr;
}

const OriginalRuntime::Script* OriginalRuntime::Find(int handle) const {
    return const_cast<OriginalRuntime*>(this)->Find(handle);
}

bool OriginalRuntime::Running(int handle) const {
    const Script* s = Find(handle);
    return s && !s->done;
}

bool OriginalRuntime::Result(int handle) const {
    const Script* s = Find(handle);
    return s && s->result && !s->failed;
}

void OriginalRuntime::ReportMissing(const std::string& name) {
    if (mMissing.insert(name).second) LogWarn("original API: %s is not implemented yet", name.c_str());
}

}  // namespace reborn

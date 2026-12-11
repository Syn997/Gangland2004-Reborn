// SPDX-License-Identifier: GPL-3.0-or-later
// script/lua_vm.cpp - see lua_vm.h
#include "script/lua_vm.h"

#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"

#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace reborn {

namespace {

/// lua_load reads chunks through a callback; we hand over the whole buffer at once.
struct ChunkReader {
    const std::vector<uint8_t>* buffer;
    bool done = false;
};

const char* ReadChunk(lua_State*, void* userData, size_t* size) {
    auto* reader = static_cast<ChunkReader*>(userData);
    if (reader->done) {
        *size = 0;
        return nullptr;
    }
    reader->done = true;
    *size = reader->buffer->size();
    return reinterpret_cast<const char*>(reader->buffer->data());
}

}  // namespace

LuaVm::LuaVm() {
    mState = lua_open();
    // the libraries the original game opens (no io/os: scripts cannot touch the disk)
    luaopen_base(mState);
    luaopen_table(mState);
    luaopen_string(mState);
    luaopen_math(mState);
    lua_settop(mState, 0);
}

LuaVm::~LuaVm() {
    if (mState) lua_close(mState);
}

std::string LuaVm::ResolveScript(const std::string& path) {
    const std::string p = Vfs::Normalize(path);
    if (GetVfs().Exists(p)) return p;
    if (EndsWith(p, ".lua") && GetVfs().Exists(p + "c")) return p + "c";
    return p;
}

bool LuaVm::Load(const std::string& vfsPath, std::string* error) {
    const std::string path = ResolveScript(vfsPath);
    std::vector<uint8_t> bytes;
    if (!GetVfs().Read(path, bytes)) {
        if (error) *error = "not found: " + path;
        return false;
    }
    ChunkReader reader{&bytes};
    const std::string chunkName = "@" + path;   // shown in Lua error messages
    if (lua_load(mState, ReadChunk, &reader, chunkName.c_str()) != 0) {
        if (error) *error = lua_tostring(mState, -1) ? lua_tostring(mState, -1) : "load error";
        lua_pop(mState, 1);
        return false;
    }
    return true;
}

int LuaSelfTest() {
    LuaVm vm;
    int loaded = 0, failed = 0;
    for (const std::string& file : GetVfs().List("data/")) {
        if (!EndsWith(file, ".luac")) continue;
        std::string error;
        if (vm.Load(file, &error)) {
            ++loaded;
            lua_settop(vm.State(), 0);
        } else {
            ++failed;
            LogError("lua: %s", error.c_str());
        }
    }
    LogInfo("Lua 5.0 self-test: %d original scripts loaded, %d failed", loaded, failed);
    return failed;
}

}  // namespace reborn

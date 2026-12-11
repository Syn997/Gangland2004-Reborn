// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  script/lua_vm.h - Lua 5.0 host for the game's ORIGINAL compiled scripts
// =====================================================================================================
//  Gangland's missions and AI are Lua 5.0 bytecode (data/lua/*.luac, data/maps/**/*.luac). Reborn
//  ships the real Lua 5.0 (third_party/lua-5.0, patched to read the 32-bit bytecode) so those scripts
//  run unchanged. A mod can override a script by shipping a plain .lua or a .luac at the same path.
//
//  Current state: scripts load and are verified (LuaSelfTest). The game API they call (world,
//  family, charactercmd ...) is the next step and will be registered here.
// =====================================================================================================
#pragma once

#include <string>

struct lua_State;

namespace reborn {

class LuaVm {
public:
    LuaVm();
    ~LuaVm();
    LuaVm(const LuaVm&) = delete;
    LuaVm& operator=(const LuaVm&) = delete;

    /// Loads a chunk and leaves it as a function on the stack. ".lua" falls back to the shipped ".luac".
    bool Load(const std::string& vfsPath, std::string* error = nullptr);
    lua_State* State() { return mState; }

    /// "data/lua/x.lua" -> the path that exists ("data/lua/x.lua" from a mod, or "data/lua/x.luac").
    static std::string ResolveScript(const std::string& vfsPath);

private:
    lua_State* mState = nullptr;
};

/// Loads every compiled script of the installation; logs failures and returns their number.
int LuaSelfTest();

}  // namespace reborn

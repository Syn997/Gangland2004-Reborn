// Gangland Reborn - Lua 5.0 virtual machine host.
// Runs the game's ORIGINAL compiled scripts (data/lua/*.luac, data/maps/**/*.luac).
// Milestone 1: load/verify only. The game API (world, family, charactercmd, ...) comes in milestone 3.
#pragma once
#include <string>

struct lua_State;

namespace gl
{

    class LuaVm
    {
    public:
        LuaVm();
        ~LuaVm();
        // Loads a chunk (".lua" paths are mapped to the shipped ".luac"). Leaves the function on the stack if keep.
        bool Load(const std::string &vfsPath, std::string *err = nullptr);
        lua_State *State() { return L; }
        static std::string ResolveScript(const std::string &path);

    private:
        lua_State *L = nullptr;
    };

    // Loads every compiled script in the install and reports failures. Returns number of failures.
    int LuaSelfTest();

} // namespace gl

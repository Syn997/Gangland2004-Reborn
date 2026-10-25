#include "script/lua_vm.h"
#include "core/log.h"
#include "core/vfs.h"
#include <vector>

extern "C"
{
#include "lua.h"
#include "lualib.h"
#include "lauxlib.h"
}

namespace gl
{

    LuaVm::LuaVm()
    {
        L = lua_open();
        luaopen_base(L);
        luaopen_table(L);
        luaopen_string(L);
        luaopen_math(L);
        lua_settop(L, 0);
    }

    LuaVm::~LuaVm()
    {
        if (L)
            lua_close(L);
    }

    std::string LuaVm::ResolveScript(const std::string &path)
    {
        std::string p = Vfs::Normalize(path);
        if (GetVfs().Exists(p))
            return p;
        if (p.size() > 4 && p.compare(p.size() - 4, 4, ".lua") == 0 && GetVfs().Exists(p + "c"))
            return p + "c";
        return p;
    }

    namespace
    {
        struct ChunkReader
        {
            const std::vector<uint8_t> *buf;
            bool done = false;
        };
        const char *ReadChunk(lua_State *, void *ud, size_t *size)
        {
            auto *r = (ChunkReader *)ud;
            if (r->done)
            {
                *size = 0;
                return nullptr;
            }
            r->done = true;
            *size = r->buf->size();
            return (const char *)r->buf->data();
        }
    }

    bool LuaVm::Load(const std::string &vfsPath, std::string *err)
    {
        std::string p = ResolveScript(vfsPath);
        std::vector<uint8_t> buf;
        if (!GetVfs().Read(p, buf))
        {
            if (err)
                *err = "not found: " + p;
            return false;
        }
        ChunkReader r{&buf};
        std::string name = "@" + p;
        int rc = lua_load(L, ReadChunk, &r, name.c_str());
        if (rc != 0)
        {
            if (err)
                *err = lua_tostring(L, -1) ? lua_tostring(L, -1) : "load error";
            lua_pop(L, 1);
            return false;
        }
        return true;
    }

    int LuaSelfTest()
    {
        LuaVm vm;
        int ok = 0, bad = 0;
        for (auto &f : GetVfs().List("data/"))
        {
            if (f.size() < 5 || f.compare(f.size() - 5, 5, ".luac") != 0)
                continue;
            std::string err;
            if (vm.Load(f, &err))
            {
                ++ok;
                lua_settop(vm.State(), 0);
            }
            else
            {
                ++bad;
                LogError("lua: %s", err.c_str());
            }
        }
        LogInfo("Lua 5.0 self-test: %d original scripts loaded, %d failed", ok, bad);
        return bad;
    }

} // namespace gl

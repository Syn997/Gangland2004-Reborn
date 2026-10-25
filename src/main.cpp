// Gangland Reborn
//
// Usage: GanglandReborn [--game <Gangland folder>] [--scenario <file.ini>] [--level <n | data/maps/...ini>]
//                       [--hour <0-24>] [--fullscreen] [--size WxH] [--list] [--lua-test]
// Test helpers: --shot out.bmp [--screen main|scenarios|freeroam|options|loading] [--seconds S] [--click x,y]...
// Place the Reborn folder inside your Gangland installation (e.g. G:\gangland\GangLand\Reborn);
// the original game files are required.
#include "app/app.h"
#include "core/log.h"
#include "core/vfs.h"
#include "game/level.h"
#include "script/lua_vm.h"
#include <SDL.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

using namespace gl;
namespace fs = std::filesystem;

static std::string FindGameRoot(const std::string &arg)
{
    if (!arg.empty())
        return arg;
    std::vector<fs::path> candidates;
    if (char *base = SDL_GetBasePath())
    {
        candidates.push_back(fs::path(base));
        SDL_free(base);
    }
    candidates.push_back(fs::current_path());
    for (auto c : candidates)
    {
        for (int up = 0; up < 4 && !c.empty(); ++up)
        {
            std::error_code ec;
            for (auto &e : fs::directory_iterator(c, ec))
            {
                if (Vfs::Normalize(e.path().filename().string()) != "data" || !e.is_directory(ec))
                    continue;
                for (auto &f : fs::directory_iterator(e.path(), ec))
                    if (Vfs::Normalize(f.path().filename().string()) == "models.lfm")
                        return c.string();
            }
            c = c.parent_path();
        }
    }
    return {};
}

int main(int argc, char **argv)
{
    AppOptions o;
    std::string gameArg;
    bool luaTest = false, listOnly = false;
    for (int i = 1; i < argc; ++i)
    {
        std::string a = argv[i];
        auto next = [&]() -> std::string
        { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--game")
            gameArg = next();
        else if (a == "--level")
            o.startLevel = next();
        else if (a == "--scenario")
            o.startScenario = next();
        else if (a == "--hour")
            o.hour = (float)atof(next().c_str());
        else if (a == "--shot")
            o.shotPath = next();
        else if (a == "--screen")
            o.shotScreen = next();
        else if (a == "--seconds")
            o.shotSeconds = (float)atof(next().c_str());
        else if (a == "--click")
            o.shotClicks.push_back(next());
        else if (a == "--size")
            sscanf(next().c_str(), "%dx%d", &o.width, &o.height);
        else if (a == "--fullscreen")
            o.fullscreen = true;
        else if (a == "--lua-test")
            luaTest = true;
        else if (a == "--list")
            listOnly = true;
        else if (a == "--cam")
            o.haveCam = sscanf(next().c_str(), "%f,%f,%f,%f,%f", &o.cam[0], &o.cam[1], &o.cam[2], &o.cam[3], &o.cam[4]) == 5;
    }
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (char *base = SDL_GetBasePath())
    {
        o.rebornRoot = base;
        SDL_free(base);
    }
    else
        o.rebornRoot = fs::current_path().string();
    LogOpen((fs::path(o.rebornRoot) / "reborn.log").string());
    LogInfo("Gangland Reborn");

    o.gameRoot = FindGameRoot(gameArg);
    if (o.gameRoot.empty() || !GetVfs().Mount(o.gameRoot, (fs::path(o.rebornRoot) / "mods").string()))
    {
        const char *msg = "Gangland game files not found.\n\nPut the Reborn folder inside your Gangland installation "
                          "(next to the 'Data' folder), or start with --game <path>.\nThe original game files are required.";
        LogError("%s", msg);
        if (o.shotPath.empty())
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Gangland Reborn", msg, nullptr);
        return 1;
    }
    LogInfo("Game folder: %s", o.gameRoot.c_str());
    if (luaTest)
        return LuaSelfTest() == 0 ? 0 : 2;
    if (listOnly)
    {
        auto levels = ListLevels();
        for (size_t i = 0; i < levels.size(); ++i)
            LogInfo("%2zu  %s", i, levels[i].c_str());
        return 0;
    }
    App app;
    if (!app.Init(o))
    {
        app.Shutdown();
        SDL_Quit();
        return 1;
    }
    int rc = app.Run();
    app.Shutdown();
    SDL_Quit();
    return rc;
}

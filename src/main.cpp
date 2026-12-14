// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  Gangland Reborn - a new engine for Gangland (2004) that runs on the original game files
// =====================================================================================================
//  Start-up order:
//      1. parse the command line                       app/command_line.h
//      2. find the Gangland installation               (the folder that has Data/models.lfm)
//      3. mount its archives and loose files           core/vfs.h
//      4. mount the mods from Reborn/mods/             core/mod_manager.h
//      5. open the window and run the menus / game     app/app.h
//
//  Put the Reborn folder inside the installation (e.g. G:\gangland\GangLand\Reborn). Without the
//  original files nothing runs: Reborn ships no game content.
// =====================================================================================================
#include "app/app.h"
#include "app/command_line.h"
#include "app/tools/character_export.h"
#include "app/tools/dev_tools.h"
#include "app/tools/texture_upscale.h"
#include "core/log.h"
#include "core/mod_manager.h"
#include "core/vfs.h"
#include "game/characters/character_skin.h"
#include "game/city/level.h"
#include "render/backend/vk/spirv_compiler.h"
#include "script/lua_vm.h"

#include <SDL.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace reborn;

namespace {

/// The executable's folder; scenarios/, mods/ and reborn.log live next to it.
std::string ExecutableFolder() {
    std::string folder = fs::current_path().u8string();
    if (char* base = SDL_GetBasePath()) {
        folder = base;
        SDL_free(base);
    }
    return folder;
}

/// True if `folder` contains Data/models.lfm (any spelling).
bool IsGanglandInstallation(const fs::path& folder) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        if (!entry.is_directory(ec) || Vfs::Normalize(entry.path().filename().u8string()) != "data") continue;
        for (const auto& file : fs::directory_iterator(entry.path(), ec))
            if (Vfs::Normalize(file.path().filename().u8string()) == "models.lfm") return true;
    }
    return false;
}

/// --game if given, otherwise the exe folder or the working directory and up to three parents.
std::string FindGameRoot(const std::string& explicitRoot, const std::string& exeFolder) {
    if (!explicitRoot.empty()) return explicitRoot;
    for (fs::path folder : {fs::u8path(exeFolder), fs::current_path()}) {
        for (int up = 0; up < 4 && !folder.empty(); ++up, folder = folder.parent_path())
            if (IsGanglandInstallation(folder)) return folder.u8string();
    }
    return {};
}

void ReportMissingGame(bool showDialog) {
    const char* message =
        "Gangland game files not found.\n\n"
        "Put the Reborn folder inside your Gangland installation (next to the 'Data' folder), "
        "or start with --game <path>.\nThe original game files are required.";
    LogError("%s", message);
    if (showDialog) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Gangland Reborn", message, nullptr);
}

}  // namespace

int main(int argc, char** argv) {
    AppOptions options = ParseCommandLine(argc, argv);
    // milestone R: Reborn draws every pixel of a Full HD or 4K screen itself. Without this Windows (display scaling
    // 125 % / 150 % ...) hands it a smaller desktop and blows the picture up, blurred.
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "0");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    options.rebornRoot = ExecutableFolder();
    LogOpen((fs::u8path(options.rebornRoot) / "reborn.log").u8string());
    LogInfo("Gangland Reborn");
    if (options.vkShaderTest) return vk::SpirvSelfTest();   // needs no game files

    options.gameRoot = FindGameRoot(options.gameRoot, options.rebornRoot);
    if (options.gameRoot.empty() || !GetVfs().MountGame(options.gameRoot)) {
        ReportMissingGame(!options.AutomatedTest());
        SDL_Quit();
        return 1;
    }
    LogInfo("Game folder: %s", options.gameRoot.c_str());
    RegisterRebornLevels();   // Reborn's own levels (the joined city, milestone U.7)

    ModManager mods;
    mods.Discover((fs::u8path(options.rebornRoot) / "mods").u8string());
    mods.MountAll();

    SetCharacterSkinCacheFolder((fs::u8path(options.rebornRoot) / "cache" / "skins").u8string());   // milestone V
    if (options.luaTest) return LuaSelfTest() == 0 ? 0 : 2;
    if (options.skeletonTest) return SkeletonTest(options.skeletonType);
    if (!options.exportCharacter.empty()) return ExportCharacter(options);
    if (!options.dumpNavPath.empty()) return DumpNavGrid(options);
    if (options.upscaleTextures) return UpscaleTextures(options);
    if (options.listBuildings) return ListBuildings(options);
    if (options.checkDoors) return CheckDoors(options);
    if (!options.modelInfo.empty()) return ModelInfo(options);
    if (options.localeTest) return LocaleTest(options);
    if (options.listLevels) {
        const std::vector<std::string> levels = ListLevels();
        for (size_t i = 0; i < levels.size(); ++i) LogInfo("%2zu  %s", i, levels[i].c_str());
        return 0;
    }

    App app;
    const bool started = app.Init(options, mods);   // (the MODS screen changes mods' choices)
    const int exitCode = started ? app.Run() : 1;
    app.Shutdown();
    SDL_Quit();
    return exitCode;
}

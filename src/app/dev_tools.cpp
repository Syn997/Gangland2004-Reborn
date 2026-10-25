// app/dev_tools.cpp - see dev_tools.h
#include "app/dev_tools.h"

#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "game/business_catalog.h"
#include "game/level.h"
#include "game/nav_grid.h"
#include "game/scenario.h"

#include <SDL.h>

#include <cmath>
#include <cstdlib>

namespace reborn {

namespace {

/// The level named by --scenario or --level (a number = index into ListLevels()).
std::string LevelFromOptions(const AppOptions& options) {
    std::string levelPath = options.startLevel;
    if (!options.startScenario.empty()) {
        Scenario scenario;
        if (!LoadScenarioFile(options.startScenario, "command line", scenario)) {
            LogError("scenario not found: %s", options.startScenario.c_str());
            return {};
        }
        levelPath = scenario.level;
    } else if (!levelPath.empty() && levelPath.find_first_not_of("0123456789") == std::string::npos) {
        const std::vector<std::string> levels = ListLevels();
        if (!levels.empty()) levelPath = levels[std::atoi(levelPath.c_str()) % levels.size()];
    }
    return levelPath;
}

}  // namespace

int ListBuildings(const AppOptions& options) {
    Level level;
    const std::string levelPath = LevelFromOptions(options);
    if (levelPath.empty() || !level.Load(levelPath)) {
        LogError("--list-buildings needs --level or --scenario");
        return 1;
    }
    BusinessCatalog businesses;
    businesses.Load();
    for (const LevelBuilding& b : level.Buildings()) {
        const BusinessPart* part = businesses.PartForTile(b.tileId);
        std::vector<uint8_t> bytes;
        MmoModel model;
        const bool interior = GetVfs().Read(b.model, bytes) && model.Parse(bytes.data(), bytes.size()) &&
                              model.FindLayer("inside") != nullptr;
        LogInfo("building %3d  %-40s centre %6.1f,%6.1f  turned %3d deg  %dx%d tiles  %-8s %-24s partner %d", b.id, b.name.c_str(),
                b.centre.x, b.centre.z, (int)std::lround(b.yaw * 180.f / kPi), b.tilesX, b.tilesZ,
                interior ? "interior" : "", part ? part->type.c_str() : "", level.BuildingPartner(b.id));
    }
    return 0;
}

int DumpNavGrid(const AppOptions& options) {
    const std::string levelPath = LevelFromOptions(options);
    Level level;
    if (levelPath.empty() || !level.Load(levelPath)) {
        LogError("--dump-nav needs --level or --scenario");
        return 1;
    }
    NavGrid nav;
    nav.Build(level);
    // a scenario may open buildings ([City] OpenBuildings)
    Scenario scenario;
    if (!options.startScenario.empty() && LoadScenarioFile(options.startScenario, "command line", scenario))
        for (const std::string& id : SplitList(scenario.ini.Get("city", "openbuildings"))) {
            const int index = std::atoi(id.c_str());
            if (index >= 0 && index < (int)level.Buildings().size()) nav.OpenBuilding(level.Buildings()[index]);
        }

    SDL_Surface* image = SDL_CreateRGBSurfaceWithFormat(0, nav.CellsX(), nav.CellsZ(), 24, SDL_PIXELFORMAT_RGB24);
    if (!image) return 1;
    for (int z = 0; z < nav.CellsZ(); ++z) {
        uint8_t* row = (uint8_t*)image->pixels + (size_t)z * image->pitch;
        for (int x = 0; x < nav.CellsX(); ++x) {
            const Vec3 centre((x + 0.5f) * NavGrid::kCellSize, 0, (z + 0.5f) * NavGrid::kCellSize);
            const uint8_t value = !nav.Walkable(x, z) ? 0 : nav.RoadAt(centre) ? 110 : 255;
            row[x * 3] = row[x * 3 + 1] = row[x * 3 + 2] = value;
        }
    }
    const int result = SDL_SaveBMP(image, options.dumpNavPath.c_str());
    SDL_FreeSurface(image);
    LogInfo("walk grid %dx%d written to %s", nav.CellsX(), nav.CellsZ(), options.dumpNavPath.c_str());
    return result == 0 ? 0 : 1;
}

}  // namespace reborn

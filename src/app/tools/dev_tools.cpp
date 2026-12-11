// SPDX-License-Identifier: GPL-3.0-or-later
// app/tools/dev_tools.cpp - see dev_tools.h
#include "app/tools/dev_tools.h"

#include "core/original_text.h"

#include "core/localization.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "game/city/building_cost_map.h"
#include "game/economy/business_catalog.h"
#include "game/city/level.h"
#include "game/navigation/nav_grid.h"
#include "game/campaign/scenario.h"

#include <SDL.h>

#include <algorithm>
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

/// --check-doors: every building model with an interior in every level - its door layers, how many separate doors
/// they hold (vertices more than 1.5 m apart) and where each sits against the room's walls (development aid).
int CheckDoors(const AppOptions& options) {
    (void)options;
    std::vector<std::string> seen;
    for (const std::string& levelPath : ListLevels()) {
        Level level;
        if (!level.Load(levelPath)) continue;
        for (const LevelBuilding& b : level.Buildings()) {
            if (std::find(seen.begin(), seen.end(), b.model) != seen.end()) continue;
            seen.push_back(b.model);
            std::vector<uint8_t> bytes;
            MmoModel model;
            if (!GetVfs().Read(b.model, bytes) || !model.Parse(bytes.data(), bytes.size())) continue;
            const MmoLayer* floor = model.FindLayer("inside physics");
            if (!floor) floor = model.FindLayer("inside height");
            if (!floor) floor = model.FindLayer("inside");
            if (!floor) continue;
            float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
            for (const MmoVertex& v : floor->vertices) {
                minX = std::min(minX, v.pos[0]); maxX = std::max(maxX, v.pos[0]);
                minZ = std::min(minZ, v.pos[2]); maxZ = std::max(maxZ, v.pos[2]);
            }
            std::string layers;
            for (const MmoLayer& l : model.layers)
                if (ToLower(l.name).find("door") != std::string::npos || ToLower(l.name).find("entr") != std::string::npos)
                    layers += " [" + l.name + "]";
            LogInfo("MODEL %s  room x %.1f..%.1f z %.1f..%.1f  %s", b.model.c_str(), minX, maxX, minZ, maxZ,
                    layers.empty() ? "NO DOOR LAYER" : layers.c_str());
            BuildingCostMap costMap;
            Vec3 gap, out;
            if (costMap.Load(b) && costMap.Entrance(gap, out))
                LogInfo("    cost map %s%s %dx%d: street door at %.1f,%.1f, out %.1f,%.1f", b.costMap.c_str(),
                        b.costMapMirror ? " (mirrored)" : "", costMap.Columns(), costMap.Rows(), gap.x, gap.z, out.x, out.z);
            else
                LogInfo("    NO COST MAP (%s)", b.costMap.empty() ? "no file" : b.costMap.c_str());
            if (layers.empty()) {   // what it has instead
                std::string all;
                for (const MmoLayer& l : model.layers) all += " [" + l.name + "]";
                LogInfo("    layers:%s", all.c_str());
            }
            for (const MmoLayer& l : model.layers) {
                if (ToLower(l.name).find("door") == std::string::npos) continue;
                // group the vertices into separate doors
                std::vector<std::vector<Vec3>> groups;
                for (const MmoVertex& v : l.vertices) {
                    const Vec3 p(v.pos[0], v.pos[1], v.pos[2]);
                    bool placed = false;
                    for (auto& g : groups)
                        for (const Vec3& q : g)
                            if (!placed && DistanceXZ(p, q) < 1.5f) { g.push_back(p); placed = true; }
                    if (!placed) groups.push_back({p});
                }
                for (const auto& g : groups) {
                    float gx0 = 1e9f, gx1 = -1e9f, gz0 = 1e9f, gz1 = -1e9f, gy1 = -1e9f;
                    for (const Vec3& q : g) {
                        gx0 = std::min(gx0, q.x); gx1 = std::max(gx1, q.x); gz0 = std::min(gz0, q.z); gz1 = std::max(gz1, q.z);
                        gy1 = std::max(gy1, q.y);
                    }
                    const float cx = (gx0 + gx1) * 0.5f, cz = (gz0 + gz1) * 0.5f;
                    LogInfo("    %-12s door at %5.1f,%5.1f  size %.1f x %.1f  top %.1f  walls: -z %.1f +z %.1f -x %.1f +x %.1f",
                            l.name.c_str(), cx, cz, gx1 - gx0, gz1 - gz0, gy1, std::fabs(cz - minZ), std::fabs(cz - maxZ),
                            std::fabs(cx - minX), std::fabs(cx - maxX));
                }
            }
        }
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

    // --test-path ax,az,bx,bz: can somebody walk from a to b (with the buildings opened)?
    if (!options.testPath.empty()) {
        float v[4];
        if (ParseFloats(options.testPath, v, 4) == 4) {
            const std::vector<Vec3> path = nav.FindPath(Vec3(v[0], 0, v[1]), Vec3(v[2], 0, v[3]));
            LogInfo("path %.1f,%.1f -> %.1f,%.1f: %zu waypoints%s", v[0], v[1], v[2], v[3], path.size(),
                    path.empty() ? " - UNREACHABLE" : "");
            for (const Vec3& p : path) LogInfo("    %.1f, %.1f", p.x, p.z);
        }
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

int LocaleTest(const AppOptions& options) {
    (void)options;
    Localization& loc = GetLocalization();
    loc.Select("auto");
    LogInfo("locale test: copy language %s, %zu entries, %zu file moves", loc.CopyLanguage().c_str(), loc.Entries(),
            loc.Redirects());
    // texts of the game, read from gangland.exe (core/original_text.h)
    static const uint32_t kSamples[] = {text::kOnlyBossPhones, text::kLeaderInOffice, text::kHelpMedikit, text::kYouDied,
                                        text::kEngaged};
    int translated = 0;
    for (uint32_t address : kSamples) {
        const std::string english = OriginalTextRaw(address);
        const std::string text = loc.Get("", english);
        translated += !english.empty() && text != english;
        LogInfo("locale test:   %-28s -> %s", english.c_str(), text.c_str());
    }
    const bool voiceMoved = GetVfs().Exists("data/locale/speech/01-01-01.ogg") &&
                            GetVfs().Origin("data/sound/voice/01-01-01.ogg") == GetVfs().Origin("data/locale/speech/01-01-01.ogg");
    LogInfo("locale test: voices %s", voiceMoved ? "data/sound/voice/ -> data/locale/speech/" : "original");
    loc.Select("english");
    const std::string sample = OriginalTextRaw(text::kOnlyBossPhones);
    const bool english = !sample.empty() && loc.Get("", sample) == sample;
    LogInfo("locale test: english setting gives the original texts: %s", english ? "yes" : "NO");
    const bool ok = english && (!loc.HasTranslation() || translated == (int)std::size(kSamples));
    LogInfo("locale test: %s", ok ? "passed" : "FAILED");
    return ok ? 0 : 1;
}

int ModelInfo(const AppOptions& options) {
    std::vector<uint8_t> bytes;
    MmoModel model;
    std::string error;
    if (!GetVfs().Read(options.modelInfo, bytes) || !model.Parse(bytes.data(), bytes.size(), &error)) {
        LogError("model info: cannot read %s %s", options.modelInfo.c_str(), error.c_str());
        return 1;
    }
    for (const MmoLayer& layer : model.layers) {
        float lo = 1e9f, hi = -1e9f;
        for (const MmoVertex& v : layer.vertices) lo = std::min(lo, v.pos[1]), hi = std::max(hi, v.pos[1]);
        std::vector<int> used(model.materials.size(), 0);
        for (const MmoFace& f : layer.faces)
            if (f.material < used.size()) ++used[f.material];
        std::string materials;
        for (size_t m = 0; m < used.size(); ++m)
            if (used[m]) materials += " " + std::to_string(m) + "(" + std::to_string(used[m]) + ")";
        LogInfo("layer %-24s %5zu faces  y %.2f .. %.2f  materials%s", ("\"" + layer.name + "\"").c_str(),
                layer.faces.size(), lo, hi, materials.c_str());
    }
    for (size_t m = 0; m < model.materials.size(); ++m) {
        const MmoMaterial& mat = model.materials[m];
        LogInfo("material %2zu %-28s colour %.2f %.2f %.2f alpha %.2f unknown %.2f %.2f %.2f %.2f %.2f  %s", m,
                mat.name.c_str(), mat.diffuse[0], mat.diffuse[1], mat.diffuse[2], mat.alpha, mat.unknown[0], mat.unknown[1],
                mat.unknown[2], mat.unknown[3], mat.unknown[4], mat.texture.c_str());
    }
    return 0;
}

}  // namespace reborn

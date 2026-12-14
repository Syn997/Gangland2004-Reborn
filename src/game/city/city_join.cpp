// SPDX-License-Identifier: GPL-3.0-or-later
// game/city/city_join.cpp - see city_join.h
#include "game/city/city_join.h"

#include "core/log.h"
#include "core/random.h"
#include "core/strings.h"
#include "core/vfs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <unordered_map>

namespace reborn {

namespace {

/// Reborn's own level: the four districts as one city. Texts and pictures are the game's own.
const char* const kCityIni = R"([City]
Row1 = 1, 2
Row2 = 4, 3
District1 = data/maps/multiplayer/little_italy/little_italy_04.ini
District2 = data/maps/multiplayer/docks/docks_04.ini
District3 = data/maps/multiplayer/poor/poor_03.ini
District4 = data/maps/multiplayer/Vegas/vegas_05.ini
Avenue = 2
AvenueDistrict = 2
RoadModels = asphalt, cobblestone
AvenueModels = asphalt

[Lobby]
Type = MULTIPLAYER CONQUEST
Area = The City
Name = All four districts
Setup = Vincenzo Safehouse
Image = data/user_interface/Map_selection/MP_Conquest/MP_Splash_Little_Italy_4.png

[Startup]
SplashImage = data/user_interface/SplashScreens/MP_Conquest/MP_Splash_Little_Italy_4.png
SplashHeadline = THE CITY
SplashText = Little Italy, the Docks, the Suburbs and the Strip in one map: the whole city, with avenues between its districts.
SplashDelay = 10
SimulationSteps = 300
SplashMusic = data/streams/Challenges/Italian_splash.ogg

[Logic]
NumPlayers = 8
NumCivilians = 2100
NumVehicles = 22
CopExtortion = 1
BossGraph = data/maps/multiplayer/smalltest/Boss.ini

[Environment]
PoorPercentage = 50

[AIPlayers]
Modifiers = data/text/aisettings/multiplayer.ini
ICMSimulatorSettings = data/text/icmsimulator/multiplayer.ini
RecruitLimit = 11

[Sound]
DayMusic = data/streams/conquests/Italian_Day.ogg
NightMusic = data/streams/conquests/Italian_Night.ogg
BattleMusic = data/streams/conquests/battle.ogg

[Misc]
CameraBorderSize = 5
)";

const char* const kPointLayers[] = {"StartingPosition", "ChiefOfPolice", "NewspaperboyPositions"};
constexpr int kGrassIds[] = {5010, 5011, 5012, 5013};   // ground_general.ini: the park's grass
constexpr int kParkTree = 2172;                         // streetaccessories_general.ini: park_tree_01
constexpr int kParkBushes[] = {2194, 2195, 2196};       // Bush_01 .. 03

struct Part {
    IniFile ini;
    FmpMap map;
    int ox = 0, oy = 0;   // where its tile 0,0 lies in the joined map
    bool placed = false;  // named in a row of the layout
};

struct Box {
    int x, y, w, h;
};

bool ContainsAny(const std::string& lowerText, const std::vector<std::string>& words) {
    for (const std::string& word : words)
        if (!word.empty() && lowerText.find(word) != std::string::npos) return true;
    return false;
}

std::vector<std::string> Words(const std::string& list) {
    std::vector<std::string> words;
    for (const std::string& word : SplitList(list)) words.push_back(ToLower(Trim(word)));
    return words;
}

/// The eight neighbours of a tile, clockwise from north; bits 0, 2, 4, 6 are north, east, south, west.
constexpr int kNeighbourX[8] = {0, 1, 1, 1, 0, -1, -1, -1};
constexpr int kNeighbourY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
constexpr int kSides = 0x55;

}  // namespace

bool IsJoinedCity(const IniFile& levelIni) { return !levelIni.Get("city", "district1").empty(); }

void RegisterRebornLevels() { GetVfs().AddBuiltInFile(kCityLevel, kCityIni); }

bool JoinCity(const IniFile& levelIni, FmpMap& map, TileCatalog& catalog, std::vector<LevelDistrict>& districts) {
    // --- the districts' own files
    std::vector<Part> parts;
    for (int n = 1;; ++n) {
        const std::string path = levelIni.Get("city", "district" + std::to_string(n));
        if (path.empty()) break;
        Part part;
        std::vector<uint8_t> bytes;
        std::string error;
        if (!part.ini.Load(path) || !GetVfs().Read(part.ini.Get("maps", "tilemap"), bytes) ||
            !part.map.Parse(bytes.data(), bytes.size(), &error)) {
            LogError("joined city: district %s cannot be read %s", path.c_str(), error.c_str());
            return false;
        }
        parts.push_back(std::move(part));
    }
    if (parts.empty()) return false;
    const int avenue = std::clamp(levelIni.GetInt("city", "avenue", 2), 1, 6);
    const int avenueDistrict = std::clamp(levelIni.GetInt("city", "avenuedistrict", 1), 1, (int)parts.size()) - 1;
    const std::vector<std::string> roadModels = Words(levelIni.Get("city", "roadmodels", "asphalt, cobblestone"));
    const std::vector<std::string> avenueModels = Words(levelIni.Get("city", "avenuemodels", "asphalt"));

    // --- the catalogue: district 0 is the level's own area pair, the others get pairs of their own
    catalog.Load(parts[0].ini.Get("tileobjects", "groundarea"), parts[0].ini.Get("tileobjects", "streetaccessoriesarea"));
    for (size_t k = 1; k < parts.size(); ++k)
        catalog.AddArea((int)k, parts[k].ini.Get("tileobjects", "groundarea"), parts[k].ini.Get("tileobjects", "streetaccessoriesarea"));
    auto remap = [](int id, int district) {
        return id < 0 ? id : TileCatalog::AreaCatalogue(TileCatalog::CatalogueOf(id), district) * 1000 + id % 1000;
    };

    // --- the layout: rows of districts, north to south ([City] Row1 = 1, 2 ...; without rows: all in one). In a
    // row the districts stand west to east with an avenue between two of them; between two rows an avenue runs
    // across the whole map. The districts of the first row stand on the avenue south of them, the others hang
    // from the avenue north of them, so every district's streets reach an avenue; a single row is centred.
    std::vector<std::vector<int>> rows;
    for (int n = 1;; ++n) {
        const std::string list = levelIni.Get("city", "row" + std::to_string(n));
        if (list.empty()) break;
        std::vector<int> row;
        for (const std::string& word : SplitList(list)) {
            const int k = std::atoi(word.c_str()) - 1;
            if (k >= 0 && k < (int)parts.size() && !parts[k].placed) {
                row.push_back(k);
                parts[k].placed = true;
            }
        }
        if (!row.empty()) rows.push_back(std::move(row));
    }
    if (rows.empty()) {
        rows.emplace_back();
        for (size_t k = 0; k < parts.size(); ++k) {
            rows[0].push_back((int)k);
            parts[k].placed = true;
        }
    }
    std::vector<int> rowWidth(rows.size(), 0), rowHeight(rows.size(), 0);
    int width = 0, height = 0;
    for (size_t r = 0; r < rows.size(); ++r) {
        for (const int k : rows[r]) {
            rowWidth[r] += parts[k].map.width;
            rowHeight[r] = std::max(rowHeight[r], parts[k].map.height);
        }
        rowWidth[r] += avenue * ((int)rows[r].size() - 1);
        width = std::max(width, rowWidth[r]);
    }
    std::vector<Box> avenues;
    for (size_t r = 0; r < rows.size(); ++r) {
        int x = (width - rowWidth[r]) / 2;
        for (size_t i = 0; i < rows[r].size(); ++i) {
            Part& part = parts[rows[r][i]];
            const int spare = rowHeight[r] - part.map.height;
            part.ox = x;
            part.oy = height + (rows.size() == 1 ? spare / 2 : r == 0 ? spare : 0);
            x += part.map.width;
            if (i + 1 < rows[r].size()) {
                avenues.push_back({x, height, avenue, rowHeight[r]});
                x += avenue;
            }
        }
        height += rowHeight[r];
        if (r + 1 < rows.size()) {
            avenues.push_back({0, height, width, avenue});
            height += avenue;
        }
    }
    map = FmpMap();
    map.editorIniPath = levelIni.Path();
    map.width = width;
    map.height = height;
    map.tiles.assign((size_t)width * height, FmpTile());
    std::vector<uint8_t> filled((size_t)width * height, 0);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            FmpTile& t = map.tiles[(size_t)y * width + x];
            t.tx = x;
            t.ty = y;
            t.x = x * kTileSize + kTileSize * 0.5f;
            t.z = y * kTileSize + kTileSize * 0.5f;
        }

    // --- every district's tiles, moved and renumbered; the red crosses left out
    districts.clear();
    for (size_t k = 0; k < parts.size(); ++k) {
        const Part& part = parts[k];
        if (!part.placed) continue;
        const float dx = part.ox * kTileSize, dz = part.oy * kTileSize;
        for (const FmpTile& source : part.map.tiles) {
            FmpTile t = source;
            t.tx += part.ox;
            t.ty += part.oy;
            t.x += dx;
            t.z += dz;
            if (t.ownerX >= 0) {
                t.ownerX += part.ox;
                t.ownerY += part.oy;
            }
            std::vector<FmpObject> objects;
            for (FmpObject o : t.objects) {
                o.id = remap(o.id, (int)k);
                const TileObjectDef* def = catalog.Object(o.id);
                if (def && ToLower(def->model).find("red_cross") != std::string::npos) continue;
                objects.push_back(o);
            }
            t.objects = std::move(objects);
            for (FmpAttachment& a : t.attachments) {
                a.id = remap(a.id, (int)k);
                a.matrix[12] += dx;
                a.matrix[14] += dz;
            }
            const size_t at = (size_t)t.ty * width + t.tx;
            map.tiles[at] = std::move(t);
            filled[at] = 1;
        }
        districts.push_back({Trim(part.ini.Get("lobby", "area")), part.ini.Path(), part.ox, part.oy, part.map.width, part.map.height});
        for (const char* layer : kPointLayers)
            for (FmpMapPoint p : part.map.MapPoints(layer)) {
                p.x += dx;
                p.z += dz;
                map.pointLayers[layer].push_back(p);
            }
    }
    for (const char* layer : kPointLayers) map.pointLayers[layer];   // a layer without points stays empty

    // --- which tiles are street (by the ground model's name), in the joined map and in the avenue district's own
    auto streetModel = [&](const FmpTile& t, int district, const std::vector<std::string>& words) {
        if (t.IsBuilding()) return false;
        for (const FmpObject& o : t.objects) {
            const int id = district < 0 ? o.id : remap(o.id, district);
            if (!TileCatalog::IsGroundCatalogue(TileCatalog::CatalogueOf(id))) continue;
            const TileObjectDef* def = catalog.Object(id);
            if (def && ContainsAny(ToLower(def->model), words)) return true;
        }
        return false;
    };
    std::vector<uint8_t> street((size_t)width * height, 0);
    for (size_t i = 0; i < map.tiles.size(); ++i) street[i] = filled[i] && streetModel(map.tiles[i], -1, roadModels);
    std::vector<uint8_t> isAvenue((size_t)width * height, 0);
    for (const Box& box : avenues)
        for (int y = box.y; y < box.y + box.h; ++y)
            for (int x = box.x; x < box.x + box.w; ++x) {
                street[(size_t)y * width + x] = 1;
                isAvenue[(size_t)y * width + x] = 1;
            }

    // --- the borders where a district's sunken ground (harbour water, a canal, the freeway's trench) ran out of
    // its map and now meets an avenue: such a tile gets the pieces of a tile of its own district that has land
    // on the same sides - the quay wall, the trench's end at a bridge - like the district's own crossings
    int quays = 0;
    auto sunken = [](const FmpTile& t) { return !t.IsBuilding() && t.height < -1.f; };
    constexpr int kSideX[4] = {0, 1, 0, -1}, kSideY[4] = {-1, 0, 1, 0};
    for (size_t k = 0; k < parts.size(); ++k) {
        const Part& part = parts[k];
        if (!part.placed) continue;
        const FmpMap& own = part.map;
        // 1 land, 0 sunken, -1 beyond the district's map
        auto land = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= own.width || y >= own.height) return -1;
            return sunken(own.tiles[(size_t)y * own.width + x]) ? 0 : 1;
        };
        auto signature = [](const FmpTile& t) {
            std::string text;
            for (const FmpObject& o : t.objects)
                if (o.id >= 0) text += std::to_string(o.id) + "/" + std::to_string((int)std::lround(o.rotation * 100)) + " ";
            return text;
        };
        auto groundPiece = [](const FmpTile& t) {
            for (const FmpObject& o : t.objects)
                if (o.id >= 0 && TileCatalog::IsGroundCatalogue(TileCatalog::CatalogueOf(o.id))) return o.id;
            return -1;
        };
        struct Example {
            int count = 0;
            const FmpTile* tile = nullptr;
        };
        std::unordered_map<int, std::unordered_map<std::string, Example>> examples;   // by the sides with land
        bool listed = false;
        for (int y = 0; y < own.height; ++y)
            for (int x = 0; x < own.width; ++x) {
                if (x > 0 && y > 0 && x + 1 < own.width && y + 1 < own.height) continue;   // only the map's rim
                if (!sunken(own.tiles[(size_t)y * own.width + x])) continue;
                int pattern = 0;
                bool meets = false;
                for (int side = 0; side < 4; ++side) {
                    int is = land(x + kSideX[side], y + kSideY[side]);
                    if (is < 0) {
                        const int cx = part.ox + x + kSideX[side], cy = part.oy + y + kSideY[side];
                        is = cx >= 0 && cy >= 0 && cx < width && cy < height && isAvenue[(size_t)cy * width + cx] ? 1 : 0;
                        meets = meets || is == 1;
                    }
                    if (is == 1) pattern |= 1 << side;
                }
                if (!meets) continue;
                if (!listed) {
                    listed = true;
                    for (int ey = 1; ey + 1 < own.height; ++ey)
                        for (int ex = 1; ex + 1 < own.width; ++ex) {
                            const FmpTile& t = own.tiles[(size_t)ey * own.width + ex];
                            if (!sunken(t)) continue;
                            int sides = 0, pieces = 0;
                            for (int side = 0; side < 4; ++side)
                                if (land(ex + kSideX[side], ey + kSideY[side]) == 1) sides |= 1 << side;
                            for (const FmpObject& o : t.objects) pieces += o.id >= 0;
                            if (pieces < 2) continue;   // bare water: nothing to learn from
                            Example& example = examples[sides][signature(t)];
                            ++example.count;
                            example.tile = &t;
                        }
                }
                const auto found = examples.find(pattern);
                if (found == examples.end()) continue;
                // the same ground piece as the tile has: a canal that runs north - south is not closed with the
                // pieces of one that runs east - west (the sides alone cannot tell the two apart)
                const int ground = groundPiece(own.tiles[(size_t)y * own.width + x]);
                const Example* best = nullptr;
                for (const auto& [text, example] : found->second) {
                    if (groundPiece(*example.tile) != ground) continue;
                    if (!best || example.count > best->count || (example.count == best->count && text < signature(*best->tile)))
                        best = &example;
                }
                if (!best) continue;
                FmpTile& target = map.tiles[(size_t)(part.oy + y) * width + part.ox + x];
                target.objects.clear();
                for (FmpObject o : best->tile->objects) {
                    o.id = remap(o.id, (int)k);
                    const TileObjectDef* def = catalog.Object(o.id);
                    if (def && ToLower(def->model).find("red_cross") != std::string::npos) continue;
                    target.objects.push_back(o);
                }
                ++quays;
            }
    }

    // --- the examples: the avenue district's street tiles by the pattern of their eight neighbours
    const FmpMap& model = parts[avenueDistrict].map;
    std::vector<uint8_t> modelStreet(model.tiles.size(), 0);
    for (size_t i = 0; i < model.tiles.size(); ++i) modelStreet[i] = streetModel(model.tiles[i], avenueDistrict, roadModels);
    std::unordered_map<int, std::vector<const FmpTile*>> byPattern, bySides;
    for (int y = 1; y + 1 < model.height; ++y)
        for (int x = 1; x + 1 < model.width; ++x) {
            const FmpTile& t = model.tiles[(size_t)y * model.width + x];
            if (!streetModel(t, avenueDistrict, avenueModels)) continue;
            int pattern = 0;
            for (int n = 0; n < 8; ++n)
                if (modelStreet[(size_t)(y + kNeighbourY[n]) * model.width + x + kNeighbourX[n]]) pattern |= 1 << n;
            byPattern[pattern].push_back(&t);
            bySides[pattern & kSides].push_back(&t);
        }

    // --- the avenues and the grass
    Random random(20261214);
    int copied = 0, bySide = 0, plain = 0, grass = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const size_t at = (size_t)y * width + x;
            if (filled[at]) continue;
            FmpTile& t = map.tiles[at];
            if (!isAvenue[at]) {
                // a park: grass, and here and there a tree or a bush (the pieces of the Strip's park)
                t.objects.push_back({kGrassIds[random.Index((int)std::size(kGrassIds))], 0, 0, (float)random.Index(4) * 1.5707963f});
                const int dice = random.Index(100);
                if (dice < 22)
                    t.objects.push_back({kParkTree, random.Range(-1.2f, 1.2f), random.Range(-1.2f, 1.2f), (float)random.Index(4) * 1.5707963f});
                else if (dice < 40)
                    t.objects.push_back({kParkBushes[random.Index((int)std::size(kParkBushes))], random.Range(-1.5f, 1.5f),
                                         random.Range(-1.5f, 1.5f), (float)random.Index(4) * 1.5707963f});
                ++grass;
                continue;
            }
            // beyond the map's edge an avenue runs on
            auto streetAt = [&](int nx, int ny, bool avenueOnly) {
                const bool outside = nx < 0 || ny < 0 || nx >= width || ny >= height;
                const size_t i = (size_t)std::clamp(ny, 0, height - 1) * width + std::clamp(nx, 0, width - 1);
                return outside || avenueOnly ? isAvenue[i] != 0 : street[i] != 0;
            };
            int pattern = 0;
            for (int n = 0; n < 8; ++n)
                if (streetAt(x + kNeighbourX[n], y + kNeighbourY[n], false)) pattern |= 1 << n;
            const std::vector<const FmpTile*>* examples = nullptr;
            if (const auto exact = byPattern.find(pattern); exact != byPattern.end()) {
                examples = &exact->second;
                ++copied;
            } else if (const auto sides = bySides.find(pattern & kSides); sides != bySides.end()) {
                examples = &sides->second;
                ++bySide;
            } else {
                // a straight piece of the avenue: its pattern with only the avenue's own tiles as street
                int straight = 0;
                for (int n = 0; n < 8; ++n)
                    if (streetAt(x + kNeighbourX[n], y + kNeighbourY[n], true)) straight |= 1 << n;
                if (const auto fallback = byPattern.find(straight); fallback != byPattern.end()) examples = &fallback->second;
                else if (const auto side = bySides.find(straight & kSides); side != bySides.end()) examples = &side->second;
                ++plain;
            }
            if (!examples || examples->empty()) continue;
            // the way most of the examples are laid: one look along the whole avenue (a random example each gave
            // it a patchwork of the district's rarer pieces)
            auto roadPieces = [&](const FmpTile& example) {
                std::vector<FmpObject> pieces;
                for (FmpObject o : example.objects) {
                    o.id = remap(o.id, avenueDistrict);
                    if (!TileCatalog::IsGroundCatalogue(TileCatalog::CatalogueOf(o.id))) continue;
                    const TileObjectDef* def = catalog.Object(o.id);
                    if (def && ContainsAny(ToLower(def->model), roadModels)) pieces.push_back(o);
                }
                return pieces;
            };
            std::map<std::string, std::pair<int, const FmpTile*>> ways;
            for (const FmpTile* example : *examples) {
                std::string way;
                for (const FmpObject& o : roadPieces(*example))
                    way += std::to_string(o.id) + "/" + std::to_string((int)std::lround(o.rotation * 100)) + " ";
                auto& entry = ways[way];
                ++entry.first;
                if (!entry.second) entry.second = example;
            }
            const FmpTile* usual = nullptr;
            int most = 0;
            for (const auto& [way, entry] : ways)
                if (!way.empty() && entry.first > most) {
                    most = entry.first;
                    usual = entry.second;
                }
            if (!usual) continue;
            for (const FmpObject& o : roadPieces(*usual)) t.objects.push_back(o);
        }
    LogInfo("Joined city: %zu districts in %zu rows, %dx%d tiles; avenue tiles: %d by pattern, %d by sides, %d straight; %d border "
            "tiles of sunken ground closed; %d grass tiles",
            parts.size(), rows.size(), width, height, copied, bySide, plain, quays, grass);
    return true;
}

}  // namespace reborn

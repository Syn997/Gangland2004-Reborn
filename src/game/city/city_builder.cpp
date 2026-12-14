// SPDX-License-Identifier: GPL-3.0-or-later
// game/city/city_builder.cpp - see city_builder.h
#include "game/city/city_builder.h"

#include "core/log.h"
#include "core/strings.h"
#include "game/economy/top_generator.h"

#include <algorithm>
#include <unordered_map>

namespace reborn {

namespace {

/// Tile rectangle covered by one building.
struct Footprint {
    int minX, maxX, minY, maxY;
};

/// One pass over the map: every building tile names its anchor tile, so grow that anchor's rectangle.
std::unordered_map<int, Footprint> CollectFootprints(const FmpMap& map) {
    std::unordered_map<int, Footprint> footprints;
    auto grow = [&](int anchorX, int anchorY, int tx, int ty) {
        const int key = anchorY * map.width + anchorX;
        auto [it, inserted] = footprints.try_emplace(key, Footprint{anchorX, anchorX, anchorY, anchorY});
        Footprint& f = it->second;
        f.minX = std::min(f.minX, tx);
        f.maxX = std::max(f.maxX, tx);
        f.minY = std::min(f.minY, ty);
        f.maxY = std::max(f.maxY, ty);
    };
    for (const FmpTile& t : map.tiles) {
        if (!t.IsBuilding()) continue;
        if (t.ownerX < 0) grow(t.tx, t.ty, t.tx, t.ty);   // the anchor itself
        else grow(t.ownerX, t.ownerY, t.tx, t.ty);
    }
    return footprints;
}

void BuildStreetTile(const FmpTile& tile, const TileCatalog& catalog, std::vector<LevelObject>& out) {
    bool hasGround = false;   // the tile's ground piece is laid: further pieces of a ground catalogue stand on it
    for (const FmpObject& o : tile.objects) {
        const TileObjectDef* def = catalog.Object(o.id);
        if (!def || def->model.empty()) continue;
        // milestone Q.11: the map editor's red cross (ground_general.ini [200], "Markings") marks the border of a
        // chapter's area; the original never draws it (side by side in chapter 1) - only the walk grid reads it
        // (game/navigation/nav_grid.cpp)
        if (ToLower(def->model).find("red_cross") != std::string::npos) continue;
        LevelObject object;
        object.kind = TileCatalog::IsGroundCatalogue(TileCatalog::CatalogueOf(o.id)) ? LevelObjectKind::Ground
                                                                                    : LevelObjectKind::Accessory;
        object.render.model = def->model;
        // an accessory's models face -z at yaw 0 (a bench's backrest, the wall side of rubbish_wall / grass_wall
        // point to the edge of the tile they stand at only so: 2672 of 2974 placements in the shipped maps, against
        // 55 with the yaw as stored); the ground pieces are laid as stored
        // The pieces of a ground catalogue that stand on the tile's ground piece - a canal's walls and bridge ends,
        // the harbour's pier walls, the freeway's blockers - face like the accessories (the Strip's canal had both
        // walls in its middle and the bridge ends a tile off without it), and of those the ones with Mirror = 1
        // (Bridge_end [61], pier_s_corner, concreteblocker_end ...) are the mirror image of their model.
        const bool standing = object.kind == LevelObjectKind::Ground && hasGround;
        if (object.kind == LevelObjectKind::Ground) hasGround = true;
        const float yaw = object.kind == LevelObjectKind::Accessory || standing ? o.rotation + kPi : o.rotation;
        object.render.world = Mat4::Translate({tile.x + o.dx, tile.height, tile.z + o.dz}) * Mat4::RotateY(yaw);
        if (standing && def->mirror) {
            Mat4 mirror = Mat4::Identity();
            mirror.m[0] = -1;
            object.render.world = object.render.world * mirror;
        }
        ApplyObjectType(*def, object.render);
        if (def->type == "lightpost") {   // 0x524af0: each lamp goes on at its own moment, from its tile
            object.render.lamp = true;
            const unsigned hash = ((unsigned)tile.tx * 0xffa1010du + (unsigned)tile.ty * 0xffb56101u) & 0xffffffu;
            object.render.lampSwitch = (float)hash / 16777216.f * 0.05f;
        }
        out.push_back(std::move(object));
    }
}

void BuildBuilding(const FmpTile& anchor, const Footprint& footprint, const TileCatalog& catalog,
                   std::vector<LevelObject>& out, std::vector<LevelBuilding>& buildings) {
    const TileObjectDef* building = catalog.Building(anchor.buildingId);
    if (!building || building->model.empty()) {
        LogWarn("unknown building id %d at %d,%d", anchor.buildingId, anchor.tx, anchor.ty);
        return;
    }
    const Vec3 centre((footprint.minX + footprint.maxX + 1) * kTileSize * 0.5f, anchor.height,
                      (footprint.minY + footprint.maxY + 1) * kTileSize * 0.5f);
    // the map's quarter turns, as the original lays the models: yaw = 180 degrees + rotation * 90 degrees. The anchor
    // tile is then always the same corner of the model, and the shop front (the model's -z side) faces a street
    // for 1088 of the 1441 2x2 shops of the four districts (626 with the former -rotation * 90 degrees, which
    // turned every building with rotation 0 or 2 the wrong way round: the 2x4 safehouses' halves showed their
    // door walls to each other and left both ends open)
    const float yaw = kPi + anchor.rotation * (kPi / 2.f);
    const int buildingId = (int)buildings.size();
    const size_t firstObject = out.size();

    LevelObject body;
    body.kind = LevelObjectKind::Building;
    body.render.model = building->model;
    body.render.wallVariant = anchor.top.facadeVariant >= 0 ? anchor.top.facadeVariant : anchor.top.wall;
    body.render.world = Mat4::Translate(centre) * Mat4::RotateY(yaw);
    out.push_back(body);

    for (const FmpAttachment& a : anchor.attachments) {
        const TileObjectDef* def = catalog.Object(a.id);
        if (!def || def->model.empty()) continue;
        LevelObject attachment;
        attachment.kind = LevelObjectKind::Accessory;
        attachment.render.model = def->model;
        std::copy(a.matrix, a.matrix + 16, attachment.render.world.m);
        ApplyObjectType(*def, attachment.render);
        // signs above the ground floor belong to the upper floors: hidden with them when the
        // building is cut away or open (the original draws only ground floor accessories then)
        const float height = attachment.render.world.m[13] - anchor.height;
        attachment.render.generatedTop = anchor.topOffset > 0 && height > anchor.topOffset - 0.25f;
        out.push_back(std::move(attachment));
    }

    GenerateTops({anchor, *building, centre, yaw}, catalog, out);
    for (size_t i = firstObject; i < out.size(); ++i) out[i].render.buildingId = buildingId;

    LevelBuilding info;
    info.id = buildingId;
    info.name = building->name;
    if (info.name.empty()) {   // buildings.ini rarely sets Name: use the model's file name
        const size_t slash = building->model.find_last_of("/\\"), dot = building->model.find_last_of('.');
        info.name = building->model.substr(slash + 1, dot - slash - 1);
    }
    info.model = building->model;
    info.tileId = anchor.buildingId;
    info.centre = centre;
    info.yaw = yaw;
    info.tilesX = footprint.maxX - footprint.minX + 1;
    info.tilesZ = footprint.maxY - footprint.minY + 1;
    info.world = body.render.world;
    buildings.push_back(info);
}

}  // namespace

void ApplyObjectType(const TileObjectDef& def, StaticObject& object) {
    if (def.type == "alpha" || def.type == "dropshadow" || def.type == "water") {
        object.blend = BlendMode::Alpha;
    } else if (def.type == "additive") {
        object.blend = BlendMode::Additive;
        object.visibility = Visibility::NightOnly;
    } else if (def.type == "sign" || def.type == "rotatingsign") {
        // milestone Q.2: the original's neon signs glow at their texture's colour by day and night, not lit like a
        // wall (the GIRLS sign at noon: median 83 / 50 / 96 on screen, Classic lit like a wall 60 / 44 / 64)
        object.unlit = true;
    }
}

std::vector<LevelObject> BuildCity(const FmpMap& map, const TileCatalog& catalog, std::vector<LevelBuilding>& buildings) {
    std::vector<LevelObject> objects;
    buildings.clear();
    const std::unordered_map<int, Footprint> footprints = CollectFootprints(map);
    for (const FmpTile& tile : map.tiles) {
        if (!tile.IsBuilding()) {
            BuildStreetTile(tile, catalog, objects);
        } else if (tile.IsBuildingAnchor()) {
            auto it = footprints.find(tile.ty * map.width + tile.tx);
            if (it != footprints.end()) BuildBuilding(tile, it->second, catalog, objects, buildings);
        }
    }
    return objects;
}

}  // namespace reborn

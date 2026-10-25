// game/city_builder.cpp - see city_builder.h
#include "game/city_builder.h"

#include "core/log.h"
#include "game/top_generator.h"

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
    for (const FmpObject& o : tile.objects) {
        const TileObjectDef* def = catalog.Object(o.id);
        if (!def || def->model.empty()) continue;
        LevelObject object;
        object.kind = TileCatalog::IsGroundCatalogue(TileCatalog::CatalogueOf(o.id)) ? LevelObjectKind::Ground
                                                                                    : LevelObjectKind::Accessory;
        object.render.model = def->model;
        object.render.world = Mat4::Translate({tile.x + o.dx, tile.height, tile.z + o.dz}) * Mat4::RotateY(o.rotation);
        ApplyObjectType(*def, object.render);
        out.push_back(std::move(object));
    }
}

void BuildBuilding(const FmpTile& anchor, const Footprint& footprint, const TileCatalog& catalog,
                   std::vector<LevelObject>& out) {
    const TileObjectDef* building = catalog.Building(anchor.buildingId);
    if (!building || building->model.empty()) {
        LogWarn("unknown building id %d at %d,%d", anchor.buildingId, anchor.tx, anchor.ty);
        return;
    }
    const Vec3 centre((footprint.minX + footprint.maxX + 1) * kTileSize * 0.5f, anchor.height,
                      (footprint.minY + footprint.maxY + 1) * kTileSize * 0.5f);
    const float yaw = anchor.rotation * (kPi / 2.f);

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
        out.push_back(std::move(attachment));
    }

    GenerateTops({anchor, *building, centre, yaw}, catalog, out);
}

}  // namespace

void ApplyObjectType(const TileObjectDef& def, StaticObject& object) {
    if (def.type == "alpha" || def.type == "dropshadow" || def.type == "water") {
        object.blend = BlendMode::Alpha;
    } else if (def.type == "additive") {
        object.blend = BlendMode::Additive;
        object.visibility = Visibility::NightOnly;
    }
}

std::vector<LevelObject> BuildCity(const FmpMap& map, const TileCatalog& catalog) {
    std::vector<LevelObject> objects;
    const std::unordered_map<int, Footprint> footprints = CollectFootprints(map);
    for (const FmpTile& tile : map.tiles) {
        if (!tile.IsBuilding()) {
            BuildStreetTile(tile, catalog, objects);
        } else if (tile.IsBuildingAnchor()) {
            auto it = footprints.find(tile.ty * map.width + tile.tx);
            if (it != footprints.end()) BuildBuilding(tile, it->second, catalog, objects);
        }
    }
    return objects;
}

}  // namespace reborn

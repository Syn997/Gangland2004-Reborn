// SPDX-License-Identifier: GPL-3.0-or-later
// game/economy/top_generator.cpp - see top_generator.h
#include "game/economy/top_generator.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace reborn {

namespace {

constexpr int kMaxFloors = 5;
constexpr int kDefaultFloorsForWallOnly = 3;   // building with a default wall but no default roof
constexpr int kWindowDrapeVariants = 4;        // window layers "1d".."4d" / "1n".."4n"

/// One side of the generated floors, relative to the building centre (before the building's yaw).
struct Side {
    float x, z;            // segment centre, metres
    float rotation;        // radians
    std::string layer;     // wall segment layer in the wall model ("2", "3nowindow", "corner" ...)
    int lengthInTiles;     // for window drapes
    bool hasWindows;
};

/// Wall segment layers exist for 1..4 tiles.
std::string SegmentName(int tiles) { return std::to_string(std::clamp(tiles, 1, 4)); }

std::vector<Side> SidesFor(int w, int h, int shape) {
    const float half = kTileSize * 0.5f;
    std::vector<Side> sides;
    if (shape == 1 || shape == 2) {   // L-shaped corner building; shape 2 is the mirror image
        const float mirror = shape == 2 ? -1.f : 1.f;
        sides.push_back({mirror * half, -h * half, 0, SegmentName(w - 1), w - 1, true});
        sides.push_back({-w * mirror * half, half, mirror * kPi / 2, SegmentName(h - 1), h - 1, true});
        sides.push_back({w * mirror * half, 0, -mirror * kPi / 2, SegmentName(h), h, true});
        sides.push_back({0, h * half, kPi, SegmentName(w) + "nowindow", w, false});
        if (shape == 2) sides.push_back({(w - 2) * half, (2 - h) * half, -kPi / 2, "corner", 0, false});
        else sides.push_back({(2 - w) * half, (2 - h) * half, 0, "corner", 0, false});
    } else {
        sides.push_back({0, -h * half, 0, SegmentName(w), w, true});                     // front
        sides.push_back({0, h * half, kPi, SegmentName(w) + "nowindow", w, false});      // back
        sides.push_back({w * half, 0, -kPi / 2, SegmentName(h), h, true});               // right
        sides.push_back({-w * half, 0, kPi / 2, SegmentName(h), h, true});               // left
    }
    return sides;
}

LevelObject TopPart(const std::string& model, const std::string& layer, const Mat4& world) {
    LevelObject part;
    part.kind = LevelObjectKind::BuildingTop;
    part.render.model = model;
    part.render.layers = {layer};
    part.render.world = world;
    part.render.generatedTop = true;
    return part;
}

}  // namespace

void GenerateTops(const BuildingPlacement& p, const TileCatalog& catalog, std::vector<LevelObject>& out) {
    const FmpTile& anchor = p.anchor;
    const TileObjectDef& building = p.building;

    int wallId = anchor.top.wall, floors = anchor.top.floors;
    int roofId = anchor.top.roof, windowsId = anchor.top.windows;
    if (wallId < 0 && roofId < 0) {   // the editor left the defaults
        roofId = building.defaultRoofId;
        floors = 0;
        if (roofId < 0 && building.defaultWallId >= 0) {
            wallId = building.defaultWallId;
            floors = kDefaultFloorsForWallOnly;
        }
    }
    const TileObjectDef* wall = wallId >= 0 ? catalog.TopWall(wallId) : nullptr;
    if (wall) {   // the wall style brings matching roof and windows
        if (roofId < 0) roofId = wall->roofId;
        if (windowsId < 0) windowsId = wall->windowsId;
    }
    floors = std::clamp(floors, 0, kMaxFloors);

    const int w = std::max(1, building.shopSizeX), h = std::max(1, building.shopSizeY);
    const int shape = building.shopShape;
    const float wallHeight = wall ? wall->wallHeight : 3.f;
    const float topOffset = anchor.topOffset > 0 ? anchor.topOffset : building.topOffset;
    // like the original: translate, then rotate in the translated frame
    const Mat4 base = Mat4::Translate(p.centre) * Mat4::RotateY(p.yaw) * Mat4::Translate({0, topOffset, 0});

    // --- floors
    const TileObjectDef* windows = windowsId >= 0 ? catalog.Windows(windowsId) : nullptr;
    if (wall && !wall->model.empty()) {
        const std::vector<Side> sides = SidesFor(w, h, shape);
        for (int floor = 0; floor < floors; ++floor)
            for (const Side& side : sides) {
                const Mat4 segment = base * Mat4::Translate({side.x, floor * wallHeight, side.z}) * Mat4::RotateY(side.rotation);
                out.push_back(TopPart(wall->model, side.layer, segment));

                if (!windows || windows->model.empty() || !side.hasWindows) continue;
                for (int night = 0; night < 2; ++night)
                    for (int k = 0; k < side.lengthInTiles; ++k) {
                        // vary the drape per tile, floor and building so facades do not repeat
                        const int variant = 1 + (k + floor + anchor.tx) % kWindowDrapeVariants;
                        const float offset = (k - (side.lengthInTiles - 1) * 0.5f) * kTileSize;
                        LevelObject drape = TopPart(windows->model, std::to_string(variant) + (night ? "n" : "d"),
                                                    segment * Mat4::Translate({offset, 0, 0}) * Mat4::RotateY(kPi));
                        drape.render.visibility = night ? Visibility::NightOnly : Visibility::DayOnly;
                        out.push_back(std::move(drape));
                    }
            }
    }

    // --- roof
    const TileObjectDef* roof = roofId >= 0 ? catalog.Roof(roofId) : nullptr;
    if (roof && !roof->model.empty()) {
        const bool wide = h < w;   // roof layers are named short side first
        std::string suffix;
        float rotation = 0;
        if (shape == 1) {
            suffix = wide ? "leftcorner" : "rightcorner";
            rotation = wide ? kPi / 2 : 0;
        } else if (shape == 2) {
            suffix = wide ? "rightcorner" : "leftcorner";
            rotation = wide ? -kPi / 2 : 0;
        } else if (wide) {
            rotation = kPi / 2;
        }
        char layer[48];
        std::snprintf(layer, sizeof(layer), "%dx%d%s", std::min(w, h), std::max(w, h), suffix.c_str());
        Mat4 world = base * Mat4::Translate({0, floors * wallHeight, 0});
        if (roof->mirror || roof->specialBack) world = world * Mat4::RotateY(kPi);
        out.push_back(TopPart(roof->model, layer, world * Mat4::RotateY(rotation)));
    }
}

}  // namespace reborn

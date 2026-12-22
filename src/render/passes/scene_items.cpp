// SPDX-License-Identifier: GPL-3.0-or-later
// render/passes/scene_items.cpp - the static scene sorted into items, buildings' parts, shades (members of Renderer, see renderer.h)
#include "render/renderer_internal.h"

#include "core/log.h"
#include "core/strings.h"
#include "formats/mmo_model.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <tuple>

namespace reborn {

using namespace renderer_detail;

namespace {

/// "wall7" -> true, *number = 7
bool IsWallVariant(const std::string& layerName, int* number) {
    if (layerName.size() < 5 || !StartsWith(layerName, "wall")) return false;
    for (size_t i = 4; i < layerName.size(); ++i)
        if (!std::isdigit((unsigned char)layerName[i])) return false;
    *number = std::atoi(layerName.c_str() + 4);
    return true;
}

bool IsWaterLayer(const std::string& layerName) { return StartsWith(layerName, "water"); }

/// One layer of a static object and the building part it belongs to.
struct SelectedLayer {
    const GpuLayer* layer;
    Renderer::Part part;
};

/// Layers of a building model that belong to its interior (the original merges "workzone" and
/// "operate" into "inside" when it loads a building; they hold counters, bars, gaming tables ...).
bool IsInteriorLayer(const std::string& name) {
    return name == "inside" || name == "workzone" || name == "operate" || name == "mirror" ||
           name == "animated object" || name == "door open";
}

/// Layers the original never draws: "ground" is the building's floor plate for the ground map. "outside shadow" (some
/// models spell it "outside shadows") and "misc dropshadow" are untextured boxes of the building: the original's
/// stencil shadow volumes (gangland.exe 0x5fc850, cast by the sun), which Reborn's shadow map replaces.
bool IsNeverDrawn(const std::string& name) {
    return name == "ground" || StartsWith(name, "outside shadow") || name == "misc dropshadow";
}

/// Picks the layers of a static object that should be drawn, and the part of the building each is.
///   * explicit layer list (building tops, window drapes): exactly those
///   * otherwise all layers, except
///       - facades: only the requested "wall<N>" (or the lowest N if that one does not exist)
///       - helper layers (collision, path ...) unless showHelpers
///       - the layers the original never draws (IsNeverDrawn)
std::vector<SelectedLayer> SelectLayers(const GpuModel& model, const StaticObject& object, bool showHelpers) {
    using Part = Renderer::Part;
    std::vector<SelectedLayer> result;
    const Part topOrAlways = object.generatedTop ? Part::Top : Part::Always;
    if (!object.layers.empty()) {
        for (const std::string& name : object.layers)
            if (const GpuLayer* layer = model.Layer(name)) result.push_back({layer, topOrAlways});
        return result;
    }

    int lowestWall = -1, wantedWall = -1, number;
    for (const GpuLayer& layer : model.layers) {
        if (!IsWallVariant(layer.name, &number)) continue;
        if (lowestWall < 0 || number < lowestWall) lowestWall = number;
        if (number == object.wallVariant) wantedWall = number;
    }
    const int wall = wantedWall >= 0 ? wantedWall : lowestWall;

    for (const GpuLayer& layer : model.layers) {
        const std::string& name = layer.name;
        if (IsWallVariant(name, &number)) {
            if (number == wall) result.push_back({&layer, topOrAlways});
            continue;
        }
        if (name == "ground" && object.buildingId >= 0) {
            result.push_back({&layer, Part::Underlay});
            continue;
        }
        if (IsNeverDrawn(name)) continue;
        if (object.buildingId >= 0) {   // building parts (checked before the helper words: "workzone", "door")
            if (name == "workzone physics" || name == "operate physics") continue;
            if (IsInteriorLayer(name)) {
                result.push_back({&layer, Part::Interior});
                continue;
            }
            if (name == "ceiling") {
                result.push_back({&layer, Part::Ceiling});
                continue;
            }
            if (name == "door closed") {
                result.push_back({&layer, Part::ClosedDoor});
                continue;
            }
        }
        if (!showHelpers && IsHelperLayer(name)) continue;
        if (name == "lightfromshop") continue;   // the light in front of a shop: its own night item
        result.push_back({&layer, topOrAlways});
    }
    return result;
}

}  // namespace

void Renderer::SetStaticScene(const std::vector<StaticObject>& objects) {
    mScene = objects;
    mBuildingViews.clear();
    mRuins.clear();
    mHidden.clear();
    ResetHistory();   // milestone S.2: a new level - nothing of the last frame's picture is used
    BuildItems(RenderSettings{});
}

void Renderer::BuildItems(const RenderSettings& settings) {
    mStaticShadowValid = false;
    mRainMapValid = false;
    mSceneLo = Vec3(1e9f, 1e9f, 1e9f);
    mSceneHi = Vec3(-1e9f, -1e9f, -1e9f);
    mItems.clear();
    mLamps.clear();
    mRoomLights.clear();
    mRoomBoxes.clear();
    mBuildingHasLid.clear();
    mBuildingTops.clear();
    mItemsShowHelpers = settings.showHelperLayers;

    for (size_t objectIndex = 0; objectIndex < mScene.size(); ++objectIndex) {
        const StaticObject& object = mScene[objectIndex];
        const GpuModel* model = mModels->Get(object.model);
        if (!model) continue;
        Item base;
        base.object = (int)objectIndex;
        base.model = model;
        base.world = object.world;
        base.blend = object.blend;
        base.visibility = object.visibility;
        base.building = object.buildingId;

        // one item per part, so a building can switch parts on and off every frame
        constexpr int kParts = 6;
        Item parts[kParts];
        for (int i = 0; i < kParts; ++i) {
            parts[i] = base;
            parts[i].part = (Part)i;
            // the original draws interiors without normals, i.e. unlit at their full texture colour
            parts[i].receivesShadows = (Part)i != Part::Interior;
            parts[i].emissive = (Part)i == Part::Interior || object.unlit ? 1.f : 0.f;
        }
        // the floor plate goes under the lowest floor: a sunken shop (the arms dealer's floor is 1 m below the street)
        // must not be covered by it
        float floorDepth = 0;
        if (const GpuLayer* floor = model->Layer("inside height")) floorDepth = std::min(0.f, floor->minY);
        parts[(int)Part::Underlay].world = Mat4::Translate(Vec3(0, floorDepth - 0.04f, 0)) * object.world;
        parts[(int)Part::Underlay].shade = 0.22f;
        // a lamp post (0x5248c0): "light" (the lit head) and "drop_shadow" (its pool of light on the pavement,
        // additive) only while it is lit, "no_light" (the dark head) otherwise; "post" always
        Item lampLit = base, lampDark = base, lampPool = base;
        lampLit.lampSwitch = lampDark.lampSwitch = lampPool.lampSwitch = object.lampSwitch;
        lampLit.lampLit = lampPool.lampLit = true;
        lampPool.blend = BlendMode::Additive;
        lampPool.receivesShadows = false;
        Item lampBlob = lampLit;
        lampBlob.blend = BlendMode::Alpha;
        lampBlob.classicOnly = true;
        lampBlob.receivesShadows = false;
        for (const SelectedLayer& selected : SelectLayers(*model, object, settings.showHelperLayers)) {
            const std::string name = ToLower(selected.layer->name);
            // "drop_shadow" is the small dark blob under the post (fire_hydrat_shadow_16.tga), the projected shadow the
            // original draws while the lamp is lit: Classic draws it, Modern's real shadows replace it
            if (object.lamp && name == "drop_shadow") {
                lampBlob.layers.push_back(selected.layer);
                continue;
            }
            if (object.lamp && (name == "light" || name == "no_light")) {
                (name == "light" ? lampLit : name == "no_light" ? lampDark : lampPool).layers.push_back(selected.layer);
                continue;
            }
            Item& item = parts[(int)selected.part];
            (IsWaterLayer(selected.layer->name) ? item.waterLayers : item.layers).push_back(selected.layer);
        }
        if (object.lamp) mLamps.push_back({object.world.TransformPoint(Vec3(0, 3.8f, 0)), object.lampSwitch, (int)objectIndex});
        // milestone M.2: the rooms' lamps are made from the building's box (MakeRoomLights)
        if (object.buildingId >= 0 && !parts[(int)Part::Interior].layers.empty()) {
            Vec3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
            for (int corner = 0; corner < 8; ++corner) {
                const Vec3 p(corner & 1 ? model->boundsMax[0] : model->boundsMin[0], corner & 2 ? model->boundsMax[1] : model->boundsMin[1],
                             corner & 4 ? model->boundsMax[2] : model->boundsMin[2]);
                const Vec3 w = object.world.TransformPoint(p);
                lo = Vec3(std::min(lo.x, w.x), std::min(lo.y, w.y), std::min(lo.z, w.z));
                hi = Vec3(std::max(hi.x, w.x), std::max(hi.y, w.y), std::max(hi.z, w.z));
            }
            RoomBox room;
            room.building = object.buildingId;
            room.floorY = object.world.TransformPoint(Vec3(0, floorDepth, 0)).y;
            room.x0 = lo.x, room.z0 = lo.z, room.x1 = hi.x, room.z1 = hi.z;
            mRoomBoxes.push_back(room);
        }
        if (object.buildingId >= 0 && !parts[(int)Part::Ceiling].layers.empty()) {
            if ((int)mBuildingHasLid.size() <= object.buildingId) mBuildingHasLid.resize(object.buildingId + 1, false);
            mBuildingHasLid[object.buildingId] = true;
        }
        // the model's box in the world, as a sphere (a corner of the box may be anywhere around it)
        const Vec3 lo(model->boundsMin[0], model->boundsMin[1], model->boundsMin[2]);
        const Vec3 hi(model->boundsMax[0], model->boundsMax[1], model->boundsMax[2]);
        const Vec3 centre = object.world.TransformPoint((lo + hi) * 0.5f);
        float radius = 0, top = -1e9f;
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 p((corner & 1) ? hi.x : lo.x, (corner & 2) ? hi.y : lo.y, (corner & 4) ? hi.z : lo.z);
            const Vec3 world = object.world.TransformPoint(p);
            radius = std::max(radius, Length(world - centre));
            top = std::max(top, world.y);
            mSceneLo = Vec3(std::min(mSceneLo.x, world.x), std::min(mSceneLo.y, world.y), std::min(mSceneLo.z, world.z));
            mSceneHi = Vec3(std::max(mSceneHi.x, world.x), std::max(mSceneHi.y, world.y), std::max(mSceneHi.z, world.z));
        }
        if (object.buildingId >= 0) {   // the building with its upper floors and roof (milestone G.4)
            if ((int)mBuildingTops.size() <= object.buildingId) mBuildingTops.resize(object.buildingId + 1, 0.f);
            mBuildingTops[object.buildingId] = std::max(mBuildingTops[object.buildingId], top);
        }
        for (Item& item : parts) {
            item.centre = centre;
            item.radius = radius + 2.f;   // the underlay and the floor plate sit a little lower
            if (!item.layers.empty() || !item.waterLayers.empty()) mItems.push_back(std::move(item));
        }
        for (Item* lampPart : {&lampLit, &lampDark, &lampPool, &lampBlob}) {
            lampPart->centre = centre;
            lampPart->radius = radius + 4.f;   // the pool of light reaches further than the post
            if (!lampPart->layers.empty()) mItems.push_back(std::move(*lampPart));
        }

        // the light a shop throws onto the pavement at night: additive, its material colour set to 0x1e5a5a5a
        // (gangland.exe 0x521016: 35 % grey at 12 % alpha) - a faint glow, not the texture's full white
        if (object.buildingId >= 0)
            if (const GpuLayer* light = model->Layer("lightfromshop")) {
                Item glow = base;
                glow.centre = centre;
                glow.radius = radius + 6.f;   // the light falls on the pavement in front
                glow.layers = {light};
                glow.blend = BlendMode::Additive;
                glow.visibility = Visibility::NightOnly;
                glow.receivesShadows = false;
                glow.shade = 0x5a / 255.f;
                glow.opacity = 0x1e / 255.f;
                mItems.push_back(std::move(glow));
            }
    }
    BuildSectors();
    MakeRoomLights();
    LogInfo("Renderer: %zu objects, %zu models, %zu textures", mItems.size(), mModels->Count(), mTextures->Count());
}

void Renderer::BuildSectors() {
    constexpr float kSector = 40.f, kLarge = 30.f;   // large models apart: they would blow up a square's sphere
    mSectors.clear();
    mSeenValid = false;
    std::map<std::tuple<int, int, bool>, std::vector<uint32_t>> squares;
    for (size_t i = 0; i < mItems.size(); ++i) {
        const Item& item = mItems[i];
        squares[{(int)std::floor(item.centre.x / kSector), (int)std::floor(item.centre.z / kSector), item.radius > kLarge}]
            .push_back((uint32_t)i);
    }
    for (auto& [key, items] : squares) {
        Sector sector;
        Vec3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
        for (uint32_t i : items) {
            const Vec3& c = mItems[i].centre;
            lo = Vec3(std::min(lo.x, c.x), std::min(lo.y, c.y), std::min(lo.z, c.z));
            hi = Vec3(std::max(hi.x, c.x), std::max(hi.y, c.y), std::max(hi.z, c.z));
        }
        sector.centre = (lo + hi) * 0.5f;
        for (uint32_t i : items) sector.radius = std::max(sector.radius, Length(mItems[i].centre - sector.centre) + mItems[i].radius);
        sector.items = std::move(items);
        mSectors.push_back(std::move(sector));
    }
}

const std::vector<uint32_t>& Renderer::SeenItems() {
    // (the sun's shadow pass also depends on the camera's view: not kept)
    if (mCull && !mShadowCulling && mSeenValid && std::equal(mCullViewProj.m, mCullViewProj.m + 16, mSeenViewProj.m)) return mSeenItems;
    mSeenItems.clear();
    for (const Sector& sector : mSectors) {
        if (mCull && !InView(sector.centre, sector.radius)) continue;
        for (uint32_t i : sector.items)
            if (!mCull || InView(mItems[i].centre, mItems[i].radius)) mSeenItems.push_back(i);
    }
    std::sort(mSeenItems.begin(), mSeenItems.end());   // the see-through ones are drawn in the scene's order
    mSeenValid = mCull && !mShadowCulling;
    mSeenViewProj = mCullViewProj;
    return mSeenItems;
}

void Renderer::SetInteriorFocus(const std::vector<int>& buildings, const std::vector<std::array<float, 4>>& areas,
                                float darkness) {
    mFocusBuildings = buildings;
    mFocusAreas = areas;
    mOutsideShade = buildings.empty() ? 1.f : 1.f - kOutsideDarkening * std::clamp(darkness, 0.f, 1.f);
}

void Renderer::SetHiddenObjects(const std::vector<int>& objects) {
    if (objects.empty() && mHidden.empty()) return;
    std::vector<bool> hidden(mScene.size(), false);
    for (int o : objects)
        if (o >= 0 && o < (int)hidden.size()) hidden[(size_t)o] = true;
    if (std::find(hidden.begin(), hidden.end(), true) == hidden.end()) hidden.clear();
    if (hidden == mHidden) return;
    mHidden = std::move(hidden);
    mRainMapValid = false;   // a fallen tree no longer keeps the rain off the pavement (the shadow key changes too)
}

void Renderer::SetRuins(const std::vector<int>& buildings) {
    const std::vector<bool> before = mRuins;
    mRuins.assign(mRuins.size(), false);
    for (int b : buildings) {
        if (b < 0) continue;
        if ((int)mRuins.size() <= b) mRuins.resize((size_t)b + 1, false);
        mRuins[(size_t)b] = true;
    }
    if (mRuins != before) mRainMapValid = false;   // a ruin has no roof: its rubble gets wet
}

float Renderer::ShadeOf(int building) const {
    const float burnt = building >= 0 && building < (int)mRuins.size() && mRuins[(size_t)building] ? 0.3f : 1.f;
    if (mOutsideShade >= 1.f) return burnt;
    return burnt * (std::find(mFocusBuildings.begin(), mFocusBuildings.end(), building) != mFocusBuildings.end() ? 1.f : mOutsideShade);
}

// milestone Q.11: the original lights the men in a room as by day at any hour (the room's own even light, like the
// room drawn unlit); Classic fades a man indoors to that light with the darkness - Modern has the rooms' lamps
float Renderer::CharacterGlow(const CharacterDraw& c) const {
    if (!c.indoors || mModernThisFrame) return c.highlight;
    return std::max(c.highlight, 0.8f * std::clamp(mDarkness, 0.f, 1.f));
}

float Renderer::ShadeAt(const Vec3& p) const {
    if (mOutsideShade >= 1.f) return 1.f;
    for (const auto& a : mFocusAreas)
        if (p.x >= a[0] && p.x <= a[2] && p.z >= a[1] && p.z <= a[3]) return 1.f;
    return mOutsideShade;
}

bool Renderer::PartVisible(const Item& item) const {
    if (item.part == Part::Always) return true;
    BuildingView view = BuildingView::Closed;
    if (mOpenAll) view = BuildingView::Open;
    else if (item.building >= 0 && item.building < (int)mBuildingViews.size()) view = mBuildingViews[item.building];
    if (item.building >= 0 && item.building < (int)mRuins.size() && mRuins[(size_t)item.building]) view = BuildingView::Open;
    // a building without a ceiling lid cannot be cut away (the background would show through): drawn whole
    if (view == BuildingView::CutAway &&
        (item.building >= (int)mBuildingHasLid.size() || !mBuildingHasLid[item.building]))
        view = BuildingView::Closed;
    switch (item.part) {
    case Part::Top: return view == BuildingView::Closed;
    case Part::Interior: return true;   // always loaded and drawn: a closed building's open sides show it
    case Part::Ceiling: return view == BuildingView::CutAway;
    case Part::ClosedDoor:
        return view != BuildingView::Open &&
               !(item.building >= 0 && item.building < (int)mDoorsOpen.size() && mDoorsOpen[(size_t)item.building]);
    case Part::Underlay: return view == BuildingView::Open;
    default: return true;
    }
}

// ---------------------------------------------------------------------------------------- drawing helpers

}  // namespace reborn

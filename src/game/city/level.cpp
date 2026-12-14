// SPDX-License-Identifier: GPL-3.0-or-later
// game/city/level.cpp - see level.h
#include "game/city/level.h"

#include "game/city/building_cost_map.h"

#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "game/city/city_builder.h"
#include "render/scene/lighting.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace reborn {

namespace {
const char* const kDefaultDaylight = "data/text/tileengine/daylight.ini";
}

std::vector<std::string> ListLevels() {
    std::vector<std::string> levels;
    std::set<std::string> seen;
    for (const char* list : {"data/maps/singleplayer.ini", "data/maps/multiplayer.ini"}) {
        IniFile ini;
        if (!ini.Load(list)) continue;
        for (const IniFile::Section& s : ini.Sections()) {
            const std::string path = Vfs::Normalize(s.Get("mapfile"));
            if (!path.empty() && GetVfs().Exists(path) && seen.insert(path).second) levels.push_back(path);
        }
    }
    for (const std::string& file : GetVfs().List("custom/"))
        if (EndsWith(file, "/map.ini") && seen.insert(file).second) levels.push_back(file);
    return levels;
}

bool Level::Load(const std::string& levelIniPath) {
    mPath = Vfs::Normalize(levelIniPath);
    if (!mIni.Load(mPath)) {
        LogError("level ini not found: %s", mPath.c_str());
        return false;
    }
    mName = mIni.Get("lobby", "area") + " - " + mIni.Get("lobby", "name");

    if (IsJoinedCity(mIni)) {
        // milestone U.7: several districts joined into one map (game/city/city_join.h)
        if (!JoinCity(mIni, mMap, mCatalog, mDistricts)) return false;
        LogInfo("Level '%s': %zu districts joined, %dx%d tiles", mName.c_str(), mDistricts.size(), mMap.width, mMap.height);
    } else {
        const std::string tileMap = mIni.Get("maps", "tilemap");
        std::vector<uint8_t> bytes;
        if (!GetVfs().Read(tileMap, bytes)) {
            LogError("tile map not found: %s", tileMap.c_str());
            return false;
        }
        std::string error;
        if (!mMap.Parse(bytes.data(), bytes.size(), &error)) {
            LogError("tile map %s: %s", tileMap.c_str(), error.c_str());
            return false;
        }
        LogInfo("Level '%s': %s, %dx%d tiles", mName.c_str(), tileMap.c_str(), mMap.width, mMap.height);
        mCatalog.Load(mIni.Get("tileobjects", "groundarea"), mIni.Get("tileobjects", "streetaccessoriesarea"));
        mDistricts = {{Trim(mIni.Get("lobby", "area")), mPath, 0, 0, mMap.width, mMap.height}};
    }
    // the hour the player takes over: the original simulates [Startup] SimulationSteps (default 300) steps of 100 ms
    // before (gangland.exe 0x5b1662 / 0x56d238), and its clock runs a game hour in 30 s (0x4efce0: steps x ms x
    // 0.024 / 720) - chapter 1 (StartHour 9) opens at 10:00 (milestone Q.2, measured on its colours)
    mStartHour = mIni.GetFloat("environment", "starthour", 12.f) +
                 (float)std::max(16, mIni.GetInt("startup", "simulationsteps", 300)) * 0.1f * kOriginalClockSpeed;
    mDayMusic = mIni.Get("sound", "daymusic");
    mNightMusic = mIni.Get("sound", "nightmusic");
    mBattleMusic = mIni.Get("sound", "battlemusic");   // 0x5b1719 (App::UpdateMusic)
    if (!mDaylight.Load(mIni.Get("environment", "daylightvalues", kDefaultDaylight)))
        mDaylight.Load(kDefaultDaylight);

    mObjects = BuildCity(mMap, mCatalog, mBuildings);
    mBusinesses.Load();
    // the interiors' walk data (the business part's BuildingMapFile, else found by the model's name)
    int costMaps = 0;
    for (LevelBuilding& b : mBuildings) {
        const BusinessPart* part = mBusinesses.PartForTile(b.tileId);
        b.costMap = FindCostMapFile(b.model, part ? part->buildingMapFile : std::string(), b.costMapMirror);
        costMaps += !b.costMap.empty();
    }
    LogInfo("Buildings: %zu, %d with the original's interior cost map", mBuildings.size(), costMaps);
    mPartners.assign(mBuildings.size(), -1);
    for (const LevelBuilding& b : mBuildings)
        if (mPartners[b.id] < 0) {
            const int partner = FindPartner(b.id);
            if (partner >= 0 && mPartners[partner] < 0) {
                mPartners[b.id] = partner;
                mPartners[partner] = b.id;
            }
        }
    LogInfo("Level built: %zu objects", mObjects.size());
    return true;
}

int Level::DistrictAt(const Vec3& point) const {
    for (size_t i = 0; i < mDistricts.size(); ++i)
        if (mDistricts[i].Contains(point.x, point.z)) return (int)i;
    return -1;
}

bool Level::BuildingEntrance(int buildingId, Vec3& outside) const {
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return false;
    const LevelBuilding& building = mBuildings[buildingId];

    // the original's cost map knows where the street door is
    BuildingCostMap costMap;
    Vec3 gap, out;
    if (costMap.Load(building) && costMap.Entrance(gap, out)) {
        outside = building.world.TransformPoint(gap + out * 1.5f);
        // the back part of a business (a speak-easy, a gambling den) opens into its front part: the way in is
        // the front part's street door
        const int partner = BuildingPartner(buildingId);
        if (partner >= 0 && InsideBuilding(partner, outside)) {
            Vec3 front;
            BuildingCostMap partnerMap;
            if (partnerMap.Load(mBuildings[partner]) && partnerMap.Entrance(gap, out) &&
                !InsideBuilding(buildingId, front = mBuildings[partner].world.TransformPoint(gap + out * 1.5f))) {
                outside = front;
            }
        }
        return true;
    }
    // the door in model space; the front of every building model is -Z
    Vec3 door(0, 0, -kTileSize * building.tilesZ * 0.5f);
    std::vector<uint8_t> bytes;
    MmoModel model;
    if (GetVfs().Read(building.model, bytes) && model.Parse(bytes.data(), bytes.size())) {
        const MmoLayer* layer = model.FindLayer("door closed");
        if (!layer) layer = model.FindLayer("path");
        if (layer && !layer->vertices.empty()) {
            float minX = 1e9f, maxX = -1e9f, minZ = 1e9f;
            for (const MmoVertex& v : layer->vertices) {
                minX = std::min(minX, v.pos[0]);
                maxX = std::max(maxX, v.pos[0]);
                minZ = std::min(minZ, v.pos[2]);
            }
            door = Vec3((minX + maxX) * 0.5f, 0, minZ);
        }
    }
    outside = building.world.TransformPoint(door + Vec3(0, 0, -1.5f));
    return true;
}

namespace {
bool LayerCentre(const LevelBuilding& building, const char* layerName, Vec3& point) {
    std::vector<uint8_t> bytes;
    MmoModel model;
    if (!GetVfs().Read(building.model, bytes) || !model.Parse(bytes.data(), bytes.size())) return false;
    const MmoLayer* layer = model.FindLayer(layerName);
    if (!layer || layer->vertices.empty()) return false;
    Vec3 sum;
    for (const MmoVertex& v : layer->vertices) sum = sum + Vec3(v.pos[0], 0, v.pos[2]);
    point = building.world.TransformPoint(sum * (1.f / layer->vertices.size()));
    return true;
}
}  // namespace

bool Level::DoorPoint(int buildingId, Vec3& point) const {
    return buildingId >= 0 && buildingId < (int)mBuildings.size() && LayerCentre(mBuildings[buildingId], "door closed", point);
}

bool Level::LayerBoxCentre(int buildingId, const std::string& layerName, Vec3& point) const {
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return false;
    const LevelBuilding& building = mBuildings[buildingId];
    std::vector<uint8_t> bytes;
    MmoModel model;
    if (!GetVfs().Read(building.model, bytes) || !model.Parse(bytes.data(), bytes.size())) return false;
    const MmoLayer* layer = model.FindLayer(layerName);
    if (!layer || layer->vertices.empty()) return false;
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (const MmoVertex& v : layer->vertices) {
        lo[0] = std::min(lo[0], v.pos[0]), hi[0] = std::max(hi[0], v.pos[0]);
        lo[1] = std::min(lo[1], v.pos[2]), hi[1] = std::max(hi[1], v.pos[2]);
    }
    point = building.world.TransformPoint(Vec3((lo[0] + hi[0]) * 0.5f, 0, (lo[1] + hi[1]) * 0.5f));
    return true;
}

bool Level::OfficeSeat(const Vec3& near, Vec3& seat, float& yaw) const {
    for (const LevelBuilding& building : mBuildings) {
        const float reach = std::max(building.tilesX, building.tilesZ) * kTileSize * 0.75f + kOfficeSeatReach;
        if (std::fabs(near.x - building.centre.x) > reach || std::fabs(near.z - building.centre.z) > reach) continue;
        BuildingCostMap costMap;
        Vec3 spot;
        if (!costMap.Load(building) || !costMap.WorkSpot(spot)) continue;
        spot = BuildingCostMap::ToWorld(building, spot);
        if (std::hypot(near.x - spot.x, near.z - spot.z) > kOfficeSeatReach) continue;
        seat = Vec3(spot.x, near.y, spot.z);
        std::vector<uint8_t> bytes;
        MmoModel model;
        const MmoLayer* inside = nullptr;
        if (GetVfs().Read(building.model, bytes) && model.Parse(bytes.data(), bytes.size())) inside = model.FindLayer("inside");
        if (inside) {
            constexpr float kNear = 0.9f;
            std::vector<Vec3> world(inside->vertices.size());
            float floor = 1e9f;
            for (size_t i = 0; i < world.size(); ++i) {
                const float* p = inside->vertices[i].pos;
                world[i] = building.world.TransformPoint(Vec3(p[0], p[1], p[2]));
                if (std::hypot(world[i].x - spot.x, world[i].z - spot.z) < kNear) floor = std::min(floor, world[i].y);
            }
            float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
            for (const MmoFace& face : inside->faces) {
                const Vec3& a = world[face.index[0]];
                const Vec3& b = world[face.index[1]];
                const Vec3& c = world[face.index[2]];
                const Vec3 n = Cross(b - a, c - a);
                const float length = Length(n);
                if (length < 1e-6f || std::fabs(n.y) < 0.9f * length) continue;   // a level face
                const Vec3 mid = (a + b + c) * (1.f / 3.f);
                if (mid.y < floor + 0.35f || mid.y > floor + 0.75f || std::hypot(mid.x - spot.x, mid.z - spot.z) > kNear) continue;
                for (const Vec3* v : {&a, &b, &c}) {
                    lo[0] = std::min(lo[0], v->x), hi[0] = std::max(hi[0], v->x);
                    lo[1] = std::min(lo[1], v->z), hi[1] = std::max(hi[1], v->z);
                }
            }
            if (lo[0] <= hi[0]) seat = Vec3((lo[0] + hi[0]) * 0.5f, near.y, (lo[1] + hi[1]) * 0.5f);
        }
        Vec3 desk;
        const int id = (int)(&building - mBuildings.data());
        yaw = std::atan2(near.x - seat.x, near.z - seat.z);
        if (LayerBoxCentre(id, "workzone", desk)) yaw = std::atan2(-(desk.x - seat.x), -(desk.z - seat.z));   // facing = (-sin, -cos)
        // a little towards the desk: the IN_OFFICE animation leans back, and from the seat's middle his head and
        // shoulders went through the backrest
        seat = seat + Vec3(-std::sin(yaw), 0, -std::cos(yaw)) * kOfficeSeatForward;
        return true;
    }
    return false;
}

std::vector<std::array<float, 4>> Level::Tables(int buildingId) const {
    std::vector<std::array<float, 4>> tables;
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return tables;
    const LevelBuilding& building = mBuildings[buildingId];
    std::vector<uint8_t> bytes;
    MmoModel model;
    if (!GetVfs().Read(building.model, bytes) || !model.Parse(bytes.data(), bytes.size())) return tables;
    for (const MmoLayer& layer : model.layers) {
        if (layer.vertices.empty() || ToLower(layer.name).rfind("collision ", 0) != 0) continue;
        float top = -1e9f, bottom = 1e9f;
        std::array<float, 4> box = {1e9f, 1e9f, -1e9f, -1e9f};
        for (const MmoVertex& v : layer.vertices) {
            top = std::max(top, v.pos[1]);
            bottom = std::min(bottom, v.pos[1]);
            const Vec3 p = building.world.TransformPoint(Vec3(v.pos[0], 0, v.pos[2]));
            box = {std::min(box[0], p.x), std::min(box[1], p.z), std::max(box[2], p.x), std::max(box[3], p.z)};
        }
        const float area = (box[2] - box[0]) * (box[3] - box[1]);
        if (top >= 0.6f && top <= 0.95f && bottom > -0.3f && area > 0.2f && area < 8.f) tables.push_back(box);
    }
    return tables;
}

bool Level::BusinessWorkPoint(int buildingId, Vec3& point, int* partWithPoint) const {
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return false;
    const int partner = BuildingPartner(buildingId);
    for (const char* layer : {"operate", "workzone"})
        for (int id : {buildingId, partner})
            if (id >= 0 && LayerCentre(mBuildings[id], layer, point)) {
                if (partWithPoint) *partWithPoint = id;
                return true;
            }
    return false;
}

bool Level::BuildingWorkPoint(int buildingId, Vec3& point) const {
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return false;
    return LayerCentre(mBuildings[buildingId], "operate", point) || LayerCentre(mBuildings[buildingId], "workzone", point);
}

int Level::BuildingPartner(int buildingId) const {
    if (buildingId < 0 || buildingId >= (int)mPartners.size()) return -1;
    return mPartners[buildingId];
}

int Level::FindPartner(int buildingId) const {
    const LevelBuilding& b = mBuildings[buildingId];
    // the two halves stand back to back: touching footprints, side by side along one world axis
    // (the map's rotations differ between the halves of corner businesses, so the axis is not used)
    auto touching = [&](const LevelBuilding& other) {
        const float dx = std::fabs(other.centre.x - b.centre.x), dz = std::fabs(other.centre.z - b.centre.z);
        const float sumX = (b.tilesX + other.tilesX) * kTileSize * 0.5f, sumZ = (b.tilesZ + other.tilesZ) * kTileSize * 0.5f;
        return (std::fabs(dx - sumX) < 1.f && dz < 1.f) || (std::fabs(dz - sumZ) < 1.f && dx < 1.f);
    };
    // 1. the business files: a [FRONT] and the [BACK] of its file (backs are shared by several files)
    if (const BusinessPart* part = mBusinesses.PartForTile(b.tileId)) {
        for (const LevelBuilding& other : mBuildings) {
            if (other.id == b.id || mPartners[other.id] >= 0 || !touching(other)) continue;
            const BusinessPart* otherPart = mBusinesses.PartForTile(other.tileId);
            if (!otherPart || otherPart->front == part->front) continue;
            const LevelBuilding& frontBuilding = part->front ? b : other;
            const LevelBuilding& backBuilding = part->front ? other : b;
            const BusinessDef* def = mBusinesses.DefOf(part->front ? part : otherPart);
            if (def && BusinessCatalog::HasTile(def->back, backBuilding.tileId) && frontBuilding.id != backBuilding.id)
                return other.id;
        }
    }
    // 2. model names ("..._front" and "..._back")
    const std::string model = ToLower(b.model);
    const bool front = model.find("_front") != std::string::npos, back = model.find("_back") != std::string::npos;
    if (!front && !back) return -1;
    for (const LevelBuilding& other : mBuildings) {
        if (other.id == b.id || mPartners[other.id] >= 0) continue;
        if (ToLower(other.model).find(front ? "_back" : "_front") == std::string::npos) continue;
        if (touching(other)) return other.id;
    }
    return -1;
}

bool Level::BuildingToWorld(int buildingId, float x, float y, Vec3& out) const {
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return false;
    // work in the frame of the business's front part
    int frontId = buildingId;
    const int partner = BuildingPartner(buildingId);
    if (partner >= 0) {
        const BusinessPart* part = mBusinesses.PartForTile(mBuildings[buildingId].tileId);
        const bool isBack = part ? !part->front : ToLower(mBuildings[buildingId].model).find("_back") != std::string::npos;
        if (isBack) frontId = partner;
    }
    const LevelBuilding& front = mBuildings[frontId];
    const float width = std::min(front.tilesX, front.tilesZ) * kTileSize;   // 2x2 part: 10 x 10 m
    const float partDepth = std::max(front.tilesX, front.tilesZ) * kTileSize;
    const float depth = partDepth * (BuildingPartner(frontId) >= 0 ? 2.f : 1.f);
    // model frame of the front part: centred, front wall at -Z; the business ends at -partDepth/2 + depth
    const float modelX = x - width * 0.5f;
    const float modelZ = -partDepth * 0.5f + depth - y;
    out = front.world.TransformPoint(Vec3(modelX, 0, modelZ));
    return true;
}

bool Level::WorldToBuilding(int buildingId, const Vec3& point, float& x, float& y) const {
    // BuildingToWorld is affine in (x, y): solve it from three points
    Vec3 o, ex, ey;
    if (!BuildingToWorld(buildingId, 0, 0, o) || !BuildingToWorld(buildingId, 1, 0, ex) || !BuildingToWorld(buildingId, 0, 1, ey))
        return false;
    const float ax = ex.x - o.x, az = ex.z - o.z, bx = ey.x - o.x, bz = ey.z - o.z;
    const float det = ax * bz - az * bx;
    if (std::fabs(det) < 1e-6f) return false;
    const float px = point.x - o.x, pz = point.z - o.z;
    x = (px * bz - pz * bx) / det;
    y = (ax * pz - az * px) / det;
    return true;
}

bool Level::InsideBuilding(int buildingId, const Vec3& point, float margin) const {
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return false;
    const LevelBuilding& b = mBuildings[buildingId];   // footprints are axis aligned (quarter turns)
    const float halfX = b.tilesX * kTileSize * 0.5f + margin, halfZ = b.tilesZ * kTileSize * 0.5f + margin;
    return std::fabs(point.x - b.centre.x) <= halfX && std::fabs(point.z - b.centre.z) <= halfZ;
}

std::vector<StaticObject> Level::RenderObjects() const {
    std::vector<StaticObject> result;
    result.reserve(mObjects.size());
    for (const LevelObject& o : mObjects) result.push_back(o.render);
    return result;
}

}  // namespace reborn

// game/level.cpp - see level.h
#include "game/level.h"

#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "game/city_builder.h"

#include <algorithm>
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
    mStartHour = mIni.GetFloat("environment", "starthour", 12.f);
    mDayMusic = mIni.Get("sound", "daymusic");
    mNightMusic = mIni.Get("sound", "nightmusic");
    if (!mDaylight.Load(mIni.Get("environment", "daylightvalues", kDefaultDaylight)))
        mDaylight.Load(kDefaultDaylight);

    mObjects = BuildCity(mMap, mCatalog, mBuildings);
    LogInfo("Level built: %zu objects", mObjects.size());
    return true;
}

bool Level::BuildingEntrance(int buildingId, Vec3& outside) const {
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return false;
    const LevelBuilding& building = mBuildings[buildingId];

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
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return -1;
    const LevelBuilding& b = mBuildings[buildingId];
    const std::string model = ToLower(b.model);
    const bool front = model.find("_front") != std::string::npos, back = model.find("_back") != std::string::npos;
    if (!front && !back) return -1;
    // the partner stands directly behind the front (or in front of the back), one footprint away
    const float depth = std::max(b.tilesX, b.tilesZ) * kTileSize;
    const Vec3 forward = b.world.TransformPoint(Vec3(0, 0, -1)) - b.world.TransformPoint(Vec3(0, 0, 0));
    const Vec3 expected = b.centre + forward * (front ? -depth : depth);
    for (const LevelBuilding& other : mBuildings) {
        if (other.id == b.id) continue;
        const std::string otherModel = ToLower(other.model);
        if (otherModel.find(front ? "_back" : "_front") == std::string::npos) continue;
        if (DistanceXZ(other.centre, expected) < 1.f) return other.id;
    }
    return -1;
}

bool Level::BuildingToWorld(int buildingId, float x, float y, Vec3& out) const {
    if (buildingId < 0 || buildingId >= (int)mBuildings.size()) return false;
    // work in the frame of the business's front part
    int frontId = buildingId;
    if (ToLower(mBuildings[buildingId].model).find("_back") != std::string::npos) {
        const int partner = BuildingPartner(buildingId);
        if (partner >= 0) frontId = partner;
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

std::vector<StaticObject> Level::RenderObjects() const {
    std::vector<StaticObject> result;
    result.reserve(mObjects.size());
    for (const LevelObject& o : mObjects) result.push_back(o.render);
    return result;
}

}  // namespace reborn

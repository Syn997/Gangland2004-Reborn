// SPDX-License-Identifier: GPL-3.0-or-later
// game/world/vehicles.cpp - see vehicles.h
#include "game/world/vehicles.h"

#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "formats/mmo_model.h"
#include "render/assets/model_cache.h"

#include <algorithm>
#include <filesystem>
#include <cmath>

namespace reborn {

namespace {

const char* const kVehiclePropertiesDir = "data/text/vehicleproperties/";

/// Centre of a layer's bounding box; `radius` receives half its height (wheel radius).
Vec3 LayerCentre(const MmoModel& model, const std::string& layerName, float* radius) {
    const MmoLayer* layer = model.FindLayer(layerName);
    if (!layer || layer->vertices.empty()) return {};
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (const MmoVertex& v : layer->vertices)
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], v.pos[k]);
            hi[k] = std::max(hi[k], v.pos[k]);
        }
    if (radius) *radius = (hi[1] - lo[1]) * 0.5f;
    return {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f};
}

}  // namespace

VehicleLibrary& GetVehicles() {
    static VehicleLibrary library;
    return library;
}

namespace {

const char* const kVehicleModelDir = "data/models/vehicles/";

std::string FileStem(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = file.find_last_of('.');
    return dot == std::string::npos ? file : file.substr(0, dot);
}

/// Vehicle types: every property ini with a model ("police" -> policecruiser.mmo), plus vehicle
/// models no ini refers to (they drive with default properties). Lower-case id -> property ini
/// path ("" = defaults) and model path.
struct VehicleIndexEntry {
    std::string propertiesIni, model;
};

std::map<std::string, VehicleIndexEntry> BuildVehicleIndex() {
    std::map<std::string, VehicleIndexEntry> index;
    std::map<std::string, std::string> idByModel;
    for (const std::string& path : GetVfs().List(kVehiclePropertiesDir)) {
        if (!EndsWith(path, ".ini")) continue;
        IniFile ini;
        if (!ini.Load(path)) continue;
        const std::string model = Vfs::Normalize(ini.Get("visual", "objectfile"));
        if (model.empty() || !GetVfs().Exists(model)) continue;   // descriptor.ini is a template
        const std::string id = FileStem(path);
        index[id] = {path, model};
        idByModel[model] = id;
    }
    for (const std::string& model : GetVfs().List(kVehicleModelDir))
        if (EndsWith(model, ".mmo") && !idByModel.count(model)) index[FileStem(model)] = {"", model};
    return index;
}

const std::map<std::string, VehicleIndexEntry>& VehicleIndex() {
    static const std::map<std::string, VehicleIndexEntry> index = BuildVehicleIndex();
    return index;
}

/// Accepts a type id ("police") or a model name ("policecruiser").
const VehicleIndexEntry* FindVehicle(const std::string& id) {
    const auto& index = VehicleIndex();
    auto it = index.find(id);
    if (it != index.end()) return &it->second;
    for (const auto& entry : index)
        if (FileStem(entry.second.model) == id) return &entry.second;
    return nullptr;
}

}  // namespace

std::vector<std::string> VehicleLibrary::AvailableIds() {
    std::vector<std::string> ids;
    for (const auto& entry : VehicleIndex()) ids.push_back(entry.first);
    return ids;
}

VehicleType* VehicleLibrary::Get(const std::string& idIn, ModelCache& models) {
    const std::string id = ToLower(idIn);
    auto it = mTypes.find(id);
    if (it != mTypes.end()) return it->second.get();

    std::unique_ptr<VehicleType> type;
    if (const VehicleIndexEntry* entry = FindVehicle(id)) {
        type = std::make_unique<VehicleType>();
        type->id = id;
        type->model = entry->model;
        IniFile ini;
        // 0x4df710: TOWNCAR, HUMVEE, VIPER, CHRYSLER, TRUCK and POLICE have their own engine, the rest the mini's
        static const char* const kEngines[][2] = {{"towncar", "towncar"}, {"humvee", "hummer"}, {"viper", "viper"},
                                                  {"chrysler", "chrysler"}, {"truck", "truck"}, {"police", "police"}};
        const std::string iniName = ToLower(std::filesystem::path(entry->propertiesIni).stem().string());
        for (const auto& engine : kEngines)
            if (iniName == engine[0]) type->engineSound = std::string("data/sound/vehicle/") + engine[1] + ".wav";
        if (!entry->propertiesIni.empty() && ini.Load(entry->propertiesIni)) {
            type->maxSpeed = ini.GetFloat("engine", "maxenginespeed", type->maxSpeed);
            type->minSpeed = ini.GetFloat("engine", "minenginespeed", type->minSpeed);
            type->acceleration = ini.GetFloat("engine", "engineacceleration", type->acceleration);
            type->slowDown = ini.GetFloat("engine", "engineslowdown", type->slowDown);
            type->maxSteerAngle = ini.GetFloat("steering", "maxsteerangle", type->maxSteerAngle);
            type->lightPosition = Vec3(ini.GetFloat("visual", "lightposx", type->lightPosition.x),
                                       ini.GetFloat("visual", "lightposy", type->lightPosition.y),
                                       ini.GetFloat("visual", "lightposz", type->lightPosition.z));
            type->turnSpeed = ini.GetFloat("steering", "turnspeed", type->turnSpeed);
            type->armor = ini.GetFloat("gamelogic", "armor", 1.f);
            type->collisionArmor = ini.GetFloat("gamelogic", "collisionarmor", 0.2f);
            type->smokePosition = Vec3(ini.GetFloat("visual", "smokeposx", 1.5f), ini.GetFloat("visual", "smokeposy", 1.f),
                                       ini.GetFloat("visual", "smokeposz", 0.f));
            type->exhaustPosition = Vec3(ini.GetFloat("visual", "exhaustposx", type->exhaustPosition.x),
                                         ini.GetFloat("visual", "exhaustposy", type->exhaustPosition.y),
                                         ini.GetFloat("visual", "exhaustposz", type->exhaustPosition.z));
            type->exhaustColor = Vec3(ini.GetFloat("visual", "exhaustcolorr", 45) / 255.f,
                                      ini.GetFloat("visual", "exhaustcolorg", 45) / 255.f,
                                      ini.GetFloat("visual", "exhaustcolorb", 45) / 255.f);
            type->exhaustAlpha = ini.GetFloat("visual", "exhaustcolora", 30) / 255.f;
            type->exhaustGravity = ini.GetFloat("visual", "exhaustgravity", -3.f);   // 0x4df710 defaults
            type->exhaustDecay = ini.GetFloat("visual", "exhaustdecayspeed", 2.f);
            type->exhaustRaise = ini.GetFloat("visual", "exhaustraisetime", 0.3f);
            type->exhaustVertical = ini.GetFloat("visual", "exhaustvertical", 0.f) != 0.f;
        }
        type->gpu = models.Get(type->model);
        MeasureModel(*type);
        if (!type->gpu) {
            LogWarn("vehicle %s has no model", id.c_str());
            type.reset();
        }
    } else {
        LogWarn("unknown vehicle type %s", id.c_str());
    }
    return mTypes.emplace(id, std::move(type)).first->second.get();
}

void VehicleLibrary::MeasureModel(VehicleType& type) {
    // wheel pivots and size are measured from the model's layers
    std::vector<uint8_t> bytes;
    MmoModel mmo;
    if (!GetVfs().Read(type.model, bytes) || !mmo.Parse(bytes.data(), bytes.size())) return;
    type.frontLeftPivot = LayerCentre(mmo, "frontwheelleft", &type.wheelRadius);
    type.frontRightPivot = LayerCentre(mmo, "frontwheelright", nullptr);
    type.rearPivot = LayerCentre(mmo, "rearwheels", nullptr);
    type.halfLength = std::max(std::fabs(mmo.boundsMin[0]), std::fabs(mmo.boundsMax[0]));
    // the body's footprint: the model's bounds also hold the headlight beams ("light", metres ahead of the car)
    if (const MmoLayer* footprint = mmo.FindLayer("collisioncar")) {
        float lo = 1e9f, hi = -1e9f, back = 1e9f, front = -1e9f;
        for (const MmoVertex& v : footprint->vertices) {
            lo = std::min(lo, v.pos[2]);
            hi = std::max(hi, v.pos[2]);
            back = std::min(back, v.pos[0]);
            front = std::max(front, v.pos[0]);
        }
        type.halfWidth = (hi - lo) * 0.5f;
        if (front > back) type.halfLength = std::max(std::fabs(back), std::fabs(front));
    }
}

void Vehicle::Integrate(float dt) {
    if (!type) return;
    const float wheelBase = std::max(1.f, type->frontLeftPivot.x - type->rearPivot.x);
    yaw += speed * std::tan(steerAngle * kPi / 180.f) / wheelBase * dt;
    position += Forward() * (speed * dt);
    wheelSpin -= speed / std::max(0.1f, type->wheelRadius) * dt;
}

void Vehicle::AppendDraws(std::vector<DynamicDraw>& out, bool night, uint32_t motion) const {
    if (!type || !type->gpu) return;
    const GpuModel* model = type->gpu;
    const Mat4 body = World();

    DynamicDraw bodyDraw;
    bodyDraw.model = model;
    bodyDraw.world = body;
    bodyDraw.tint = tint;
    bodyDraw.motion = motion;
    if (const GpuLayer* layer = model->Layer(night ? "night" : "day")) bodyDraw.layers.push_back(layer);
    else if (const GpuLayer* day = model->Layer("day")) bodyDraw.layers.push_back(day);
    out.push_back(bodyDraw);

    // wheels: spin around the axle (Z) through the wheel centre, front wheels also steer (Y)
    auto wheel = [&](const char* layerName, const Vec3& pivot, float steerDegrees, uint32_t part) {
        const GpuLayer* layer = model->Layer(layerName);
        if (!layer) return;
        DynamicDraw w;
        w.model = model;
        w.layers = {layer};
        w.motion = motion ? motion + part : 0;
        w.world = body * Mat4::Translate(pivot) * Mat4::RotateY(steerDegrees * kPi / 180.f) *
                  Mat4::RotateZ(wheelSpin) * Mat4::Translate(pivot * -1.f);
        out.push_back(w);
    };
    wheel("frontwheelleft", type->frontLeftPivot, steerAngle, 1);
    wheel("frontwheelright", type->frontRightPivot, steerAngle, 2);
    wheel("rearwheels", type->rearPivot, 0, 3);

    if (night || lightsOn) {
        uint32_t part = 4;
        for (const char* lightLayer : {"light", "lightcar"}) {
            ++part;
            const GpuLayer* layer = model->Layer(lightLayer);
            if (!layer) continue;
            DynamicDraw light;
            light.model = model;
            light.layers = {layer};
            light.world = body;
            light.blend = BlendMode::Additive;
            light.emissive = std::string(lightLayer) == "lightcar" ? 1.f : 0.f;
            light.headlight = true;
            light.motion = motion ? motion + part : 0;
            out.push_back(light);
        }
    }
}

}  // namespace reborn

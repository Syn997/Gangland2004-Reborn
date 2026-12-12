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
#include <cstdlib>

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

/// "(PosX=-0.24, PosY=1.29, PosZ=-0.872, Dir=270, Arc=140, ShotDelayMs=90, Damage=25)" ([GameLogic] FiringPositionN)
VehicleType::FiringPosition ParseFiringPosition(const std::string& text) {
    VehicleType::FiringPosition f;
    std::string list = text;
    std::replace(list.begin(), list.end(), '(', ' ');
    std::replace(list.begin(), list.end(), ')', ' ');
    for (const std::string& part : SplitList(list, ',')) {
        const size_t eq = part.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = ToLower(Trim(part.substr(0, eq)));
        const float value = (float)std::atof(Trim(part.substr(eq + 1)).c_str());
        if (key == "posx") f.position.x = value;
        else if (key == "posy") f.position.y = value;
        else if (key == "posz") f.position.z = value;
        else if (key == "dir") f.direction = value;
        else if (key == "arc") f.arc = value;
    }
    return f;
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
            type->mass = std::max(50.f, ini.GetFloat("physics", "mass", type->mass));
            type->slide = std::clamp(ini.GetFloat("steering", "slide", type->slide), 0.f, 1.f);
            type->banking = std::clamp(ini.GetFloat("visual", "banking", type->banking), 0.f, 1.f);
            type->rolling = std::clamp(ini.GetFloat("visual", "rolling", type->rolling), 0.f, 1.f);
            type->roadDampening = std::clamp(ini.GetFloat("collision", "roadenginespeeddampening", type->roadDampening), 0.f, 1.f);
            type->carDampening = std::clamp(ini.GetFloat("collision", "vehicleenginespeeddampening", type->carDampening), 0.f, 1.f);
            for (int seat = 1; seat <= 8; ++seat) {
                const std::string text = ini.Get("gamelogic", "firingposition" + std::to_string(seat));
                if (text.empty()) break;
                type->firingPositions.push_back(ParseFiringPosition(text));
            }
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
        // T.6: the body as it is drawn, for crashes and people - the footprint is not centred on the car's origin
        // (towncar: 2.1 m behind it, 3.1 m ahead) and the painted body is a little wider (yellowcab: 1.21 to 1.01 m)
        if (front > back) {
            type.bodyHalfLength = (front - back) * 0.5f;
            type.bodyCentre = (front + back) * 0.5f;
        }
        type.bodyHalfWidth = type.halfWidth;
        if (const MmoLayer* body = mmo.FindLayer("day"))
            for (const MmoVertex& v : body->vertices)
                type.bodyHalfWidth = std::max(type.bodyHalfWidth, std::fabs(v.pos[2]));
    }
}

void Vehicle::Integrate(float dt) {
    if (!type) return;
    const float wheelBase = std::max(1.f, type->frontLeftPivot.x - type->rearPivot.x);
    yaw += speed * std::tan(steerAngle * kPi / 180.f) / wheelBase * dt;
    position += Forward() * (speed * dt);
    wheelSpin -= speed / std::max(0.1f, type->wheelRadius) * dt;
}

void Vehicle::Handle(float throttle, float steer, bool brake, float drag, float dt) {
    if (!type) return;
    const VehicleType& t = *type;
    const float top = std::max(1.f, t.maxSpeed) * drag, back = std::min(-0.5f, t.minSpeed) * drag;
    const float brakeHard = std::max(9.f, t.slowDown * 4.f);
    const float before = speed;
    // steering: nearly full lock when slow, half of it at top speed; the wheels turn in quickly
    const float pace = std::min(1.f, std::fabs(speed) / std::max(1.f, t.maxSpeed));
    const float lock = t.maxSteerAngle * (0.85f - 0.35f * pace);
    steerAngle += (steer * lock - steerAngle) * std::min(1.f, dt * 9.f);
    // along the car: gas (falling off towards top speed), the brakes, reverse; with nothing pressed it rolls out
    auto towardsZero = [&](float rate) { speed = speed > 0 ? std::max(0.f, speed - rate * dt) : std::min(0.f, speed + rate * dt); };
    if (brake) {
        towardsZero(brakeHard);
    } else if (throttle > 0) {
        if (speed < -0.2f) towardsZero(brakeHard);
        else if (speed < top) speed = std::min(top, speed + t.acceleration * throttle * (1.f - 0.85f * (speed / top) * (speed / top)) * dt);
        else towardsZero(t.slowDown * 2.f);   // faster than this ground allows (off the road)
    } else if (throttle < 0) {
        if (speed > 0.2f) towardsZero(brakeHard);
        else if (speed > back) speed = std::max(back, speed + t.acceleration * 0.6f * throttle * dt);
        else towardsZero(t.slowDown * 2.f);
    } else {
        towardsZero(t.slowDown);
    }
    // the turn the wheels ask for (bicycle model), less of it while the car slides; reached quickly
    const float wheelBase = std::max(1.f, t.frontLeftPivot.x - t.rearPivot.x);
    const float wanted = speed * std::tan(steerAngle * kPi / 180.f) / wheelBase / (1.f + 0.3f * std::fabs(sideSpeed));
    yawRate += (wanted - yawRate) * std::min(1.f, dt * 10.f);
    // the car turns, its motion goes on: the part of it that is now sideways ...
    const float turn = yawRate * dt;
    yaw += turn;
    const float forward = speed - sideSpeed * turn;
    sideSpeed += speed * turn;
    speed = forward;
    // ... is taken away by the tyres, as far as they grip (about 1.5 g for a car that hardly slides, 0.8 g for the
    // towncar); what is left is a slide, which also scrubs speed
    const float grip = 9.81f * std::clamp(1.55f - t.slide * 2.5f, 0.6f, 1.6f) * dt;
    sideSpeed = std::fabs(sideSpeed) <= grip ? 0.f : sideSpeed - (sideSpeed > 0 ? grip : -grip);
    if (sideSpeed != 0) towardsZero(std::fabs(sideSpeed) * 0.5f);
    sliding = std::fabs(sideSpeed) > 1.f || (brake && std::fabs(speed) > 5.f) ||
              (throttle * speed < 0 && std::fabs(speed) > 5.f);   // braking hard at speed: the tyres squeal too
    position += (Forward() * speed + Right() * sideSpeed) * dt;
    wheelSpin -= speed / std::max(0.1f, t.wheelRadius) * dt;
    Settle(speed * yawRate, dt > 0 ? (speed - before) / dt : 0.f, dt);
}

void Vehicle::Settle(float lateral, float longitudinal, float dt) {
    const float leanBy = type ? 0.004f + type->banking * 0.02f : 0.006f;
    const float dipBy = type ? 0.002f + type->rolling * 0.008f : 0.003f;
    const float rollTarget = std::clamp(lateral * leanBy, -0.07f, 0.07f);   // out of the curve
    const float pitchTarget = std::clamp(longitudinal * dipBy, -0.06f, 0.05f);   // braking: the nose goes down
    roll += (rollTarget - roll) * std::min(1.f, dt * 7.f);
    pitch += (pitchTarget - pitch) * std::min(1.f, dt * 7.f);
    liftSpeed += (-60.f * lift - 7.f * liftSpeed) * dt;   // a spring, a little bouncy (1.2 Hz)
    lift = std::max(-0.04f, lift + liftSpeed * dt);
}

void Vehicle::AppendDraws(std::vector<DynamicDraw>& out, bool night, uint32_t motion) const {
    if (!type || !type->gpu) return;
    const GpuModel* model = type->gpu;
    const Mat4 body = World();

    DynamicDraw bodyDraw;
    bodyDraw.model = model;
    // milestone T.6: the body on its springs (a kerb's bump, the lean in a curve); wheels and lights stay put
    bodyDraw.world = lift != 0 || pitch != 0 || roll != 0
                         ? body * Mat4::Translate(Vec3(0, lift, 0)) * Mat4::RotateZ(pitch) * Mat4::RotateX(roll)
                         : body;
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

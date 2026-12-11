// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/world/vehicles.h - Cars: types from data/text/vehicleproperties/*.ini, models from data/models/vehicles
// =====================================================================================================
//  A vehicle model has layers
//      day / night                   body (the night body has lit windows)
//      frontwheelleft/-right         steered and spinning wheels
//      rearwheels                    spinning wheels
//      light                         headlight cones (additive)
//      lightcar                      glowing lamps (additive)
//      collisioncar, selectionhigh   footprint and selection outline
//  Models face +X; wheels spin around the model's Z axis.
//
//  Driving uses a simple bicycle model: the yaw rate follows from speed, steering angle and the
//  distance between the axles.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/scene/scene_types.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace reborn {

class ModelCache;
struct GpuModel;

struct VehicleType {
    std::string id, model;
    // [Engine] / [Steering] of the vehicle's ini (m/s, m/s^2, degrees)
    float maxSpeed = 9, minSpeed = -4.5f, acceleration = 7, slowDown = 3.5f;
    float maxSteerAngle = 60, turnSpeed = 50;
    // the engine's loop (gangland.exe 0x4df710: by the vehicle's type, everything else the mini's)
    std::string engineSound = "data/sound/vehicle/mini.wav";
    // [Visual] LightPosX/Y/Z: where the headlights' light sits (model space, +X ahead; 0x4ddf20)
    Vec3 lightPosition{3.5f, 2.2f, 0.f};
    // [Visual] Exhaust*: the exhaust smoke (milestone G.9; 0x4df710 reads them into a SmokeParticleSystem)
    Vec3 exhaustPosition{-2.4f, 0.3f, 0.5f};   // model space, +X ahead
    Vec3 exhaustColor{0.18f, 0.18f, 0.18f};
    float exhaustAlpha = 30 / 255.f;
    float exhaustGravity = -3.f, exhaustDecay = 2.f, exhaustRaise = 0.3f;
    bool exhaustVertical = false;
    // measured from the model
    // [GameLogic] Armor / CollisionArmor (0x4d3540): the share of a hit / crash a car takes; [Visual] SmokePos
    float armor = 1.f, collisionArmor = 0.2f;
    Vec3 smokePosition{1.5f, 1.f, 0.f};
    float wheelRadius = 0.36f;
    Vec3 frontLeftPivot, frontRightPivot, rearPivot;
    float halfLength = 2.4f, halfWidth = 1.f;
    const GpuModel* gpu = nullptr;
};

struct Vehicle {
    VehicleType* type = nullptr;
    Vec3 position;
    float yaw = 0;            // radians; 0 = facing +X
    float speed = 0;          // m/s, forward positive
    float steerAngle = 0;     // degrees, positive = left
    float wheelSpin = 0;      // radians
    bool lightsOn = false;    // headlights by day (always on at night)
    Vec3 tint{1, 1, 1};

    Vec3 Forward() const { return {std::cos(yaw), 0, -std::sin(yaw)}; }
    Mat4 World() const { return Mat4::Translate(position) * Mat4::RotateY(yaw); }
    void Integrate(float dt);
    /// Body, wheels and lights for this frame. `motion`: MotionKey of the car (its parts get their own part numbers), so
    /// the temporal anti-aliasing knows where they were (milestone S.2); 0 = none.
    void AppendDraws(std::vector<DynamicDraw>& out, bool night, uint32_t motion = 0) const;
};

class VehicleLibrary {
public:
    /// A property ini name ("police", "towncar") or a model name ("policecruiser", "yellowcab").
    /// Loads on first use; null if the type does not exist.
    VehicleType* Get(const std::string& id, ModelCache& models);
    /// Every vehicle the game (and mods) provide: data/text/vehicleproperties/*.ini with an
    /// ObjectFile, plus models in data/models/vehicles/ that no ini refers to.
    static std::vector<std::string> AvailableIds();

private:
    static void MeasureModel(VehicleType& type);

    std::map<std::string, std::unique_ptr<VehicleType>> mTypes;
};

/// The engine-wide vehicle library.
VehicleLibrary& GetVehicles();

}  // namespace reborn

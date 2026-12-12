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
//
//  Milestone T.6, the car driven with the keys (Vehicle::Handle): Reborn's own handling on the type's values. The
//  car keeps a sideways speed as well as its forward one: turning faster than its tyres grip lets it slide (the
//  type's [Steering] Slide: towncar 0.29 slides, the viper 0.05 grips), the body leans in curves ([Visual] Banking)
//  and dips when braking ([Visual] Rolling), and kerbs give it a little bump. Integrate() stays the AI's rule.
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
    // milestone T.6 (key driving): [Physics] Mass (kg), [Steering] Slide, [Visual] Banking / Rolling, and [Collision]
    // Road- / VehicleEnginespeedDampening - read by gangland.exe (0x4df710 lists them) but how it used them was not
    // traced; Reborn: the share of the speed kept by the bounce off a wall / another car
    float mass = 800.f, slide = 0.08f, banking = 0.1f, rolling = 0.2f;
    float roadDampening = 0.8f, carDampening = 0.8f;
    /// [GameLogic] FiringPositionN = (PosX, PosY, PosZ, Dir, Arc, ShotDelayMs, Damage): where the man on seat N
    /// shoots from (model space, +X ahead) and the arc he covers (Dir in degrees from +X towards +Z). In the data, not
    /// used by the original (its men get out to fight); Reborn's drive-by uses position and arc.
    struct FiringPosition {
        Vec3 position;
        float direction = 0, arc = 140;   // degrees
    };
    std::vector<FiringPosition> firingPositions;
    Vec3 smokePosition{1.5f, 1.f, 0.f};
    float wheelRadius = 0.36f;
    Vec3 frontLeftPivot, frontRightPivot, rearPivot;
    float halfLength = 2.4f, halfWidth = 1.f;
    /// T.6: the body's footprint for crashes and people (collisioncar's length, the drawn body's width), its middle
    /// bodyCentre metres ahead of the origin; halfLength / halfWidth above are centred on the origin (walk grid, traffic)
    float bodyHalfLength = 2.4f, bodyHalfWidth = 1.f, bodyCentre = 0;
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
    // milestone T.6 (Handle): the sideways slide, the turn, and how the body moves on its springs (drawn only)
    float sideSpeed = 0;      // m/s, positive = towards the car's right
    float yawRate = 0;        // radians a second, positive = turning left
    float lift = 0, liftSpeed = 0;   // metres: a kerb's bump
    float pitch = 0, roll = 0;       // radians: the nose dips when braking, the body leans out of a curve
    bool sliding = false;     // the tyres lost their grip this step (skid sound, smoke)

    /// Reborn's driving model, one step of `dt` (at most 1/60 s - the caller sub-steps): `throttle` -1..1 (gas;
    /// brake, then reverse), `steer` -1..1 (left positive), `brake` stops it hard (a car whose driver lost control),
    /// `drag` slows it on rough ground (1 = none). Moves the car; the caller checks the new pose.
    void Handle(float throttle, float steer, bool brake, float drag, float dt);
    /// The bump of a kerb: `strength` 0..1.
    void Bump(float strength) { liftSpeed += 0.9f * strength; pitch -= 0.03f * strength; }
    /// The springs settle (lift, pitch and roll go back to rest), `lateral` / `longitudinal` m/s^2 lean the body.
    void Settle(float lateral, float longitudinal, float dt);
    /// The world speed of the car's centre (forward and sideways speed together).
    Vec3 Velocity() const { return Forward() * speed + Right() * sideSpeed; }
    Vec3 Right() const { return {std::sin(yaw), 0, std::cos(yaw)}; }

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

// Gangland Reborn - vehicles (data/text/vehicleproperties/*.ini + data/models/vehicles/*.mmo)
#pragma once
#include "core/mathx.h"
#include "render/renderer.h"
#include <map>
#include <memory>
#include <string>

namespace gl
{

    struct VehicleType
    {
        std::string id, model;
        float maxSpeed = 9, minSpeed = -4.5f, accel = 7, slowDown = 3.5f;
        float maxSteer = 60, turnSpeed = 50;
        float wheelRadius = 0.36f;
        Vec3 frontLeftPivot, frontRightPivot, rearPivot;
        float halfLength = 2.4f, halfWidth = 1.f;
        const GpuModel *gpu = nullptr;
    };

    struct Vehicle
    {
        VehicleType *type = nullptr;
        Vec3 pos;
        float yaw = 0;       // 0 = facing +X (the models' forward axis)
        float speed = 0;     // m/s, forward positive
        float steer = 0;     // degrees
        float wheelSpin = 0; // radians
        bool lightsOn = false;
        Vec3 tint{1, 1, 1};
        Vec3 Forward() const { return {std::cos(yaw), 0, -std::sin(yaw)}; }
        void Integrate(float dt);
        void AppendDraws(Renderer &r, bool night) const;
    };

    class VehicleLibrary
    {
    public:
        VehicleType *Get(const std::string &id, ModelCache &models); // "chrysler", "yellowcab", ...
        static std::vector<std::string> Ids();

    private:
        std::map<std::string, std::unique_ptr<VehicleType>> mTypes;
    };

    VehicleLibrary &GetVehicles();

} // namespace gl

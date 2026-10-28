// =====================================================================================================
//  render/camera.h - The strategy camera: orbits a point on the ground, like the original game
// =====================================================================================================
//      eye
//        o.
//          ' .    pitch = angle down from the horizon, distance = zoom
//              ' .
//      ------------* target (on the ground, clamped to the map)
//      yaw rotates the eye around the vertical axis through the target
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <algorithm>
#include <cmath>

namespace reborn {

struct RtsCamera {
    Vec3 target{100, 0, 100};
    float yaw = 0.6f;                  // radians around Y
    float pitch = 1.0f;                // radians down from the horizon
    float distance = 17.f;             // metres from target to eye (the original's view: a man ~100 of 1200 px)
    float fovY = 50.f * kPi / 180.f;

    // the target stays inside these bounds (set to the map size)
    float minX = 0, minZ = 0, maxX = 500, maxZ = 500;

    static constexpr float kMinDistance = 8.f, kMaxDistance = 220.f;
    static constexpr float kMinPitch = 0.25f, kMaxPitch = 1.45f;
    static constexpr float kNearPlane = 0.5f, kFarPlane = 1500.f;

    Vec3 Eye() const {
        const float cp = std::cos(pitch), sp = std::sin(pitch);
        return target + Vec3(std::sin(yaw) * cp, sp, std::cos(yaw) * cp) * distance;
    }
    Mat4 View() const { return Mat4::LookAt(Eye(), target, {0, 1, 0}); }
    Mat4 Projection(float aspect) const { return Mat4::Perspective(fovY, aspect, kNearPlane, kFarPlane); }

    /// Moves the target relative to the view direction (screen right / screen up).
    void Pan(float right, float forward) {
        const Vec3 forwardDir(-std::sin(yaw), 0, -std::cos(yaw));
        const Vec3 rightDir(std::cos(yaw), 0, -std::sin(yaw));
        target += rightDir * right + forwardDir * forward;
        ClampToBounds();
    }
    /// factor < 1 zooms in.
    void Zoom(float factor) { distance = std::clamp(distance * factor, kMinDistance, kMaxDistance); }
    void Rotate(float deltaYaw, float deltaPitch) {
        yaw += deltaYaw;
        pitch = std::clamp(pitch + deltaPitch, kMinPitch, kMaxPitch);
    }
    void ClampToBounds() {
        target.x = std::clamp(target.x, minX, maxX);
        target.z = std::clamp(target.z, minZ, maxZ);
    }
};

}  // namespace reborn

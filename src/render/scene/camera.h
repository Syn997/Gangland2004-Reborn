// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/scene/camera.h - The strategy camera: orbits a point on the ground, like the original game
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

    // zoom and tilt limits: wide for the viewers and tours; the game modes set the original's
    // (App::ApplyOriginalCameraLimits: config/user.ini [Camera] ZoomMin / ZoomMax / PitchMin / PitchMax)
    float minDistance = 8.f, maxDistance = 220.f;
    float minPitch = 0.25f, maxPitch = 1.45f;
    static constexpr float kNearPlane = 0.5f, kFarPlane = 1500.f;

    // The original's optics (game modes, App::ApplyOriginalCameraLimits): the eye always floats `height` metres
    // above the ground and zooming narrows the view instead of moving the eye (gangland.exe 0x60d4e0: height 30,
    // zoom = field of view). `distance` stays the zoom control everybody sets: the picture shows as much as a
    // fovY camera `distance` metres away would - only the perspective is the original's flatter one, and the
    // eye never comes down between the houses.
    bool fixedHeight = false;
    float height = 30.f;

    /// Metres from the target to the eye.
    float EyeDistance() const { return fixedHeight ? height / std::max(0.05f, std::sin(pitch)) : distance; }
    /// The vertical field of view actually used.
    float ViewFov() const {
        return fixedHeight ? 2.f * std::atan(distance * std::tan(fovY * 0.5f) / EyeDistance()) : fovY;
    }
    Vec3 Eye() const {
        const float cp = std::cos(pitch), sp = std::sin(pitch);
        return target + Vec3(std::sin(yaw) * cp, sp, std::cos(yaw) * cp) * EyeDistance();
    }
    /// A short shake of the view (milestone 10.6: the win / lose slams); only the picture moves, not the target.
    Vec3 shake{0, 0, 0};
    Mat4 View() const { return Mat4::LookAt(Eye() + shake, target + shake, {0, 1, 0}); }
    Mat4 Projection(float aspect) const { return Mat4::Perspective(ViewFov(), aspect, kNearPlane, kFarPlane); }

    /// Moves the target relative to the view direction (screen right / screen up).
    void Pan(float right, float forward) {
        const Vec3 forwardDir(-std::sin(yaw), 0, -std::cos(yaw));
        const Vec3 rightDir(std::cos(yaw), 0, -std::sin(yaw));
        target += rightDir * right + forwardDir * forward;
        ClampToBounds();
    }
    /// Centres the view on what stands at `ground`: the original's own camera moves (a man focused, a minimap click;
    /// gangland.exe 0x570452 / 0x570a50 / 0x570aae) aim at the point 1 m above it while the eye keeps its height, so
    /// the ground in the middle of the screen lies a little beyond him (milestone Q.2, measured: ~75 px at 1200).
    /// The scripts' ui.lookat aims at the ground itself (target = the point).
    void LookAtMan(const Vec3& ground) {
        const Vec3 forwardDir(-std::sin(yaw), 0, -std::cos(yaw));
        target = Vec3(ground.x, 0, ground.z) + forwardDir * (1.f / std::tan(std::max(pitch, 0.1f)));
        ClampToBounds();
    }
    /// factor < 1 zooms in.
    void Zoom(float factor) { distance = std::clamp(distance * factor, minDistance, maxDistance); }
    /// Milestone Q.4: the mouse wheel's zoom, eased over ~0.2 s instead of a jump per notch (notches add up; the
    /// limits are the same). A distance set directly meanwhile (scripts, a focus move) cancels it.
    void ZoomSmooth(float factor) {
        zoomGoal = std::clamp((zoomGoal > 0 ? zoomGoal : distance) * factor, minDistance, maxDistance);
        zoomLast = distance;
    }
    /// Milestone Q.10: the original's V / B, a quarter turn of the view, eased like the zoom.
    void TurnQuarter(int direction) {
        yawGoal = (turning ? yawGoal : yaw) + direction * kPi * 0.5f;
        turning = true;
    }
    float yawGoal = 0;
    bool turning = false;
    void Update(float dt) {
        if (turning) {
            yaw += (yawGoal - yaw) * (1.f - std::exp(-dt * 10.f));
            if (std::fabs(yawGoal - yaw) < 1e-3f) {
                yaw = yawGoal;
                turning = false;
            }
        }
        if (zoomGoal <= 0) return;
        if (std::fabs(distance - zoomLast) > 1e-4f) {   // somebody else moved the zoom
            zoomGoal = 0;
            return;
        }
        distance += (zoomGoal - distance) * (1.f - std::exp(-dt * 14.f));
        if (std::fabs(zoomGoal - distance) < 1e-3f * zoomGoal) {
            distance = zoomGoal;
            zoomGoal = 0;
        }
        zoomLast = distance;
    }
    float zoomGoal = 0, zoomLast = 0;
    void Rotate(float deltaYaw, float deltaPitch) {
        yaw += deltaYaw;
        pitch = std::clamp(pitch + deltaPitch, minPitch, maxPitch);
    }
    /// Keeps distance and pitch inside the limits (after the limits changed).
    void ClampZoom() {
        distance = std::clamp(distance, minDistance, maxDistance);
        pitch = std::clamp(pitch, minPitch, maxPitch);
    }
    void ClampToBounds() {
        target.x = std::clamp(target.x, minX, maxX);
        target.z = std::clamp(target.z, minZ, maxZ);
    }
};

}  // namespace reborn

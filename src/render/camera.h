// Gangland Reborn - RTS camera (orbit around a ground target)
#pragma once
#include "core/mathx.h"

namespace gl
{

    struct RtsCamera
    {
        Vec3 target{100, 0, 100};
        float yaw = 0.6f;    // around Y
        float pitch = 0.95f; // down from horizon (radians)
        float distance = 45.f;
        float fovY = 50.f * kPi / 180.f;
        float minX = 0, minZ = 0, maxX = 500, maxZ = 500;

        Vec3 Eye() const
        {
            float cp = std::cos(pitch), sp = std::sin(pitch);
            return target + Vec3(std::sin(yaw) * cp, sp, std::cos(yaw) * cp) * distance;
        }
        Mat4 View() const { return Mat4::LookAt(Eye(), target, {0, 1, 0}); }
        Mat4 Proj(float aspect) const { return Mat4::Perspective(fovY, aspect, 0.5f, 1500.f); }

        void Pan(float right, float forward)
        {
            Vec3 f(-std::sin(yaw), 0, -std::cos(yaw));
            Vec3 r(std::cos(yaw), 0, -std::sin(yaw));
            target += r * right + f * forward;
            Clamp();
        }
        void Zoom(float f) { distance = std::fmin(std::fmax(distance * f, 8.f), 220.f); }
        void Rotate(float dyaw, float dpitch)
        {
            yaw += dyaw;
            pitch = std::fmin(std::fmax(pitch + dpitch, 0.25f), 1.45f);
        }
        void Clamp()
        {
            target.x = std::fmin(std::fmax(target.x, minX), maxX);
            target.z = std::fmin(std::fmax(target.z, minZ), maxZ);
        }
    };

} // namespace gl

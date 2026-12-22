// SPDX-License-Identifier: GPL-3.0-or-later
// render/renderer_internal.h - What the renderer's files share (renderer.cpp and render/passes/*.cpp): constants,
// small helpers and the modern look's numbers. Not for use outside the renderer.
#pragma once

#include "render/renderer.h"
#include "render/gfx.h"
#include "render/gpu.h"

#include <algorithm>
#include <cmath>

namespace reborn::renderer_detail {

/// A sphere against the six planes of a view x projection (Gribb / Hartmann); false if it is fully outside.
inline bool SphereInView(const Mat4& vp, const Vec3& c, float radius) {
    const float* m = vp.m;   // column-major: row r = (m[r], m[4 + r], m[8 + r], m[12 + r])
    for (int plane = 0; plane < 6; ++plane) {
        const int r = plane / 2;
        const float sign = plane % 2 ? -1.f : 1.f;
        const float a = m[3] + sign * m[r], b = m[7] + sign * m[4 + r], cc = m[11] + sign * m[8 + r], d = m[15] + sign * m[12 + r];
        const float length = std::sqrt(a * a + b * b + cc * cc);
        if (length > 0 && (a * c.x + b * c.y + cc * c.z + d) / length < -radius) return false;
    }
    return true;
}
constexpr float kCharacterRadius = 1.6f;   // a man (and what he holds), around his middle
/// Floats per man in a crowd draw (DrawCrowd): place, key frames, colour, crossfade, and a frame ago (milestone S.2).
constexpr GLuint kInstanceFloats = 24;
// milestone S.5: the sun's disc for the traced shadows, its radius in radians (the real one is 0.0047; a little wider
// gives edges as soft as the remastered look's)
constexpr float kRaySunSize = 0.012f;
constexpr float kPeopleAround = 60.f;     // how far outside the picture people still count
constexpr float kDynamicRadius = 6.f;      // cars, markers, weapons, blood: generous

constexpr float kOpaqueAlphaRef = 0.45f;    // alpha-tested cut-outs (fences, leaves)
constexpr float kBlendedAlphaRef = 0.02f;
constexpr float kLitWindowGlow = 0.85f;     // emissive strength of night-only opaque objects
constexpr float kCharacterAmbientBoost = 1.15f;
constexpr float kOutsideDarkening = 0.65f;  // the street while your men are inside a building: 35 % of its colour

// milestone M.2: in the modern looks the scene's alpha holds how much each opaque surface mirrors - blending keeps it
extern bool gKeepAlpha;

inline void SetBlendState(BlendMode blend) {
    gfx::SetBlendFunc(blend == BlendMode::Additive, gKeepAlpha);
}

/// Milestone S.3b: this run draws with Vulkan.
inline bool OnVulkan() {
    return gpu::ActiveApi() == gpu::Api::Vulkan;
}

/// Vulkan's depth runs 0..1 where OpenGL's runs -1..1: z' = (z + w) / 2 (the same depth values land in the buffer).
inline Mat4 VulkanDepth(const Mat4& m) {
    Mat4 out = m;
    for (int column = 0; column < 4; ++column) out.m[column * 4 + 2] = 0.5f * (m.m[column * 4 + 2] + m.m[column * 4 + 3]);
    return out;
}

inline Vec3 ToLinear(const Vec3& c) {
    return Vec3(std::pow(std::max(0.f, c.x), 2.2f), std::pow(std::max(0.f, c.y), 2.2f), std::pow(std::max(0.f, c.z), 2.2f));
}

// milestone M.2, the modern light's numbers
constexpr float kLightScale = 2.3f;        // the original's light values (0..1, gamma) -> linear light
constexpr float kSunShare = 1.6f;          // the sun stronger than the sky (the shader's)
const Vec3 kLampColor(1.f, 0.8f, 0.58f);   // lamp posts: warm (the original's are white)
const Vec3 kRoomColor(1.f, 0.76f, 0.5f);   // the lamps in the rooms
constexpr float kRoomLight = 4.f;
constexpr float kRoomSpacing = 6.f;        // metres between a room's lamps
// milestone Q.3, Modern graded to the original (fitted with tools/compare against the original's frames and Classic):
// the original's world comes out 1.25 x Direct3D's sum in its gamma space (Q.2) - about 1.6 x in linear light; the sky
// light neutral (a blue sky made the shade cool and grey: warmth -6 to -12 on 0-255); the rooms shown about as bright
// as the original draws them (at full texture colour, day and night alike), their lamps on top
constexpr float kModernExposure = 1.55f;
const Vec3 kSkyTint(0.56f, 0.56f, 0.58f);  // the sky's share of the ambient (the street's bounce is 0.34)
const Vec3 kRoomAmbient(0.8f, 0.72f, 0.62f);
constexpr float kRoomAmbientNight = 0.9f;
// milestone Q.3b, Modern's night (the target picture: warm practical lights against a cool, dark street), faded in
// with the darkness: the sky light a dark blue-grey, the sky and the moon at 45 % so the lamps, the doors and the lit
// windows win, lit windows warm amber, and the streets damp with dew (a light sheen that catches the lamps)
const Vec3 kNightSkyTint(0.38f, 0.45f, 0.78f);
constexpr float kNightOutdoorLight = 0.45f;
const Vec3 kNightWindowTint(1.f, 0.82f, 0.6f);
const Vec3 kNightMenFill(0.15f, 0.15f, 0.15f);   // the men's even night fill outdoors (neutral: no blue glow)
constexpr float kNightDew = 0.35f;
// milestone Q.3.5, the surfaces by their texture's folder: roughness, F0, relief strength, screen-space reflection
// (upward faces). Street relief x 1.5 (Q.3b); car paint glossy with a little of the street in its bonnet and roof;
// glass smooth; painted metal satin; wood matte.
inline void SetMaterial(ShaderProgram& program, const Texture* texture, int& last) {
    const int m = texture ? (int)texture->material : 0;
    if (m == last) return;
    last = m;
    static const float kMaterials[][4] = {
        {0.82f, 0.04f, 1.f, 0.f},     // plain
        {0.82f, 0.04f, 1.5f, 0.f},    // street
        {0.3f, 0.05f, 0.4f, 0.35f},   // car paint
        {0.06f, 0.06f, 0.f, 0.5f},    // glass
        {0.45f, 0.06f, 1.f, 0.f},     // painted metal
        {0.9f, 0.03f, 1.f, 0.f},      // wood
    };
    const float* v = kMaterials[m];
    program.Set("uMaterial", v[0], v[1], v[2], v[3]);
}
constexpr int kMaxModernLights = 1024;
constexpr int kMaxLightsPerTile = 48;


}  // namespace reborn::renderer_detail

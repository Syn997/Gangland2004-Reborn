// SPDX-License-Identifier: GPL-3.0-or-later
// render/shaders/shader_sources.cpp - see shader_sources.h
#include "render/shaders/shader_sources.h"
#include "render/shaders/embedded_shaders.h"

#include <memory>
#include <string>
#include <vector>

namespace reborn::shaders {

const char* const kWorldVertex = kGlsl_world_world_vert;   // world/world.vert

const char* const kCharacterVertex = kGlsl_world_character_vert;   // world/character.vert

// Sun + ambient lighting, 3x3 PCF shadows, exponential haze, animated water and the three blend
// modes (uBlendMode: 0 opaque, 1 alpha, 2 additive).
// Milestone G.10, the weather: ground fog (thick at the street, thin at the roofs) and wet surfaces - what is under
// the open sky (the rain map: the highest surface everywhere, seen from above) gets darker and shines with the sky,
// the sun and the lamps; flat places collect puddles, rings run over them while it rains.
const char* const kLitFragment = kGlsl_world_lit_frag;   // world/lit.frag

const char* const kShadowVertex = kGlsl_shadow_shadow_vert;   // shadow/shadow.vert

const char* const kCharacterShadowVertex = kGlsl_shadow_character_shadow_vert;   // shadow/character_shadow.vert

// ---- milestone G.3: people in batches

const char* const kCrowdVertex = kGlsl_world_crowd_vert;   // world/crowd.vert

const char* const kCrowdShadowVertex = kGlsl_shadow_crowd_shadow_vert;   // shadow/crowd_shadow.vert
const char* const kCrowdPointShadowVertex = kGlsl_shadow_crowd_point_shadow_vert;   // shadow/crowd_point_shadow.vert

const char* Modern(const char* source) {
    static std::vector<std::unique_ptr<std::string>> made;   // kept for the program's life (sources are const char*)
    std::string s = source;
    const std::string from = "#version 330 core";
    const size_t at = s.find(from);
    if (at != std::string::npos) s.replace(at, from.size(), "#version 450 core\n#define MODERN 1");
    made.push_back(std::make_unique<std::string>(std::move(s)));
    return made.back()->c_str();
}

const char* RayTraced(const char* modernSource, bool fragment) {
    static std::vector<std::unique_ptr<std::string>> made;
    std::string s = modernSource;
    const std::string from = "#version 450 core";
    const size_t at = s.find(from);
    std::string head = "#version 460 core\n#define RAYTRACED 1";
    if (fragment)
        head += "\n#extension GL_EXT_ray_query : require\n#extension GL_EXT_nonuniform_qualifier : require"
                "\n#extension GL_EXT_buffer_reference2 : require\n#extension GL_EXT_buffer_reference_uvec2 : require";
    if (at != std::string::npos) s.replace(at, from.size(), head);
    made.push_back(std::make_unique<std::string>(std::move(s)));
    return made.back()->c_str();
}

const char* const kRayPoseCompute = kGlsl_raytrace_pose_comp;   // raytrace/pose.comp

// ---- milestone M.5: shadows of the lamps and the rooms' lamps. Each casting light gets a cube of depth (a layer of a
// cube map array); its six faces are drawn with these, storing the distance to the light / its reach.
const char* const kPointShadowVertex = kGlsl_shadow_point_shadow_vert;   // shadow/point_shadow.vert

const char* const kCharacterPointShadowVertex = kGlsl_shadow_character_point_shadow_vert;   // shadow/character_point_shadow.vert


const char* const kPointShadowFragment = kGlsl_shadow_point_shadow_frag;   // shadow/point_shadow.frag

const char* InstancedLitFragment() {
    static const std::string source = [] {
        std::string s = kLitFragment;
        auto swap = [&s](const std::string& from, const std::string& to) {
            const size_t at = s.find(from);
            if (at != std::string::npos) s.replace(at, from.size(), to);
        };
        swap("uniform vec4 uColor;", "in vec4 vColor;\n#define uColor vColor");
        swap("uniform float uEmissive;", "in float vEmissive;\n#define uEmissive vEmissive");
        return s;
    }();
    return source.c_str();
}

// ---- milestone G.6: the remastered look's passes (render/post/post_process.cpp)
const char* const kFullscreenVertex = kGlsl_post_fullscreen_vert;   // post/fullscreen.vert

// Ambient occlusion from depth only: the view-space point is rebuilt from the depth, its normal from the
// neighbours; 12 points of a half sphere around it (turned per pixel) are tested against the depth there.
const char* const kSsaoFragment = kGlsl_post_ssao_frag;   // post/ssao.frag

// Q.3: ground-truth ambient occlusion (Jimenez et al. 2016, "Practical Realtime Strategies for Accurate Indirect
// Occlusion") for the modern look, at half size: per pixel two slices through the view direction, turned by a 4 x 4
// noise; along each slice the highest horizon on both sides within the radius (6 steps a side), clamped to the
// half sphere around the surface's normal, and the visible part of the half sphere integrated cosine-weighted.
// The visibility goes out as it is; the composite filters it along the depth and adds the multi-bounce light.
const char* const kGtaoFragment = kGlsl_post_gtao_frag;   // post/gtao.frag

// What is brighter than the scene's whites, at a quarter size (4 taps each, so nothing flickers).
const char* const kBrightFragment = kGlsl_post_bright_frag;   // post/bright.frag

const char* const kBlurFragment = kGlsl_post_blur_frag;   // post/blur.frag

// The scene x its occlusion (softened over 3 x 3 half-size texels) + the glow. The original's colours otherwise.
const char* const kCompositeFragment = kGlsl_post_composite_frag;   // post/composite.frag

// ---- milestone M.2 / M.4: the modern look's passes
// Light in the air (half size): along each view ray 24 steps through the haze and the ground fog; at each the sun
// where the shadow map lets it through (shafts between the houses on a foggy morning) and the lamps near it (halos at
// night, in rain and fog). RGB the light gathered, A how much of what lies behind still shows.
const char* const kVolumeFragment = kGlsl_post_volume_frag;   // post/volume.frag

// The modern look's composite: occlusion, reflections in the wet (screen space: the scene's alpha says how much a
// surface mirrors; only upward faces - streets, puddles), the light in the air, bloom, then exposure and the tone
// curve: uGrade 1 keeps the original's mood (a soft shoulder, no grade), 2 a film look (ACES, warm lights and cool
// shadows, a little more saturation, a vignette).
const char* const kCompositeModernFragment = kGlsl_post_composite_modern_frag;   // post/composite_modern.frag

// ---- milestone G.8: FSR 1 (AMD FidelityFX Super Resolution 1.0, ffx_fsr1.h, MIT licence - Copyright (c) 2021
// Advanced Micro Devices, Inc.; src/licenses/fsr1.txt). A GLSL port of FsrEasuF / FsrRcasF (32-bit). The
// constants come from FsrEasuCon / FsrRcasCon (computed in post_process.cpp), as floats.
const char* const kFsrEasuFragment = kGlsl_post_fsr_easu_frag;   // post/fsr_easu.frag

const char* const kFsrRcasFragment = kGlsl_post_fsr_rcas_frag;   // post/fsr_rcas.frag
const char* const kTaaFragment = kGlsl_post_taa_frag;            // post/taa.frag (milestone S.2)

// Alpha-tested so fences, trees and railings cast shaped shadows.
const char* const kShadowFragment = kGlsl_shadow_shadow_frag;   // shadow/shadow.frag

const char* const kSpriteVertex = kGlsl_effects_sprite_vert;   // effects/sprite.vert

const char* const kSpriteFragment = kGlsl_effects_sprite_frag;   // effects/sprite.frag

// ---- milestone G.10: rain. No vertex data: drop i is made from its number (6 vertices each). uMode 0: streaks
// falling through a box around what the camera looks at, fixed in the world (the box wraps around as the camera
// moves), stopped at the highest surface below them (the rain map: roofs, awnings, the street); 1: splashes on the
// street, a new place every half second.
const char* const kRainVertex = kGlsl_effects_rain_vert;   // effects/rain.vert

const char* const kRainFragment = kGlsl_effects_rain_frag;   // effects/rain.frag

const char* const kUiVertex = kGlsl_ui_ui_vert;   // ui/ui.vert
const char* const kUiFragment = kGlsl_ui_ui_frag;   // ui/ui.frag

}  // namespace reborn::shaders

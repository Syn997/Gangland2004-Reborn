// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/shaders/shader_sources.h - GLSL source of the world renderer
// =====================================================================================================
//  The sources are files beside this one (world/, shadow/, post/, effects/: *.vert, *.frag, shared *.glsl),
//  built into the exe by embed_shaders.cmake; a line  #include "world/crowd_common.glsl"  pulls in a shared part.
//  The names below point at them (shader_sources.cpp lists which file each is).
//
//  Programs (vertex + fragment):
//    world            kWorldVertex          + kLitFragment     static and dynamic models
//    character        kCharacterVertex      + kLitFragment     morphs between two key frames
//    shadow           kShadowVertex         + kShadowFragment  depth only, from the sun
//    characterShadow  kCharacterShadowVertex+ kShadowFragment
//    crowd            kCrowdVertex          + InstancedLitFragment()   people in batches (milestone G.3)
//    crowdShadow      kCrowdShadowVertex    + kShadowFragment
//
//  Vertex attributes: 0 position, 1 normal, 2 uv; characters add 3 position B, 4 normal B
//  (position A/B = the two key frames around the current time, mixed by uLerp).
// =====================================================================================================
#pragma once

namespace reborn::shaders {

extern const char* const kWorldVertex;
extern const char* const kCharacterVertex;
extern const char* const kLitFragment;
extern const char* const kShadowVertex;
extern const char* const kCharacterShadowVertex;
extern const char* const kShadowFragment;
extern const char* const kSpriteVertex;     // sprites: tracers, sparks (SpriteDraw), additive
extern const char* const kSpriteFragment;
// Milestone G.3: one draw call per character type, skin and material for every man who shares them. The key frames
// come from the type's frame texture buffer (uFrames, floats: frames x vertices x {position, normal}); per man
// (instance attributes): 5 = position xyz + yaw, 6 = frame A, frame B, lerp, glow, 7 = colour.
extern const char* const kCrowdVertex;
extern const char* const kCrowdShadowVertex;
/// kLitFragment with uColor / uEmissive taken from the vertex shader (per man) instead of uniforms.
const char* InstancedLitFragment();
/// Milestone M.2: the same source for the modern look (#version 450, MODERN defined).
const char* Modern(const char* source);
/// Milestone S.5: a modern source for Vulkan with ray-traced shadows (#version 460, RAYTRACED defined; the
/// fragment stage with the ray query extensions, world/raytrace.glsl).
const char* RayTraced(const char* modernSource, bool fragment);
/// Milestone S.5: the men's poses for their acceleration structures (raytrace/pose.comp).
extern const char* const kRayPoseCompute;
extern const char* const kPointShadowVertex;            // milestone M.5: the lamps' depth cubes
extern const char* const kCharacterPointShadowVertex;
extern const char* const kCrowdPointShadowVertex;
extern const char* const kPointShadowFragment;
extern const char* const kVolumeFragment;            // light in the air (post_process.cpp)
extern const char* const kCompositeModernFragment;   // reflections, the light in the air, the tone curve
// Milestone G.6, the remastered look (render/post/post_process.h): a full-screen triangle and its passes.
extern const char* const kFullscreenVertex;
extern const char* const kSsaoFragment;
extern const char* const kGtaoFragment;
extern const char* const kBrightFragment;
extern const char* const kBlurFragment;
extern const char* const kCompositeFragment;
// Milestone G.8: AMD FidelityFX Super Resolution 1 (MIT licence, see src/licenses/fsr1.txt), its 32-bit paths:
// EASU (edge-adaptive upscale, OpenGL 4.0 textureGather) and RCAS (sharpening).
extern const char* const kFsrEasuFragment;
extern const char* const kFsrRcasFragment;
/// Milestone S.2: temporal anti-aliasing (post/taa.frag).
extern const char* const kTaaFragment;
// Milestone G.10: rain streaks and splashes, made in the vertex shader from the drop's number (no vertex data).
extern const char* const kRainVertex;
extern const char* const kRainFragment;
// The 2D layer (render/ui_batch.h): textured, coloured triangles in window pixels.
extern const char* const kUiVertex;
extern const char* const kUiFragment;

}  // namespace reborn::shaders

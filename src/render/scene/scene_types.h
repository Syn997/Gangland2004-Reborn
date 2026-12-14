// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/scene/scene_types.h - What the game hands to the renderer
// =====================================================================================================
//  The renderer knows nothing about levels, characters or cars. The game describes a frame with
//  three kinds of objects:
//
//    StaticObject     the city: placed once per level (ground tiles, buildings, lamps ...)
//    DynamicDraw      a model with its own transform this frame (car bodies, wheels, markers ...)
//    CharacterDraw    a morph-animated character (key-frame vertex animation, see formats/vta_animation.h)
//
//  plus a Lighting (render/scene/lighting.h) and RenderSettings.
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

struct GpuModel;
struct GpuLayer;
struct Texture;

enum class BlendMode { Opaque, Alpha, Additive };

/// When an object is visible. Lit windows exist only at night, their daytime drapes only by day.
enum class Visibility { Always, DayOnly, NightOnly };

/// How a building is shown this frame (decided by game/city/building_visibility.h, like the original):
///   Closed   the whole building: walls, upper floors, roof
///   CutAway  between the camera and what it looks at: ground floor only, closed by its ceiling lid (explored
///            buildings are shown Open instead)
///   Open     one of your units is inside: ground floor walls and the interior (no lid, door open)
enum class BuildingView : uint8_t { Closed, CutAway, Open };

/// Something placed in the level. The renderer resolves the model and picks the layers once.
struct StaticObject {
    std::string model;                 // virtual path of the .mmo
    std::vector<std::string> layers;   // layers to draw; empty = every visible layer (see render/passes/scene_items.cpp)
    int wallVariant = -1;              // buildings: which "wall<N>" facade to show (-1 = the first)
    Mat4 world = Mat4::Identity();
    BlendMode blend = BlendMode::Opaque;
    Visibility visibility = Visibility::Always;
    int buildingId = -1;               // objects of one building share this id (see Renderer::SetBuildingViews)
    bool generatedTop = false;         // upper floors / roof / window drapes / upper wall signs of a building
    bool unlit = false;                // milestone Q.2: drawn at its full texture colour (the neon signs, as the original)
    // a lamp post (tile object Type = lightpost): its "light" / "no_light" heads and its "drop_shadow" pool of
    // light switch with the darkness, and it lights the street when lit (gangland.exe 0x5248c0 / 0x524af0)
    bool lamp = false;
    float lampSwitch = 0;              // 0..0.05: when this lamp goes on (see LampLit)
};

/// A light that brightens what is near it (gangland.exe's lights, 0x5fb6c0): lamp posts, headlights, muzzle
/// flashes, fires. Direct3D's attenuation 1 / (constant + linear d + quadratic d^2); white = 1. None of them
/// casts shadows - only the sun and the moon do.
struct PointLight {
    Vec3 position;
    Vec3 color{1, 1, 1};
    float constant = 1, linear = 0, quadratic = 0;
    bool headlight = false;   // Q.3: a car's - in Modern the warm colour of its beams, not white
    /// Where it has fallen to 1/25 (the original's range, 0x5fb6c0: (sqrt(l^2 - 4q(c - 25)) - l) / 2q).
    float Range() const {
        if (quadratic > 0) return (std::sqrt(linear * linear - 4 * quadratic * (constant - 25.f)) - linear) / (2 * quadratic);
        return linear > 0 ? (25.f - constant) / linear : 1e4f;
    }
};

/// A flat picture drawn for one frame, additive (milestone 9D): a beam from `from` to `to` (tracers) or, when both
/// are equal, a square facing the camera (sparks, flashes). `texture` is a virtual path (data/effect_textures/...).
/// Milestone G.9: `blended` ones (smoke) are mixed over the picture instead of added, drawn farthest first and
/// darkened with the daylight.
struct SpriteDraw {
    std::string texture;
    Vec3 from, to;
    float width = 0.1f;          // metres
    Vec3 color{1, 1, 1};
    float alpha = 1;
    bool blended = false;
};

/// A model drawn with its own transform for one frame.
struct DynamicDraw {
    const GpuModel* model = nullptr;
    std::vector<const GpuLayer*> layers;
    Mat4 world = Mat4::Identity();
    BlendMode blend = BlendMode::Opaque;
    float emissive = 0;                // 0 = lit by the sun, 1 = full bright (lights, markers)
    Vec3 tint{1, 1, 1};
    bool noGlow = false;               // modern look: an additive flash kept below the bloom (melee hits, stun stars)
    bool marker = false;               // an interface marker on the ground (objective, order, alert): modern look - below
                                       // the bloom; ray tracing - not mirrored in the street it lies on
    bool headlight = false;            // a car's beams and their pool (milestone Q.3b: warm incandescent light in Modern)
    uint32_t motion = 0;               // milestone S.2: the same thing from frame to frame (MotionKey); 0 = does not move
};

// ---------------------------------------------------------------- morph-animated characters

/// Indices of one material of a character mesh.
/// Milestone S.2: names a moving thing from frame to frame, so the temporal anti-aliasing knows where it was: what it is
/// (MotionKind), the game's id of it and which of its parts (a car's wheel, a man's second gun).
enum class MotionKind : uint32_t { Character = 1, Weapon = 2, Car = 3, Prop = 4 };   // Prop: a street prop knocked over (T.6)
inline uint32_t MotionKey(MotionKind kind, int id, int part = 0) {
    return ((uint32_t)kind << 28) | (((uint32_t)id & 0xffffffu) << 4) | ((uint32_t)part & 0xfu);
}

struct MorphBatch {
    uint32_t firstIndex = 0, indexCount = 0;
    int material = 0;
};

/// The static part of a character mesh: texture coordinates and triangles.
/// Positions and normals come from a MorphAnimation.
struct MorphMesh {
    uint32_t vao = 0, uvBuffer = 0, indexBuffer = 0;   // the backend's handles
    size_t vertexCount = 0;
    /// Milestone G.3: every key frame of every animation of the type in one buffer (MorphAnimation::firstFrame says
    /// where each starts), also seen as a texture buffer of floats so instanced drawing can fetch any frame per
    /// man; 0 when the driver's texture buffers are too small (then each man is drawn on his own).
    uint32_t frameBuffer = 0, frameTexture = 0;
    std::vector<MorphBatch> batches;
};

/// Key frames of one animation, uploaded as frames x vertices x {position[3], normal[3]}.
struct MorphAnimation {
    uint32_t frameBuffer = 0;          // the type's MorphMesh::frameBuffer
    uint32_t firstFrame = 0;           // where this animation's key frames start in it
    std::vector<float> keyTimes;       // normalised time (0..1) of every key frame
    float duration = 1.f;              // seconds
    bool looping = true;
};

/// The two key frames around a moment of an animation and how far between them it is.
struct MorphSample {
    size_t frameA = 0, frameB = 0;
    float lerp = 0;   // 0 = frame A, 1 = frame B
};
/// Used by the renderer (vertex positions) and the game (weapon sockets), so both agree exactly.
MorphSample SampleMorph(const MorphAnimation& animation, float animTime);

struct CharacterDraw {
    const MorphMesh* mesh = nullptr;
    const MorphAnimation* animation = nullptr;
    float animTime = 0;                                     // seconds into the animation
    const MorphAnimation* blendFrom = nullptr;              // crossfade: the previous animation (same mesh)
    float blendFromTime = 0, blendWeight = 0;               // its time; 1 = all old pose, 0 = all new
    Vec3 position;
    float yaw = 0;                                          // radians; the models face -Z
    const std::vector<const Texture*>* textures = nullptr;  // per material; null entry = not drawn
    Vec3 tint{1, 1, 1};
    float highlight = 0;                                    // adds emissive glow (selection)
    bool indoors = false;                                   // stands in a room: Classic lights him as the room
    uint32_t motion = 0;                                    // milestone S.2: the same man from frame to frame (MotionKey)
};

/// Milestone G.5: a model drawn alone into a small picture (the weapon shop's cards), framed by its bounds, seen
/// from +Z (its length along X runs across the picture), turned by `yaw` and tipped towards the viewer by `pitch`.
/// Renderer::ModelViewTexture(key) gives the picture after Draw().
struct ModelViewDraw {
    int key = 0;
    const GpuModel* model = nullptr;
    float yaw = 0, pitch = 0;   // radians
};

/// A character drawn alone into a small picture (the HUD's portraits): the camera looks from `eye` at `target`
/// (model space of the character, who stands at the origin facing his own way). Renderer::PortraitTexture(key)
/// gives the picture after Draw().
struct PortraitDraw {
    int key = 0;                                            // e.g. the agent id
    CharacterDraw character;                                // position / yaw are ignored
    Vec3 eye, target;
    float fovY = 0.6f;                                      // radians
};

}  // namespace reborn

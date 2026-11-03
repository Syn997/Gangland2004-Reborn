// =====================================================================================================
//  render/scene_types.h - What the game hands to the renderer
// =====================================================================================================
//  The renderer knows nothing about levels, characters or cars. The game describes a frame with
//  three kinds of objects:
//
//    StaticObject     the city: placed once per level (ground tiles, buildings, lamps ...)
//    DynamicDraw      a model with its own transform this frame (car bodies, wheels, markers ...)
//    CharacterDraw    a morph-animated character (key-frame vertex animation, see formats/vta_animation.h)
//
//  plus a Lighting (render/lighting.h) and RenderSettings.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/gl_api.h"

#include <string>
#include <vector>

namespace reborn {

struct GpuModel;
struct GpuLayer;
struct Texture;

enum class BlendMode { Opaque, Alpha, Additive };

/// When an object is visible. Lit windows exist only at night, their daytime drapes only by day.
enum class Visibility { Always, DayOnly, NightOnly };

/// How a building is shown this frame (decided by game/building_visibility.h, like the original):
///   Closed   the whole building: walls, upper floors, roof
///   CutAway  between the camera and what it looks at: ground floor only, closed by its ceiling lid (explored
///            buildings are shown Open instead)
///   Open     one of your units is inside: ground floor walls and the interior (no lid, door open)
enum class BuildingView : uint8_t { Closed, CutAway, Open };

/// Something placed in the level. The renderer resolves the model and picks the layers once.
struct StaticObject {
    std::string model;                 // virtual path of the .mmo
    std::vector<std::string> layers;   // layers to draw; empty = every visible layer (see renderer.cpp)
    int wallVariant = -1;              // buildings: which "wall<N>" facade to show (-1 = the first)
    Mat4 world = Mat4::Identity();
    BlendMode blend = BlendMode::Opaque;
    Visibility visibility = Visibility::Always;
    int buildingId = -1;               // objects of one building share this id (see Renderer::SetBuildingViews)
    bool generatedTop = false;         // upper floors / roof / window drapes / upper wall signs of a building
};

/// A flat picture drawn for one frame, additive (milestone 9D): a beam from `from` to `to` (tracers) or, when both
/// are equal, a square facing the camera (sparks, flashes). `texture` is a virtual path (data/effect_textures/...).
struct SpriteDraw {
    std::string texture;
    Vec3 from, to;
    float width = 0.1f;          // metres
    Vec3 color{1, 1, 1};
    float alpha = 1;
};

/// A model drawn with its own transform for one frame.
struct DynamicDraw {
    const GpuModel* model = nullptr;
    std::vector<const GpuLayer*> layers;
    Mat4 world = Mat4::Identity();
    BlendMode blend = BlendMode::Opaque;
    float emissive = 0;                // 0 = lit by the sun, 1 = full bright (lights, markers)
    Vec3 tint{1, 1, 1};
};

// ---------------------------------------------------------------- morph-animated characters

/// Indices of one material of a character mesh.
struct MorphBatch {
    uint32_t firstIndex = 0, indexCount = 0;
    int material = 0;
};

/// The static part of a character mesh: texture coordinates and triangles.
/// Positions and normals come from a MorphAnimation.
struct MorphMesh {
    GLuint vao = 0, uvBuffer = 0, indexBuffer = 0;
    size_t vertexCount = 0;
    std::vector<MorphBatch> batches;
};

/// Key frames of one animation, uploaded as frames x vertices x {position[3], normal[3]}.
struct MorphAnimation {
    GLuint frameBuffer = 0;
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

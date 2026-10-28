// =====================================================================================================
//  render/renderer.h - Draws the city, vehicles and characters with sun shadows and day/night
// =====================================================================================================
//  Per frame:
//      renderer.dynamics.clear();   renderer.characters.clear();
//      ... the game mode fills dynamics / characters ...
//      renderer.Draw(camera, width, height, settings, ComputeLighting(sky, hour));
//
//  Passes inside Draw():
//      1. shadow map    sun's view, opaque geometry only (alpha-tested), 4096^2, fitted around the camera
//      2. opaque        static objects, dynamics, characters
//      3. blended       water -> alpha objects -> alpha dynamics      (depth test on, depth write off)
//      4. additive      light cones, glows, selection rings           (night-only objects included)
//
//  Static objects come from SetStaticScene(); their layers are sorted once into parts (see
//  SelectLayers in renderer.cpp). Buildings switch between closed, cut away and open every frame
//  (SetBuildingViews) without rebuilding anything:
//
//      part          drawn when the building is      layers
//      always        any                             facade "wall<N>", windows, signs ...
//      top           Closed                          generated upper floors, roof, upper wall signs
//      interior      always                          "inside", "workzone", "operate", "mirror",
//                                                    "animated object", "door open" (a closed building's open
//                                                    sides show it; covered by walls, roof or lid otherwise)
//      ceiling       CutAway                         "ceiling" (the lid over the ground floor)
//      closed door   Closed / CutAway                "door closed"
//      underlay      Open                            "ground", darkened and a little lower: the floor plate under
//                                                    the parts of the footprint that have no room (a cut-open
//                                                    building would show the sky there)
//
//  Like the original, interiors are drawn unlit (it uploads them without normals: full texture colour,
//  no sun shadows), and the "ground" and "outside shadow" layers are never drawn.
// =====================================================================================================
#pragma once

#include "render/camera.h"
#include "render/lighting.h"
#include "render/model_cache.h"
#include "render/scene_types.h"
#include "render/shader.h"
#include "render/texture_cache.h"

#include <memory>
#include <vector>

namespace reborn {

struct RenderSettings {
    bool shadows = true;
    bool showHelperLayers = false;   // collision, paths, shadow volumes ... (debugging, F4)
    bool openAllBuildings = false;   // debugging (F3): every building shown open
    float time = 0.f;                // seconds since the level started; animates water
};

class Renderer {
public:
    // Filled by the game every frame, cleared by the game.
    std::vector<DynamicDraw> dynamics;
    std::vector<CharacterDraw> characters;

    Renderer() = default;
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool Init();
    void SetStaticScene(const std::vector<StaticObject>& objects);
    /// How each building is shown, indexed by StaticObject::buildingId (missing = Closed). Cheap: call
    /// it every frame.
    void SetBuildingViews(const std::vector<BuildingView>& views) { mBuildingViews = views; }
    void Draw(const RtsCamera& camera, int width, int height, const RenderSettings& settings,
              const Lighting& lighting);

    TextureCache& Textures() { return *mTextures; }
    ModelCache& Models() { return *mModels; }
    size_t DrawCalls() const { return mDrawCalls; }

    /// Which part of a building an item is (see the table at the top).
    enum class Part : uint8_t { Always, Top, Interior, Ceiling, ClosedDoor, Underlay };

private:
    // A static object with its model resolved and its layers chosen (one item per part and blend mode).
    struct Item {
        const GpuModel* model = nullptr;
        std::vector<const GpuLayer*> layers;        // everything except water
        std::vector<const GpuLayer*> waterLayers;   // drawn in the water pass
        Mat4 world;
        BlendMode blend = BlendMode::Opaque;
        Visibility visibility = Visibility::Always;
        float emissive = 0;
        int building = -1;                          // StaticObject::buildingId
        Part part = Part::Always;
        bool receivesShadows = true;                // false for interiors (see above)
        float shade = 1.f;                          // colour multiplier (the dark underlay)
    };
    bool PartVisible(const Item& item) const;

    void BuildItems(const RenderSettings& settings);
    void RenderShadowMap(const Mat4& shadowViewProj, bool night);
    void ApplyFrameUniforms(ShaderProgram& program, const Mat4& viewProj, const Mat4& shadowViewProj,
                            const Vec3& eye, const Lighting& lighting, bool useShadows, float time,
                            float ambientScale);
    void DrawStaticItems(ShaderProgram& program, BlendMode blend, bool night, bool shadowPass);
    void DrawWater(ShaderProgram& program, bool night);
    void DrawDynamics(ShaderProgram& program, BlendMode blend, bool shadowPass);
    void DrawCharacters(ShaderProgram& program, bool shadowPass);

    static bool IsVisible(Visibility v, bool night) {
        return v == Visibility::Always || (v == Visibility::NightOnly) == night;
    }

    std::unique_ptr<TextureCache> mTextures;
    std::unique_ptr<ModelCache> mModels;

    std::vector<StaticObject> mScene;
    std::vector<BuildingView> mBuildingViews;
    std::vector<bool> mBuildingHasLid;   // per building: it has a "ceiling" (needed to be cut away)
    std::vector<Item> mItems;
    bool mItemsShowHelpers = false;
    bool mOpenAll = false;            // RenderSettings::openAllBuildings of the current frame
    bool mShadowsThisFrame = false;

    ShaderProgram mWorldProgram, mCharacterProgram, mShadowProgram, mCharacterShadowProgram;
    GLuint mShadowFramebuffer = 0, mShadowTexture = 0;
    static constexpr int kShadowMapSize = 4096;
    size_t mDrawCalls = 0;
};

}  // namespace reborn

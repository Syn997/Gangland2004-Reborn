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
//  Static objects come from SetStaticScene(); their layers are chosen once (see SelectLayers in
//  renderer.cpp) and re-chosen when a setting that affects them changes.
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
    bool showInteriors = false;      // the original opens a building only when units are inside (F3)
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
    /// Buildings shown open, like the original when units are inside: interior and open door visible,
    /// ceiling, upper floors and roof hidden. Ids are StaticObject::buildingId.
    void SetOpenBuildings(const std::vector<int>& buildingIds);
    void Draw(const RtsCamera& camera, int width, int height, const RenderSettings& settings,
              const Lighting& lighting);

    TextureCache& Textures() { return *mTextures; }
    ModelCache& Models() { return *mModels; }
    size_t DrawCalls() const { return mDrawCalls; }

private:
    // A static object with its model resolved and its layers chosen.
    struct Item {
        const GpuModel* model = nullptr;
        std::vector<const GpuLayer*> layers;        // everything except water
        std::vector<const GpuLayer*> waterLayers;   // drawn in the water pass
        Mat4 world;
        BlendMode blend = BlendMode::Opaque;
        Visibility visibility = Visibility::Always;
        float emissive = 0;                         // interiors of open buildings have their own lamps
    };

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
    std::vector<int> mOpenBuildings;
    std::vector<Item> mItems;
    bool mItemsShowInteriors = false, mItemsShowHelpers = false;

    ShaderProgram mWorldProgram, mCharacterProgram, mShadowProgram, mCharacterShadowProgram;
    GLuint mShadowFramebuffer = 0, mShadowTexture = 0;
    static constexpr int kShadowMapSize = 4096;
    size_t mDrawCalls = 0;
};

}  // namespace reborn

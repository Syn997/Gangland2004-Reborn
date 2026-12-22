// SPDX-License-Identifier: GPL-3.0-or-later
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
//      5. remaster      (Look = Remaster, OpenGL 4.5+) the passes above go into an HDR, 4x multisampled buffer; then
//                       ambient occlusion and bloom (render/post/post_process.h), soft shadow edges, 8x anisotropic
//                       texture filtering
//      6. weather       (milestone G.10, both looks) rain streaks and splashes after the sprites; wet streets, puddles
//                       and ground fog are part of the lit shader. What is under a roof stays dry: the "rain map" is
//                       the city's highest surfaces seen from straight above (every building closed), drawn once per
//                       level when it first rains
//
//  Milestone G.6, the shadow map kept between frames: the city's casters are drawn into their own map, which is
//  only redrawn when its box moves (the box follows the camera in steps of 128 shadow texels), the sun turns more
//  than 0.25 degrees, a building is opened or closed, or the lamps switch; every frame that map is copied and the
//  moving things (cars, people, weapons) are drawn on top.
//
//  Static objects come from SetStaticScene(); their layers are sorted once into parts (see
//  SelectLayers in passes/scene_items.cpp). Buildings switch between closed, cut away and open every frame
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
//
//  Milestone M.2-M.4, the modern looks (Look = Modern / Cinematic, on top of the remaster): the lit shader is built a
//  second time with MODERN (#version 450) and works in linear light - sky and ground ambient, the sun with GGX
//  highlights, relief from each texture's brightness, the rooms lit by their own lamps (a grid under each interior's
//  ceiling, lighting only what is inside the building and under a roof), lit lamp heads and windows glowing, the
//  rooms' light at the doors at night. Every light reaching the view goes into a list per screen tile (texture
//  buffers; BuildModernLights), so hundreds of them cost only where they shine. The scene's alpha carries how much a
//  wet surface mirrors; post_process.h adds the reflections, the light in the air and the tone curve. M.5: the 8
//  nearest lamp posts and rooms' lamps cast shadows (a depth cube each, RenderPointShadows).
//
//  Milestone S.2, temporal anti-aliasing (modern looks): the camera is moved by a fraction of a pixel every frame (a
//  Halton 2 / 3 sequence of 8), and the opaque passes also write how far each point moved on the screen since the
//  last frame - the camera's own motion (this and the last frame's view x projection, both without the jitter) and the
//  things that move: a car, its wheels, a man and his pose, his gun (DynamicDraw::motion / CharacterDraw::motion name
//  them from frame to frame; where they were is kept here, a frame long). post_process.h blends the frames.
// =====================================================================================================
#pragma once

#include "render/scene/camera.h"
#include "render/scene/lighting.h"
#include "render/assets/model_cache.h"
#include "render/post/post_process.h"
#include "render/scene/scene_types.h"
#include "render/backend/gl/gl_api.h"
#include "render/shader_program.h"
#include "render/assets/texture_cache.h"
#include "render/backend/vk/vk_ray_geometry.h"

#include <array>
#include <map>
#include <unordered_map>
#include <memory>
#include <vector>

namespace reborn {

struct RenderSettings {
    bool shadows = true;
    bool showHelperLayers = false;   // collision, paths, shadow volumes ... (debugging, F4)
    bool openAllBuildings = false;   // debugging (F3): every building shown open
    bool remaster = true;            // milestone G.6: the remastered look where the driver can (RemasterSupported)
    int modern = 0;                  // milestone M.2 (with remaster): 1 modern light, 2 modern with a film grade
    bool lightShadows = true;        // milestone M.5 (modern looks): the nearest lamps and rooms' lamps cast shadows
    // milestone G.7: its effects one by one (performance on weaker cards)
    bool smoothEdges = true;         // 4x multisampling
    bool temporal = false;           // milestone S.2 (modern looks): temporal anti-aliasing instead of the multisampling
    int upscaler = 0;                // milestone S.4 (with temporal, Vulkan): upscale::Kind - FSR 3, DLSS or XeSS
    bool rayTracing = false;         // milestone S.5 (modern looks, Vulkan with ray queries): ray-traced shadows
    bool rayBounce = false;          // ... and, smoothed over time, the ambient light traced (global illumination)
    int rayDebug = 0;                // milestone X.A.0 (--ray-debug N): 1 no reflection rays, 2 lamps / 3 sun unshadowed,
                                     // 4 only the reflection, 5 what the reflection rays hit as colours (raytrace.glsl)
    bool occlusion = true;           // ambient occlusion
    bool glow = true;                // bloom
    // milestone G.8: the world drawn at this share of the window's size and upscaled with FSR 1 (remaster only);
    // 0 = automatic (67 % above 2560 x 1440, else 100 %)
    float renderScale = 0.f;
    float time = 0.f;                // seconds since the level started; animates water
};

class Renderer {
public:
    // Filled by the game every frame, cleared by the game.
    std::vector<DynamicDraw> dynamics;
    std::vector<SpriteDraw> sprites;
    /// Point lights of this frame (muzzle flashes, headlights, fires); the lit lamp posts of the static scene are
    /// added by the renderer itself.
    std::vector<PointLight> lights;
    std::vector<CharacterDraw> characters;
    std::vector<PortraitDraw> portraits;   // rendered at the end of Draw(), see PortraitTexture
    std::vector<ModelViewDraw> modelViews; // the same for single models (milestone G.5), see ModelViewTexture

    Renderer() = default;
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// `glVersion` major * 10 + minor; shader files / program cache directories (render/backend/gl/shader.h).
    bool Init(int glVersion = 33, const std::string& shaderDirectory = {}, const std::string& cacheDirectory = {},
              bool dumpShaders = false);
    /// The remastered look can be drawn (OpenGL 4.5+ and its shaders built).
    /// Milestone S.3b, Vulkan: the caches and the original look's programs (renderer_vk.cpp; what is drawn so far:
    /// the city and the cars, without shadows, people and effects).
    bool InitVulkan();
    bool RemasterSupported() const { return mPost != nullptr; }
    /// FSR 1 upscaling is available (part of the remaster).
    bool UpscalingSupported() const { return mPost && mPost->CanUpscale(); }
    /// Milestone S.5: ray-traced shadows can be drawn (Vulkan, a card with ray queries, the modern look).
    bool RayTracingSupported() const { return mRayReady; }
    /// The world's size in the last frame (smaller than the window when upscaled).
    int SceneWidth() const { return mSceneWidth; }
    int SceneHeight() const { return mSceneHeight; }
    /// Times the city's shadow map was redrawn (milestone G.6: only when it has to be).
    size_t ShadowRebuilds() const { return mShadowRebuilds; }
    void SetStaticScene(const std::vector<StaticObject>& objects);
    /// How each building is shown, indexed by StaticObject::buildingId (missing = Closed). Cheap: call
    /// it every frame.
    void SetBuildingViews(const std::vector<BuildingView>& views) { mBuildingViews = views; }
    /// Buildings a time bomb blew up (milestone 9D.9): drawn open - no roof, no upper floors - and burnt dark.
    void SetRuins(const std::vector<int>& buildings);
    /// Milestone T.6: static objects (indices into SetStaticScene's list) not drawn any more - street props a car
    /// knocked over (the game draws them falling as dynamics). Cheap when nothing changed: call it every frame.
    void SetHiddenObjects(const std::vector<int>& objects);
    /// Polish milestone: the buildings whose street door stands open (somebody is in the doorway) - the
    /// "door closed" layer is not drawn then, the "door open" leaf inside shows.
    void SetDoorsOpen(const std::vector<uint8_t>& open) { mDoorsOpen = open; }
    /// Your men are inside these buildings: everything else (the street, other houses, people outside, cars) is drawn
    /// darker, like the original. `darkness` 0..1 fades it in; `areas` are the buildings' footprints (x0, z0, x1, z1)
    /// for the people.
    void SetInteriorFocus(const std::vector<int>& buildings, const std::vector<std::array<float, 4>>& areas, float darkness);
    /// The original's fog of war on the city: what nobody of yours has seen stays black. `cells` one byte per
    /// `cellSize` square (0 = never seen, 255 = explored), rows along +Z; null turns it off. Uploaded only when
    /// `version` changes.
    void SetExploration(const std::vector<uint8_t>* cells, int width, int height, float cellSize, unsigned version);
    void Draw(const RtsCamera& camera, int width, int height, const RenderSettings& settings,
              const Lighting& lighting);

    /// The picture of a portrait drawn this or an earlier frame (RGBA, kPortraitSize², transparent background,
    /// bottom-up like every GL texture), 0 if none.
    GLuint PortraitTexture(int key) const;
    /// The picture of a model view drawn this or an earlier frame (RGBA, kPortraitSize², transparent background), or 0.
    GLuint ModelViewTexture(int key) const {
        auto it = mModelViewTextures.find(key);
        return it == mModelViewTextures.end() ? 0 : it->second;
    }
    static constexpr int kPortraitSize = 256;

    TextureCache& Textures() { return *mTextures; }
    ModelCache& Models() { return *mModels; }
    size_t DrawCalls() const { return mDrawCalls; }
    /// ... of them for the shadow map.
    size_t ShadowDrawCalls() const { return mShadowDrawCalls; }
    /// People drawn in the last frame's main pass, and those left out because they were outside the view.
    size_t CharactersDrawn() const { return mCharactersDrawn; }
    size_t CharactersCulled() const { return mCharactersCulled; }
    /// Draw calls of the people (both passes) in the last frame; milestone G.3 draws them in batches.
    size_t CharacterDrawCalls() const { return mCharacterDrawCalls; }
    /// The highest point of each building (its model, upper floors and roof; metres), by building id.
    const std::vector<float>& BuildingTops() const { return mBuildingTops; }

    /// Milestone G.11: footprints and tyre tracks in the snow. True while snow lies (the game stamps them then).
    bool TrailsWanted() const { return mTrailsWanted; }
    /// A footprint: an ellipse `halfLength` along `direction` and `halfWidth` across it, `depth` 0..255.
    void StampTrail(const Vec3& at, const Vec3& direction, float halfLength, float halfWidth, uint8_t depth);
    /// A tyre track from `from` to `to`, `halfWidth` wide.
    void StampTrailLine(const Vec3& from, const Vec3& to, float halfWidth, uint8_t depth);

    /// Milestone M.2: each building's street door (index = building id; `has` 0 = none) - at night the light of the
    /// room spills out there in the modern looks.
    void SetDoorPoints(const std::vector<Vec3>& points, const std::vector<uint8_t>& has) {
        if (points.size() != mDoorPoints.size()) mDoorPoints = points, mDoorHas = has;
    }
    /// Each building's footprint (x0, z0, x1, z1 by building id): a room's lamps light only that (milestone M.2).
    void SetBuildingFootprints(const std::vector<std::array<float, 4>>& footprints);
    /// Lights the modern look drew in the last frame (the rooms', the lamps', the doors' ...).
    size_t ModernLights() const { return mModernLightCount; }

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
        float opacity = 1.f;                        // alpha multiplier (the shop light)
        bool lampLit = false;                       // a lamp post's lit parts (true) or its dark head
        float lampSwitch = -1;                      // >= 0: a lamp post's part, shown as LampLit says
        bool classicOnly = false;                   // drawn in Classic only (a lamp's dark drop_shadow blob)
        int object = -1;                            // index of its StaticObject (SetHiddenObjects)
        Vec3 centre;                                // bounding sphere in the world (frustum culling, milestone 9.6)
        float radius = 1e6f;
    };
    bool PartVisible(const Item& item) const;

    void BuildItems(const RenderSettings& settings);
    void RenderShadowMap(const Mat4& shadowViewProj, bool night);
    /// What the city's shadow map depends on besides its box (building views, ruins, lamps).
    uint64_t StaticShadowKey(bool night) const;
    void ApplyFrameUniforms(ShaderProgram& program, const Mat4& viewProj, const Mat4& shadowViewProj,
                            const Vec3& eye, const Lighting& lighting, bool useShadows, float time,
                            float ambientScale);
    void DrawStaticItems(ShaderProgram& program, BlendMode blend, bool night, bool shadowPass);
    void DrawWater(ShaderProgram& program, bool night);
    void DrawDynamics(ShaderProgram& program, BlendMode blend, bool shadowPass);
    /// Every man of `characters`: in batches with `crowd` (milestone G.3), one by one with `single` for types whose
    /// frames are not in a texture buffer (or without instancing).
    void DrawCharacters(ShaderProgram& single, ShaderProgram& crowd, bool shadowPass);
    void DrawCharacterList(ShaderProgram& program, const std::vector<CharacterDraw>& list, bool shadowPass);
    void DrawCrowd(ShaderProgram& program, const std::vector<const CharacterDraw*>& list, bool shadowPass);
    void RenderPortraits();
    void BeginPictures();
    void BeginPicture(GLuint texture);
    void EndPicture();
    void EndPictures();
    void DrawSprites(const Mat4& viewProj, const Vec3& eye);
    /// Milestone G.10: the rain map (see the top), and the rain itself.
    void RenderRainMap();
    void DrawRain(const Mat4& viewProj, const RtsCamera& camera, const Lighting& light, float time);

    static bool IsVisible(Visibility v, bool night) {
        return v == Visibility::Always || (v == Visibility::NightOnly) == night;
    }
    bool Hidden(int object) const { return object >= 0 && object < (int)mHidden.size() && mHidden[(size_t)object]; }
    bool ItemVisible(const Item& item, bool night) const {
        if (Hidden(item.object)) return false;
        if (item.lampSwitch >= 0) return LampLit(item.lampSwitch, mDarkness) == item.lampLit;
        return IsVisible(item.visibility, night);
    }
    void ChooseLights(const Vec3& target, float viewRadius);
    // ---- milestone M.2, the modern looks: many lights, sorted into screen tiles (TileLights in the lit shader)
    struct ModernLight {
        Vec3 position;
        float range = 10.f;
        Vec3 color;                 // linear
        bool boxed = false;         // lights only inside [lo, hi] (a room's lamp)
        Vec3 lo, hi;
        float constant = 1.f, quadratic = 0.2f;
        bool castsShadow = false;   // a lamp post or a room's lamp (milestone M.5)
        int shadowSlot = -1;
    };
    // ---- milestone M.5: shadows of the lamps - a depth cube per casting light (layers of a cube map array), the
    // nearest kPointShadowSlots lights in view; a light keeps its slot while it stays chosen, each frame the new ones
    // and a share of the others are drawn again (people move)
    static constexpr int kPointShadowSlots = 8, kPointShadowSize = 512, kPointShadowsPerFrame = 4;
    struct ShadowSlot {
        Vec3 position;
        float range = 0;
        bool used = false, keep = false, dirty = false;
        uint64_t drawnFrame = 0;
    };
    ShadowSlot mShadowSlots[kPointShadowSlots];
    uint64_t mFrameNumber = 0;
    bool mLightShadowsThisFrame = false, mPointShadowPass = false;
    ShaderProgram mPointShadowProgram, mCharacterPointShadowProgram, mCrowdPointShadowProgram;
    bool mPointShadowsReady = false;
    GLuint mPointShadowTexture = 0, mPointShadowFbo = 0;
    int AssignShadowSlot(const ModernLight& light);
    void RenderPointShadows(bool night);
public:
    /// Lamps whose shadows were drawn in the last frame (milestone M.5).
    int PointShadowsDrawn() const { return mPointShadowsDrawn; }
private:
    /// Draw on Vulkan (renderer_vk.cpp).
    void RenderShadowMapVulkan(const Mat4& shadowViewProj, bool night);
    int mPointShadowsDrawn = 0;
    std::vector<ModernLight> mRoomLights;   // a grid of lamps under each room's ceiling (MakeRoomLights)
    struct RoomBox {
        int building = -1;
        float floorY = 0, x0 = 0, z0 = 0, x1 = 0, z1 = 0;   // the model's box (until the footprints are known)
    };
    std::vector<RoomBox> mRoomBoxes;
    std::vector<std::array<float, 4>> mFootprints;   // by building id: x0, z0, x1, z1
    void MakeRoomLights();
    std::vector<Vec3> mDoorPoints;
    std::vector<uint8_t> mDoorHas;
    void BuildModernLights(const Mat4& viewProj, int width, int height, const Vec3& target, float viewRadius,
                           bool night, ModernPost& post);
    void ApplyModernUniforms(ShaderProgram& program, const Lighting& light, bool night);
    ShaderProgram mWorldModern, mCharacterModern, mCrowdModern;
    bool mModernReady = false, mModernThisFrame = false, mCrowdModernReady = false;
    // milestone S.5: the modern programs that trace their shadows (renderer_vk.cpp), and the scene they trace
    ShaderProgram mWorldRay, mCharacterRay, mCrowdRay;
    bool mRayReady = false, mRayThisFrame = false;
    uint32_t mRayFrame = 0;
    std::map<std::pair<const MorphMesh*, const void*>, std::vector<vk::RayGeometry>> mRayManGeometry;   // see BuildRayScene
    /// The scene for this frame's rays: what the sun's shadow map would draw, the men near `centre` posed.
    bool BuildRayScene(bool night, const Vec3& centre, float radius);
    /// kind: 0 the solid batches, 1 the glass of a solid item, 2 a see-through or 3 an additive item's batches.
    int RayModel(const GpuModel& model, const GpuLayer& layer, int kind);
    GLuint mLightTbo = 0, mLightTexture = 0, mTileTbo = 0, mTileTexture = 0;
    int mTilesX = 1, mTileSize = 48;
    size_t mModernLightCount = 0;
    std::vector<float> mModernLightData;
    std::vector<uint32_t> mTileData;
    void ApplyLights(ShaderProgram& program, bool on);
    struct Lamp {
        Vec3 position;            // the light, 3.8 m above the lamp's foot (0x524af0)
        float lampSwitch = 0;
        int object = -1;          // its StaticObject (a lamp knocked over gives no light)
    };
    std::vector<Lamp> mLamps;
    float mDarkness = 0;
    std::vector<float> mLightData;   // the chosen lights: 3 x vec4 each (position, colour, attenuation)
    int mLightCount = 0;

    std::unique_ptr<TextureCache> mTextures;
    std::unique_ptr<ModelCache> mModels;

    std::vector<StaticObject> mScene;
    std::vector<BuildingView> mBuildingViews;
    std::vector<bool> mRuins;
    std::vector<bool> mHidden;   // by static object (SetHiddenObjects)
    std::vector<uint8_t> mDoorsOpen;
    std::vector<int> mFocusBuildings;
    std::vector<std::array<float, 4>> mFocusAreas;
    float mOutsideShade = 1.f;   // colour of what is outside the focus buildings
    float ShadeOf(int building) const;
    float ShadeAt(const Vec3& p) const;
    float CharacterGlow(const CharacterDraw& c) const;
    std::vector<bool> mBuildingHasLid;   // per building: it has a "ceiling" (needed to be cut away)
    std::vector<float> mBuildingTops;    // per building: its highest point (BuildingTops)
    std::vector<Item> mItems;
    // the items by where they stand: a pass looks only at the squares it sees, not at the whole city (the joined city
    // has some 60000 items, and every lamp's shadow is six passes)
    struct Sector {
        Vec3 centre;                 // a sphere around all its items' spheres
        float radius = 0;
        std::vector<uint32_t> items;
    };
    std::vector<Sector> mSectors;
    std::vector<uint32_t> mSeenItems;   // SeenItems' last answer, for the passes that share a view
    Mat4 mSeenViewProj;
    bool mSeenValid = false;
    void BuildSectors();
    /// The items in the view of the pass (all of them without culling), in mItems' order.
    const std::vector<uint32_t>& SeenItems();
    bool mItemsShowHelpers = false;
    bool mOpenAll = false;            // RenderSettings::openAllBuildings of the current frame
    bool mShadowsThisFrame = false;
    int mSceneSamples = 1;
    bool mPointShadowsCleared = false;   // Vulkan: the shadow cubes cleared once before they are read   // the scene's samples this frame (lit.frag's uSampleCount on Vulkan)

    ShaderProgram mWorldProgram, mCharacterProgram, mShadowProgram, mCharacterShadowProgram, mSpriteProgram;
    ShaderProgram mCrowdProgram, mCrowdShadowProgram;   // milestone G.3
    bool mInstancing = false;
    GLuint mInstanceBuffer = 0;
    size_t mInstanceBufferBytes = 0;
    std::vector<const CharacterDraw*> mCrowdList;
    std::vector<CharacterDraw> mSingleList;
    std::vector<float> mInstanceData;
    size_t mCharacterDrawCalls = 0;
    GLuint mSpriteVao = 0, mSpriteBuffer = 0;
    GLuint mShadowFramebuffer = 0, mShadowTexture = 0;
    // milestone G.6: the city's casters alone, kept between frames
    GLuint mStaticShadowFramebuffer = 0, mStaticShadowTexture = 0;
    bool mStaticShadowValid = false;
    Mat4 mStaticShadowViewProj = Mat4::Identity();
    uint64_t mStaticShadowKey = 0;
    Vec3 mShadowSun{0, -1, 0};   // the sun direction the shadow map was made for (follows in 0.25 degree steps)
    size_t mShadowRebuilds = 0;
    std::unique_ptr<PostProcess> mPost;   // the remastered look (null: not supported)
    bool mRemasterThisFrame = false;
    bool mCoverageThisFrame = false;   // milestone Q.2: alpha-to-coverage in this frame's opaque passes
    int mSceneWidth = 0, mSceneHeight = 0;
    float mLodBias = 0.f;   // milestone G.8
    Vec3 mSpriteLight{1, 1, 1};   // milestone G.9: the day's light on smoke
    // milestone G.10: the weather
    ShaderProgram mRainProgram;
    bool mRainReady = false;
    GLuint mRainVao = 0;
    GLuint mRainMapFramebuffer = 0, mRainMapTexture = 0;
    bool mRainMapValid = false, mRainMapOn = false;
    float mRainArea[4] = {0, 0, 0, 0};   // centre x, z, 1 / half size x, z
    float mRainTop = 0, mRainRange = 1;  // metres: the map's top and depth range
    Vec3 mSceneLo{1e9f, 1e9f, 1e9f}, mSceneHi{-1e9f, -1e9f, -1e9f};   // the static scene's box
    static constexpr int kRainMapSize = 2048;
    // milestone G.11: the snow's tracks, over the rain map's area (one byte per texel: how deep the snow is trodden)
    void UpdateTrails(const Lighting& light, float time);
    bool TrailTexel(const Vec3& p, float& u, float& v) const;
    static constexpr int kTrailSize = 4096;
    std::vector<uint8_t> mTrails;
    GLuint mTrailTexture = 0;
    bool mTrailsWanted = false, mTrailsUploaded = false;
    int mTrailDirty[4] = {kTrailSize, kTrailSize, -1, -1};   // x0, y0, x1, y1 of what changed since the upload
    float mTrailFadeAt = 0;
    float mAnisotropyMax = 1.f;
    GLuint mExploredTexture = 0;           // SetExploration
    bool mExplorationOn = false;
    unsigned mExploredVersion = ~0u;
    float mExploredScaleX = 0, mExploredScaleZ = 0;   // world metres -> texture coordinates
    GLuint mPortraitFramebuffer = 0, mPortraitDepth = 0;
    std::map<int, GLuint> mPortraitTextures;   // key -> colour texture
    std::map<int, GLuint> mModelViewTextures;  // key -> colour texture (milestone G.5)
    void RenderModelViews();
    void PreparePictureTarget();
    static constexpr int kShadowMapSize = 4096;
    size_t mDrawCalls = 0;
    size_t mCharactersFar = 0;   // left out before any pass
    size_t mCharactersDrawn = 0, mCharactersCulled = 0, mShadowDrawCalls = 0;
    // frustum culling of people and dynamic models (review 7.6 item 3): the pass's view x projection
    Mat4 mCullViewProj = Mat4::Identity();
    bool mCull = false;
    // the shadow pass also needs the shadow to fall into the camera's view (InView)
    bool mShadowCulling = false;
    Mat4 mViewProj = Mat4::Identity();
    Vec3 mSunDirection{0, -1, 0};
    bool InView(const Vec3& centre, float radius) const;
    bool mCountCharacters = false;   // the main pass counts drawn / culled
    // ---- milestone S.2: temporal anti-aliasing
    bool mTemporalThisFrame = false;
    bool mRayBounceThisFrame = false;   // milestone S.5c: global illumination traced this frame
    int mRayDebug = 0;                  // milestone X.A.0: RenderSettings::rayDebug while tracing, else 0
    bool mRecordMotion = false;      // the main passes of a temporal frame: where things are now is kept for the next
    bool mMotionValid = false;       // the last frame was temporal too: its positions are known
    uint32_t mJitterIndex = 0;
    Mat4 mPrevViewProj = Mat4::Identity();   // without the jitter
    struct PrevCharacter {
        Vec3 position;
        float yaw = 0, frameA = 0, frameB = 0, lerp = 0;
    };
    std::unordered_map<uint32_t, Mat4> mPrevMotion, mNextMotion;               // DynamicDraw::motion -> world
    std::unordered_map<uint32_t, PrevCharacter> mPrevCharacters, mNextCharacters;   // CharacterDraw::motion
    /// Where a dynamic was a frame ago (its world now if not known), and keeps where it is now.
    Mat4 PreviousWorld(const DynamicDraw& d);
public:
    /// The temporal anti-aliasing starts again (a new level or a jump of the camera: nothing of the last frame is used).
    void ResetHistory();
private:
};

}  // namespace reborn

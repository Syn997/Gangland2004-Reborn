// render/renderer.cpp - see renderer.h
#include "render/renderer.h"

#include "core/log.h"
#include "core/strings.h"
#include "formats/mmo_model.h"
#include "render/post_process.h"
#include "render/shader_sources.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace reborn {

namespace {
/// A sphere against the six planes of a view x projection (Gribb / Hartmann); false if it is fully outside.
bool SphereInView(const Mat4& vp, const Vec3& c, float radius) {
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
constexpr float kDynamicRadius = 6.f;      // cars, markers, weapons, blood: generous
}  // namespace

namespace {

constexpr float kOpaqueAlphaRef = 0.45f;    // alpha-tested cut-outs (fences, leaves)
constexpr float kBlendedAlphaRef = 0.02f;
constexpr float kLitWindowGlow = 0.85f;     // emissive strength of night-only opaque objects
constexpr float kCharacterAmbientBoost = 1.15f;
constexpr float kOutsideDarkening = 0.65f;  // the street while your men are inside a building: 35 % of its colour

/// "wall7" -> true, *number = 7
bool IsWallVariant(const std::string& layerName, int* number) {
    if (layerName.size() < 5 || !StartsWith(layerName, "wall")) return false;
    for (size_t i = 4; i < layerName.size(); ++i)
        if (!std::isdigit((unsigned char)layerName[i])) return false;
    *number = std::atoi(layerName.c_str() + 4);
    return true;
}

bool IsWaterLayer(const std::string& layerName) { return StartsWith(layerName, "water"); }

/// One layer of a static object and the building part it belongs to.
struct SelectedLayer {
    const GpuLayer* layer;
    Renderer::Part part;
};

/// Layers of a building model that belong to its interior (the original merges "workzone" and
/// "operate" into "inside" when it loads a building; they hold counters, bars, gaming tables ...).
bool IsInteriorLayer(const std::string& name) {
    return name == "inside" || name == "workzone" || name == "operate" || name == "mirror" ||
           name == "animated object" || name == "door open";
}

/// Layers the original never draws: "ground" is the building's floor plate for the ground map, the
/// shadow layers are projected shadows that Reborn replaces with real ones. Some models spell the
/// shadow box "outside shadows".
bool IsNeverDrawn(const std::string& name) {
    return name == "ground" || StartsWith(name, "outside shadow") || name == "misc dropshadow";
}

/// Picks the layers of a static object that should be drawn, and the part of the building each is.
///   * explicit layer list (building tops, window drapes): exactly those
///   * otherwise all layers, except
///       - facades: only the requested "wall<N>" (or the lowest N if that one does not exist)
///       - helper layers (collision, path ...) unless showHelpers
///       - the layers the original never draws (IsNeverDrawn)
std::vector<SelectedLayer> SelectLayers(const GpuModel& model, const StaticObject& object, bool showHelpers) {
    using Part = Renderer::Part;
    std::vector<SelectedLayer> result;
    const Part topOrAlways = object.generatedTop ? Part::Top : Part::Always;
    if (!object.layers.empty()) {
        for (const std::string& name : object.layers)
            if (const GpuLayer* layer = model.Layer(name)) result.push_back({layer, topOrAlways});
        return result;
    }

    int lowestWall = -1, wantedWall = -1, number;
    for (const GpuLayer& layer : model.layers) {
        if (!IsWallVariant(layer.name, &number)) continue;
        if (lowestWall < 0 || number < lowestWall) lowestWall = number;
        if (number == object.wallVariant) wantedWall = number;
    }
    const int wall = wantedWall >= 0 ? wantedWall : lowestWall;

    for (const GpuLayer& layer : model.layers) {
        const std::string& name = layer.name;
        if (IsWallVariant(name, &number)) {
            if (number == wall) result.push_back({&layer, topOrAlways});
            continue;
        }
        if (name == "ground" && object.buildingId >= 0) {
            result.push_back({&layer, Part::Underlay});
            continue;
        }
        if (IsNeverDrawn(name)) continue;
        if (object.buildingId >= 0) {   // building parts (checked before the helper words: "workzone", "door")
            if (name == "workzone physics" || name == "operate physics") continue;
            if (IsInteriorLayer(name)) {
                result.push_back({&layer, Part::Interior});
                continue;
            }
            if (name == "ceiling") {
                result.push_back({&layer, Part::Ceiling});
                continue;
            }
            if (name == "door closed") {
                result.push_back({&layer, Part::ClosedDoor});
                continue;
            }
        }
        if (!showHelpers && IsHelperLayer(name)) continue;
        if (name == "lightfromshop") continue;   // the light in front of a shop: its own night item
        result.push_back({&layer, topOrAlways});
    }
    return result;
}

void SetBlendState(BlendMode blend) {
    if (blend == BlendMode::Additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    else glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

}  // namespace

// ---------------------------------------------------------------------------------------- setup

Renderer::~Renderer() {
    if (mInstanceBuffer) glDeleteBuffers(1, &mInstanceBuffer);
    if (mStaticShadowFramebuffer) glDeleteFramebuffers(1, &mStaticShadowFramebuffer);
    if (mStaticShadowTexture) glDeleteTextures(1, &mStaticShadowTexture);
    if (mShadowFramebuffer) glDeleteFramebuffers(1, &mShadowFramebuffer);
    if (mShadowTexture) glDeleteTextures(1, &mShadowTexture);
    if (mPortraitFramebuffer) glDeleteFramebuffers(1, &mPortraitFramebuffer);
    if (mPortraitDepth) glDeleteTextures(1, &mPortraitDepth);
    for (auto& entry : mPortraitTextures) glDeleteTextures(1, &entry.second);
    for (auto& entry : mModelViewTextures) glDeleteTextures(1, &entry.second);
    if (mRainMapFramebuffer) glDeleteFramebuffers(1, &mRainMapFramebuffer);
    if (mRainMapTexture) glDeleteTextures(1, &mRainMapTexture);
    if (mRainVao) glDeleteVertexArrays(1, &mRainVao);
    if (mTrailTexture) glDeleteTextures(1, &mTrailTexture);
}

bool Renderer::Init(int glVersion, const std::string& shaderDirectory, const std::string& cacheDirectory,
                    bool dumpShaders) {
    mTextures = std::make_unique<TextureCache>();
    mModels = std::make_unique<ModelCache>(*mTextures);
    ShaderProgram::Configure(shaderDirectory, glVersion >= 41 ? cacheDirectory : std::string(), dumpShaders);

    bool ok = mWorldProgram.Build("world", shaders::kWorldVertex, shaders::kLitFragment);
    ok &= mCharacterProgram.Build("character", shaders::kCharacterVertex, shaders::kLitFragment);
    ok &= mShadowProgram.Build("shadow", shaders::kShadowVertex, shaders::kShadowFragment);
    ok &= mCharacterShadowProgram.Build("character shadow", shaders::kCharacterShadowVertex, shaders::kShadowFragment);
    ok &= mSpriteProgram.Build("sprite", shaders::kSpriteVertex, shaders::kSpriteFragment);
    if (!ok) return false;
    // milestone G.10: without it, no falling rain (the wet streets and the fog still work)
    mRainReady = mRainProgram.Build("rain", shaders::kRainVertex, shaders::kRainFragment);
    if (mRainReady) glGenVertexArrays(1, &mRainVao);
    else LogWarn("rain: its shaders did not build; no falling rain");
    // milestone G.3: people in batches; without (a driver that cannot build them) each man is drawn on his own
    mInstancing = mCrowdProgram.Build("crowd", shaders::kCrowdVertex, shaders::InstancedLitFragment()) &&
                  mCrowdShadowProgram.Build("crowd shadow", shaders::kCrowdShadowVertex, shaders::kShadowFragment);
    if (mInstancing) glGenBuffers(1, &mInstanceBuffer);
    else LogWarn("people are drawn one by one (the instanced shaders did not build)");

    // depth textures the sun renders into, compared in the shader (sampler2DShadow): the frame's map and the city's
    // casters kept between frames (milestone G.6)
    auto shadowTarget = [](GLuint& texture, GLuint& framebuffer) {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowMapSize, kShadowMapSize, 0, GL_DEPTH_COMPONENT,
                     GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texture, 0);
        const GLenum noColor = GL_NONE;
        glDrawBuffers(1, &noColor);
        const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return complete;
    };
    if (!shadowTarget(mShadowTexture, mShadowFramebuffer)) {
        LogWarn("shadow framebuffer incomplete; shadows disabled");
        mShadowFramebuffer = 0;
    }
    if (!shadowTarget(mStaticShadowTexture, mStaticShadowFramebuffer)) {
        LogWarn("the city's shadow map cannot be kept; redrawn every frame");
        mStaticShadowFramebuffer = 0;
    }

    // milestone G.6: the remastered look on OpenGL 4.5+
    if (glVersion >= 45) {
        auto post = std::make_unique<PostProcess>();
        if (post->Init()) mPost = std::move(post);
        else LogWarn("remastered look: its shaders did not build; original look");
        if (glVersion >= 46 || HasGlExtension("GL_ARB_texture_filter_anisotropic") ||
            HasGlExtension("GL_EXT_texture_filter_anisotropic")) {
            GLfloat most = 1.f;
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &most);
            mAnisotropyMax = std::max(1.f, std::min(8.f, most));
        }
    }
    LogInfo("Renderer: OpenGL %d.%d, look %s, anisotropy up to %.0fx, programs %d cached / %d compiled", glVersion / 10,
            glVersion % 10, mPost ? "remaster available" : "original only", mAnisotropyMax,
            ShaderProgram::CachedPrograms(), ShaderProgram::CompiledPrograms());
    return true;
}

void Renderer::SetStaticScene(const std::vector<StaticObject>& objects) {
    mScene = objects;
    mBuildingViews.clear();
    mRuins.clear();
    BuildItems(RenderSettings{});
}

void Renderer::BuildItems(const RenderSettings& settings) {
    mStaticShadowValid = false;
    mRainMapValid = false;
    mSceneLo = Vec3(1e9f, 1e9f, 1e9f);
    mSceneHi = Vec3(-1e9f, -1e9f, -1e9f);
    mItems.clear();
    mLamps.clear();
    mBuildingHasLid.clear();
    mBuildingTops.clear();
    mItemsShowHelpers = settings.showHelperLayers;

    for (const StaticObject& object : mScene) {
        const GpuModel* model = mModels->Get(object.model);
        if (!model) continue;
        Item base;
        base.model = model;
        base.world = object.world;
        base.blend = object.blend;
        base.visibility = object.visibility;
        base.building = object.buildingId;

        // one item per part, so a building can switch parts on and off every frame
        constexpr int kParts = 6;
        Item parts[kParts];
        for (int i = 0; i < kParts; ++i) {
            parts[i] = base;
            parts[i].part = (Part)i;
            // the original draws interiors without normals, i.e. unlit at their full texture colour
            parts[i].receivesShadows = (Part)i != Part::Interior;
            parts[i].emissive = (Part)i == Part::Interior ? 1.f : 0.f;
        }
        // the floor plate goes under the lowest floor: a sunken shop (the arms dealer's floor is 1 m below the street)
        // must not be covered by it
        float floorDepth = 0;
        if (const GpuLayer* floor = model->Layer("inside height")) floorDepth = std::min(0.f, floor->minY);
        parts[(int)Part::Underlay].world = Mat4::Translate(Vec3(0, floorDepth - 0.04f, 0)) * object.world;
        parts[(int)Part::Underlay].shade = 0.22f;
        // a lamp post (0x5248c0): "light" (the lit head) and "drop_shadow" (its pool of light on the pavement,
        // additive) only while it is lit, "no_light" (the dark head) otherwise; "post" always
        Item lampLit = base, lampDark = base, lampPool = base;
        lampLit.lampSwitch = lampDark.lampSwitch = lampPool.lampSwitch = object.lampSwitch;
        lampLit.lampLit = lampPool.lampLit = true;
        lampPool.blend = BlendMode::Additive;
        lampPool.receivesShadows = false;
        for (const SelectedLayer& selected : SelectLayers(*model, object, settings.showHelperLayers)) {
            const std::string name = ToLower(selected.layer->name);
            // "drop_shadow" is the small dark blob under the post (fire_hydrat_shadow_16.tga), the projected shadow the
            // original draws while the lamp is lit; Reborn's real shadows replace it like the other projected shadows
            if (object.lamp && name == "drop_shadow") continue;
            if (object.lamp && (name == "light" || name == "no_light")) {
                (name == "light" ? lampLit : name == "no_light" ? lampDark : lampPool).layers.push_back(selected.layer);
                continue;
            }
            Item& item = parts[(int)selected.part];
            (IsWaterLayer(selected.layer->name) ? item.waterLayers : item.layers).push_back(selected.layer);
        }
        if (object.lamp) mLamps.push_back({object.world.TransformPoint(Vec3(0, 3.8f, 0)), object.lampSwitch});
        if (object.buildingId >= 0 && !parts[(int)Part::Ceiling].layers.empty()) {
            if ((int)mBuildingHasLid.size() <= object.buildingId) mBuildingHasLid.resize(object.buildingId + 1, false);
            mBuildingHasLid[object.buildingId] = true;
        }
        // the model's box in the world, as a sphere (a corner of the box may be anywhere around it)
        const Vec3 lo(model->boundsMin[0], model->boundsMin[1], model->boundsMin[2]);
        const Vec3 hi(model->boundsMax[0], model->boundsMax[1], model->boundsMax[2]);
        const Vec3 centre = object.world.TransformPoint((lo + hi) * 0.5f);
        float radius = 0, top = -1e9f;
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 p((corner & 1) ? hi.x : lo.x, (corner & 2) ? hi.y : lo.y, (corner & 4) ? hi.z : lo.z);
            const Vec3 world = object.world.TransformPoint(p);
            radius = std::max(radius, Length(world - centre));
            top = std::max(top, world.y);
            mSceneLo = Vec3(std::min(mSceneLo.x, world.x), std::min(mSceneLo.y, world.y), std::min(mSceneLo.z, world.z));
            mSceneHi = Vec3(std::max(mSceneHi.x, world.x), std::max(mSceneHi.y, world.y), std::max(mSceneHi.z, world.z));
        }
        if (object.buildingId >= 0) {   // the building with its upper floors and roof (milestone G.4)
            if ((int)mBuildingTops.size() <= object.buildingId) mBuildingTops.resize(object.buildingId + 1, 0.f);
            mBuildingTops[object.buildingId] = std::max(mBuildingTops[object.buildingId], top);
        }
        for (Item& item : parts) {
            item.centre = centre;
            item.radius = radius + 2.f;   // the underlay and the floor plate sit a little lower
            if (!item.layers.empty() || !item.waterLayers.empty()) mItems.push_back(std::move(item));
        }
        for (Item* lampPart : {&lampLit, &lampDark, &lampPool}) {
            lampPart->centre = centre;
            lampPart->radius = radius + 4.f;   // the pool of light reaches further than the post
            if (!lampPart->layers.empty()) mItems.push_back(std::move(*lampPart));
        }

        // the light a shop throws onto the pavement at night: additive, its material colour set to 0x1e5a5a5a
        // (gangland.exe 0x521016: 35 % grey at 12 % alpha) - a faint glow, not the texture's full white
        if (object.buildingId >= 0)
            if (const GpuLayer* light = model->Layer("lightfromshop")) {
                Item glow = base;
                glow.centre = centre;
                glow.radius = radius + 6.f;   // the light falls on the pavement in front
                glow.layers = {light};
                glow.blend = BlendMode::Additive;
                glow.visibility = Visibility::NightOnly;
                glow.receivesShadows = false;
                glow.shade = 0x5a / 255.f;
                glow.opacity = 0x1e / 255.f;
                mItems.push_back(std::move(glow));
            }
    }
    LogInfo("Renderer: %zu objects, %zu models, %zu textures", mItems.size(), mModels->Count(), mTextures->Count());
}

void Renderer::SetInteriorFocus(const std::vector<int>& buildings, const std::vector<std::array<float, 4>>& areas,
                                float darkness) {
    mFocusBuildings = buildings;
    mFocusAreas = areas;
    mOutsideShade = buildings.empty() ? 1.f : 1.f - kOutsideDarkening * std::clamp(darkness, 0.f, 1.f);
}

void Renderer::SetRuins(const std::vector<int>& buildings) {
    const std::vector<bool> before = mRuins;
    mRuins.assign(mRuins.size(), false);
    for (int b : buildings) {
        if (b < 0) continue;
        if ((int)mRuins.size() <= b) mRuins.resize((size_t)b + 1, false);
        mRuins[(size_t)b] = true;
    }
    if (mRuins != before) mRainMapValid = false;   // a ruin has no roof: its rubble gets wet
}

float Renderer::ShadeOf(int building) const {
    const float burnt = building >= 0 && building < (int)mRuins.size() && mRuins[(size_t)building] ? 0.3f : 1.f;
    if (mOutsideShade >= 1.f) return burnt;
    return burnt * (std::find(mFocusBuildings.begin(), mFocusBuildings.end(), building) != mFocusBuildings.end() ? 1.f : mOutsideShade);
}

float Renderer::ShadeAt(const Vec3& p) const {
    if (mOutsideShade >= 1.f) return 1.f;
    for (const auto& a : mFocusAreas)
        if (p.x >= a[0] && p.x <= a[2] && p.z >= a[1] && p.z <= a[3]) return 1.f;
    return mOutsideShade;
}

bool Renderer::PartVisible(const Item& item) const {
    if (item.part == Part::Always) return true;
    BuildingView view = BuildingView::Closed;
    if (mOpenAll) view = BuildingView::Open;
    else if (item.building >= 0 && item.building < (int)mBuildingViews.size()) view = mBuildingViews[item.building];
    if (item.building >= 0 && item.building < (int)mRuins.size() && mRuins[(size_t)item.building]) view = BuildingView::Open;
    // a building without a ceiling lid cannot be cut away (the background would show through): drawn whole
    if (view == BuildingView::CutAway &&
        (item.building >= (int)mBuildingHasLid.size() || !mBuildingHasLid[item.building]))
        view = BuildingView::Closed;
    switch (item.part) {
    case Part::Top: return view == BuildingView::Closed;
    case Part::Interior: return true;   // always loaded and drawn: a closed building's open sides show it
    case Part::Ceiling: return view == BuildingView::CutAway;
    case Part::ClosedDoor: return view != BuildingView::Open;
    case Part::Underlay: return view == BuildingView::Open;
    default: return true;
    }
}

// ---------------------------------------------------------------------------------------- drawing helpers

void Renderer::DrawStaticItems(ShaderProgram& program, BlendMode blend, bool night, bool shadowPass) {
    bool receivingShadows = true;
    // see-through batches (glass) of opaque objects are drawn with the blended objects
    const bool glassPass = blend == BlendMode::Alpha && !shadowPass;
    for (const Item& item : mItems) {
        const bool glassOnly = glassPass && item.blend == BlendMode::Opaque;
        if ((item.blend != blend && !glassOnly) || !ItemVisible(item, night) || !PartVisible(item)) continue;
        if (mCull && !InView(item.centre, item.radius)) continue;   // outside the view
        program.Set("uModel", item.world);
        if (!shadowPass) {
            const bool litWindow = item.visibility == Visibility::NightOnly && blend == BlendMode::Opaque;
            program.Set("uEmissive", litWindow ? kLitWindowGlow : item.emissive);
            if (item.receivesShadows != receivingShadows) {   // interiors: lit evenly, like the original
                receivingShadows = item.receivesShadows;
                program.Set("uUseShadows", receivingShadows && mShadowsThisFrame ? 1.f : 0.f);
            }
        }
        glBindVertexArray(item.model->vao);
        for (const GpuLayer* layer : item.layers)
            for (const DrawBatch& batch : layer->batches) {
                const bool glass = batch.opacity < 1.f;
                if (item.blend == BlendMode::Opaque && glass != glassOnly) continue;
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                if (!shadowPass) {
                    const float shade = item.shade * ShadeOf(item.building);
                    program.Set("uColor", batch.color[0] * shade, batch.color[1] * shade, batch.color[2] * shade,
                                (glass ? batch.opacity : 1.f) * item.opacity);
                }
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
    }
    if (!shadowPass && !receivingShadows) program.Set("uUseShadows", mShadowsThisFrame ? 1.f : 0.f);
}

void Renderer::DrawWater(ShaderProgram& program, bool night) {
    program.Set("uEmissive", 0.f);
    for (const Item& item : mItems) {
        if (item.waterLayers.empty() || !ItemVisible(item, night) || !PartVisible(item)) continue;
        if (mCull && !InView(item.centre, item.radius)) continue;
        program.Set("uModel", item.world);
        glBindVertexArray(item.model->vao);
        for (const GpuLayer* layer : item.waterLayers) {
            // "water0".."water9": odd and even layers flow in opposite directions
            program.Set("uWater", (float)(1 + (std::atoi(layer->name.c_str() + 5) & 1)));
            for (const DrawBatch& batch : layer->batches) {
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                program.Set("uColor", batch.color[0], batch.color[1], batch.color[2], 1.f);
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
        }
    }
    program.Set("uWater", 0.f);
}


void Renderer::DrawDynamics(ShaderProgram& program, BlendMode blend, bool shadowPass) {
    for (const DynamicDraw& d : dynamics) {
        if (!d.model || d.blend != blend) continue;
        if (mCull && !InView(d.world.TransformPoint(Vec3()), kDynamicRadius)) continue;
        program.Set("uModel", d.world);
        if (!shadowPass) program.Set("uEmissive", d.emissive);
        // markers and lights stay bright; cars and props outside darken with the street
        const float shade = d.emissive >= 0.5f ? 1.f : ShadeAt(d.world.TransformPoint(Vec3()));
        glBindVertexArray(d.model->vao);
        for (const GpuLayer* layer : d.layers)
            for (const DrawBatch& batch : layer->batches) {
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                if (!shadowPass)
                    program.Set("uColor", batch.color[0] * d.tint.x * shade, batch.color[1] * d.tint.y * shade,
                                batch.color[2] * d.tint.z * shade, 1.f);
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
    }
    glBindVertexArray(0);
}


void Renderer::DrawCharacterList(ShaderProgram& program, const std::vector<CharacterDraw>& list, bool shadowPass) {
    for (const CharacterDraw& c : list) {
        if (!c.mesh || !c.animation || !c.textures || !c.animation->frameBuffer || c.animation->keyTimes.empty())
            continue;
        if (mCull && !InView(c.position + Vec3(0, 0.9f, 0), kCharacterRadius)) {
            if (mCountCharacters) ++mCharactersCulled;
            continue;
        }
        if (mCountCharacters) ++mCharactersDrawn;
        const MorphAnimation& anim = *c.animation;
        const MorphSample sample = SampleMorph(anim, c.animTime);
        // crossfade: stream A holds the old animation's pose, stream B the new one's (nearest key frames)
        const bool blend = c.blendFrom && c.blendWeight > 0 && c.blendFrom->frameBuffer &&
                           !c.blendFrom->keyTimes.empty();
        MorphSample old;
        if (blend) old = SampleMorph(*c.blendFrom, c.blendFromTime);
        const GLuint bufferA = blend ? c.blendFrom->frameBuffer : anim.frameBuffer;
        const size_t frameA = blend ? (old.lerp < 0.5f ? old.frameA : old.frameB) : sample.frameA;
        const size_t frameB = blend ? (sample.lerp < 0.5f ? sample.frameA : sample.frameB) : sample.frameB;

        program.Set("uModel", Mat4::Translate(c.position) * Mat4::RotateY(c.yaw));
        program.Set("uLerp", blend ? 1.f - c.blendWeight : sample.lerp);
        if (!shadowPass) program.Set("uEmissive", c.highlight);

        // point attributes 0/1 at frame A and 3/4 at frame B inside the animation buffer
        glBindVertexArray(c.mesh->vao);
        const GLsizei stride = 6 * sizeof(float);
        const size_t frameBytes = c.mesh->vertexCount * stride;
        const struct { GLuint location; GLuint buffer; size_t frame; size_t offset; } streams[] = {
            {0, bufferA, (blend ? c.blendFrom->firstFrame : anim.firstFrame) + frameA, 0},
            {1, bufferA, (blend ? c.blendFrom->firstFrame : anim.firstFrame) + frameA, 12},
            {3, anim.frameBuffer, anim.firstFrame + frameB, 0}, {4, anim.frameBuffer, anim.firstFrame + frameB, 12}};
        for (const auto& s : streams) {
            glBindBuffer(GL_ARRAY_BUFFER, s.buffer);
            glEnableVertexAttribArray(s.location);
            glVertexAttribPointer(s.location, 3, GL_FLOAT, GL_FALSE, stride,
                                  (const void*)(uintptr_t)(s.frame * frameBytes + s.offset));
        }

        for (const MorphBatch& batch : c.mesh->batches) {
            if (batch.material < 0 || batch.material >= (int)c.textures->size()) continue;
            const Texture* texture = (*c.textures)[batch.material];
            if (!texture) continue;   // hidden material (weapon sockets ...)
            glBindTexture(GL_TEXTURE_2D, texture->id);
            if (!shadowPass) {
                const float shade = ShadeAt(c.position);
                program.Set("uColor", c.tint.x * shade, c.tint.y * shade, c.tint.z * shade, 1.f);
            }
            glDrawElements(GL_TRIANGLES, (GLsizei)batch.indexCount, GL_UNSIGNED_INT,
                           (const void*)(uintptr_t)(batch.firstIndex * sizeof(uint32_t)));
            ++mDrawCalls;
            ++mCharacterDrawCalls;
        }
    }
    glBindVertexArray(0);
}

void Renderer::DrawCharacters(ShaderProgram& single, ShaderProgram& crowd, bool shadowPass) {
    if (!mInstancing) {
        single.Use();
        DrawCharacterList(single, characters, shadowPass);
        return;
    }
    mCrowdList.clear();
    mSingleList.clear();
    for (const CharacterDraw& c : characters) {
        if (c.mesh && c.mesh->frameTexture) mCrowdList.push_back(&c);
        else mSingleList.push_back(c);
    }
    if (!mSingleList.empty()) {
        single.Use();
        DrawCharacterList(single, mSingleList, shadowPass);
    }
    if (!mCrowdList.empty()) {
        crowd.Use();
        DrawCrowd(crowd, mCrowdList, shadowPass);
    }
}

// Milestone G.3: the men are sorted by type and skin; each group is one instanced draw per material, every man's
// pose fetched from the type's frame texture by his own key frames (the same choice as DrawCharacterList).
void Renderer::DrawCrowd(ShaderProgram& program, const std::vector<const CharacterDraw*>& list, bool shadowPass) {
    struct Entry {
        const CharacterDraw* draw;
        float data[12];
    };
    std::vector<Entry> entries;
    entries.reserve(list.size());
    for (const CharacterDraw* cp : list) {
        const CharacterDraw& c = *cp;
        if (!c.animation || !c.textures || !c.animation->frameBuffer || c.animation->keyTimes.empty()) continue;
        if (mCull && !InView(c.position + Vec3(0, 0.9f, 0), kCharacterRadius)) {
            if (mCountCharacters) ++mCharactersCulled;
            continue;
        }
        if (mCountCharacters) ++mCharactersDrawn;
        const MorphAnimation& anim = *c.animation;
        const MorphSample sample = SampleMorph(anim, c.animTime);
        const bool blend = c.blendFrom && c.blendWeight > 0 && c.blendFrom->frameBuffer &&
                           !c.blendFrom->keyTimes.empty();
        float frameA, frameB, lerp;
        if (blend) {
            const MorphSample old = SampleMorph(*c.blendFrom, c.blendFromTime);
            frameA = (float)(c.blendFrom->firstFrame + (old.lerp < 0.5f ? old.frameA : old.frameB));
            frameB = (float)(anim.firstFrame + (sample.lerp < 0.5f ? sample.frameA : sample.frameB));
            lerp = 1.f - c.blendWeight;
        } else {
            frameA = (float)(anim.firstFrame + sample.frameA);
            frameB = (float)(anim.firstFrame + sample.frameB);
            lerp = sample.lerp;
        }
        const float shade = shadowPass ? 1.f : ShadeAt(c.position);
        entries.push_back({cp, {c.position.x, c.position.y, c.position.z, c.yaw, frameA, frameB, lerp,
                                shadowPass ? 0.f : c.highlight, c.tint.x * shade, c.tint.y * shade, c.tint.z * shade, 1.f}});
    }
    if (entries.empty()) return;
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.draw->mesh != b.draw->mesh) return a.draw->mesh < b.draw->mesh;
        return a.draw->textures < b.draw->textures;
    });
    mInstanceData.clear();
    for (const Entry& e : entries) mInstanceData.insert(mInstanceData.end(), e.data, e.data + 12);
    const size_t bytes = mInstanceData.size() * sizeof(float);
    glBindBuffer(GL_ARRAY_BUFFER, mInstanceBuffer);
    if (bytes > mInstanceBufferBytes) mInstanceBufferBytes = std::max(bytes, mInstanceBufferBytes * 2);
    glBufferData(GL_ARRAY_BUFFER, mInstanceBufferBytes, nullptr, GL_STREAM_DRAW);   // a fresh buffer each pass
    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, mInstanceData.data());

    program.Set("uFrames", 3);
    constexpr GLsizei kStride = 12 * sizeof(float);
    for (size_t first = 0; first < entries.size();) {
        const CharacterDraw& c = *entries[first].draw;
        size_t end = first + 1;
        while (end < entries.size() && entries[end].draw->mesh == c.mesh && entries[end].draw->textures == c.textures)
            ++end;
        const GLsizei count = (GLsizei)(end - first);
        glBindVertexArray(c.mesh->vao);
        glBindBuffer(GL_ARRAY_BUFFER, mInstanceBuffer);
        for (GLuint k = 0; k < 3; ++k) {
            glEnableVertexAttribArray(5 + k);
            glVertexAttribPointer(5 + k, 4, GL_FLOAT, GL_FALSE, kStride,
                                  (const void*)(uintptr_t)(first * kStride + k * 4 * sizeof(float)));
            glVertexAttribDivisor(5 + k, 1);
        }
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_BUFFER, c.mesh->frameTexture);
        glActiveTexture(GL_TEXTURE0);
        program.Set("uVertexCount", (int)c.mesh->vertexCount);
        for (const MorphBatch& batch : c.mesh->batches) {
            if (batch.material < 0 || batch.material >= (int)c.textures->size()) continue;
            const Texture* texture = (*c.textures)[batch.material];
            if (!texture) continue;   // hidden material (weapon sockets ...)
            glBindTexture(GL_TEXTURE_2D, texture->id);
            glDrawElementsInstanced(GL_TRIANGLES, (GLsizei)batch.indexCount, GL_UNSIGNED_INT,
                                    (const void*)(uintptr_t)(batch.firstIndex * sizeof(uint32_t)), count);
            ++mDrawCalls;
            ++mCharacterDrawCalls;
        }
        first = end;
    }
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::ApplyFrameUniforms(ShaderProgram& p, const Mat4& viewProj, const Mat4& shadowViewProj,
                                  const Vec3& eye, const Lighting& light, bool useShadows, float time,
                                  float ambientScale) {
    p.Use();
    p.Set("uViewProj", viewProj);
    p.Set("uShadowViewProj", shadowViewProj);
    p.Set("uSunDirection", light.sunDirection);
    p.Set("uSunColor", light.sunColor);
    p.Set("uAmbient", light.ambient * ambientScale);
    p.Set("uFogColor", light.fogColor);
    p.Set("uFogDensity", light.fogDensity);
    p.Set("uEye", eye);
    p.Set("uUseShadows", useShadows ? 1.f : 0.f);
    p.Set("uSoftShadows", mRemasterThisFrame ? 1.f : 0.f);
    p.Set("uLodBias", mLodBias);
    p.Set("uTime", time);
    p.Set("uEmissive", 0.f);
    p.Set("uAlphaRef", kOpaqueAlphaRef);
    p.Set("uBlendMode", 0.f);
    p.Set("uWater", 0.f);
    p.Set("uTexture", 0);
    p.Set("uShadowMap", 1);
    p.Set("uExplored", 2);
    p.Set("uExploredScale", mExplorationOn ? mExploredScaleX : 0.f, mExplorationOn ? mExploredScaleZ : 0.f, 0.f, 0.f);
    // milestone G.10: the weather (people do not get wet streets on their clothes: see Draw)
    p.Set("uRainMap", 4);
    p.Set("uRainArea", mRainArea[0], mRainArea[1], mRainMapOn ? mRainArea[2] : 0.f, mRainMapOn ? mRainArea[3] : 0.f);
    p.Set("uRainState", mRainTop, mRainRange, light.wetness, light.rain);
    p.Set("uGroundFog", light.groundFog, light.groundFogHeight, 0.f, 0.f);
    // milestone G.11: the snow lying, falling, and its tracks
    p.Set("uSnow", light.snowCover, light.snow, mTrailsUploaded ? 1.f : 0.f, 0.f);
    p.Set("uTrails", 5);
}

// ---------------------------------------------------------------------------------------- lights

namespace {
constexpr int kMaxLights = 32;   // = kMaxLights in kLitFragment
// a lamp post's light (0x524af0): white, 3.8 m up, 1 / (0.1 + 0.15 d^2) - about 13 m
constexpr float kLampConstant = 0.1f, kLampQuadratic = 0.15f;
}  // namespace

// The original gives each object the 8 lights that reach it most (0x5fbfe0). Reborn lights per pixel: the lights
// whose reach touches the view, the nearest to where the camera looks first.
void Renderer::ChooseLights(const Vec3& target, float viewRadius) {
    struct Candidate {
        PointLight light;
        float distance;
    };
    std::vector<Candidate> candidates;
    auto consider = [&](const PointLight& l) {
        const float d = DistanceXZ(l.position, target);
        if (d - l.Range() < viewRadius) candidates.push_back({l, d});
    };
    PointLight lamp;
    lamp.constant = kLampConstant;
    lamp.quadratic = kLampQuadratic;
    for (const Lamp& l : mLamps)
        if (LampLit(l.lampSwitch, mDarkness)) {
            lamp.position = l.position;
            consider(lamp);
        }
    for (const PointLight& l : lights) consider(l);
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.distance < b.distance; });
    mLightCount = std::min((int)candidates.size(), kMaxLights);
    mLightData.assign((size_t)kMaxLights * 12, 0.f);
    for (int i = 0; i < mLightCount; ++i) {
        const PointLight& l = candidates[i].light;
        float* p = &mLightData[(size_t)i * 4];
        p[0] = l.position.x, p[1] = l.position.y, p[2] = l.position.z;
        float* c = &mLightData[(size_t)(kMaxLights + i) * 4];
        c[0] = l.color.x, c[1] = l.color.y, c[2] = l.color.z;
        float* a = &mLightData[(size_t)(2 * kMaxLights + i) * 4];
        a[0] = l.constant, a[1] = l.linear, a[2] = l.quadratic;
    }
}

void Renderer::ApplyLights(ShaderProgram& program, bool on) {
    program.Set("uLightCount", on ? mLightCount : 0);
    if (!on || mLightCount == 0) return;
    program.SetArray4("uLightPosition", mLightData.data(), mLightCount);
    program.SetArray4("uLightColor", mLightData.data() + kMaxLights * 4, mLightCount);
    program.SetArray4("uLightAttenuation", mLightData.data() + kMaxLights * 8, mLightCount);
}

// ---------------------------------------------------------------------------------------- passes

uint64_t Renderer::StaticShadowKey(bool night) const {
    uint64_t hash = 1469598103934665603ull;
    auto add = [&hash](uint64_t value) { hash = (hash ^ value) * 1099511628211ull; };
    for (BuildingView v : mBuildingViews) add((uint64_t)v + 1);
    add(0xff);
    for (size_t i = 0; i < mRuins.size(); ++i)
        if (mRuins[i]) add(i + 7);
    add(night ? 3 : 5);
    add(mOpenAll ? 11 : 13);
    add((uint64_t)(int64_t)std::lround(mDarkness * 50.f));   // the lamps switch one by one
    return hash;
}

void Renderer::RenderShadowMap(const Mat4& shadowViewProj, bool night) {
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.f, 4.f);
    glActiveTexture(GL_TEXTURE0);
    glViewport(0, 0, kShadowMapSize, kShadowMapSize);

    mShadowProgram.Use();
    mShadowProgram.Set("uViewProj", shadowViewProj);
    mCull = true;
    mCullViewProj = shadowViewProj;
    mCountCharacters = false;
    mShadowProgram.Set("uTexture", 0);
    // milestone G.6: the city's casters are drawn into their own map only when something they depend on changed;
    // that map covers its whole box (not only what falls into the view), so it stays right while the camera moves
    const bool keep = mStaticShadowFramebuffer != 0;
    const uint64_t key = StaticShadowKey(night);
    const bool reuse = keep && mStaticShadowValid && key == mStaticShadowKey &&
                       std::equal(shadowViewProj.m, shadowViewProj.m + 16, mStaticShadowViewProj.m);
    if (!reuse) {
        glBindFramebuffer(GL_FRAMEBUFFER, keep ? mStaticShadowFramebuffer : mShadowFramebuffer);
        glClear(GL_DEPTH_BUFFER_BIT);
        const bool viewCulling = mShadowCulling;
        if (keep) mShadowCulling = false;
        DrawStaticItems(mShadowProgram, BlendMode::Opaque, night, true);
        mShadowCulling = viewCulling;
        if (keep) {
            mStaticShadowValid = true;
            mStaticShadowKey = key;
            mStaticShadowViewProj = shadowViewProj;
        }
        ++mShadowRebuilds;
    }
    if (keep) {   // the kept map, then the moving things on top
        glBindFramebuffer(GL_READ_FRAMEBUFFER, mStaticShadowFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mShadowFramebuffer);
        glBlitFramebuffer(0, 0, kShadowMapSize, kShadowMapSize, 0, 0, kShadowMapSize, kShadowMapSize,
                          GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, mShadowFramebuffer);
    DrawDynamics(mShadowProgram, BlendMode::Opaque, true);

    for (ShaderProgram* program : {&mCharacterShadowProgram, &mCrowdShadowProgram}) {
        if (program == &mCrowdShadowProgram && !mInstancing) continue;
        program->Use();
        program->Set("uViewProj", shadowViewProj);
        program->Set("uTexture", 0);
    }
    DrawCharacters(mCharacterShadowProgram, mCrowdShadowProgram, true);

    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::SetExploration(const std::vector<uint8_t>* cells, int width, int height, float cellSize,
                              unsigned version) {
    mExplorationOn = cells && !cells->empty() && width > 0 && height > 0;
    if (!mExplorationOn || version == mExploredVersion) return;
    mExploredVersion = version;
    mExploredScaleX = 1.f / (width * cellSize);
    mExploredScaleZ = 1.f / (height * cellSize);
    std::vector<uint8_t> rgba((size_t)width * height * 4);
    for (size_t i = 0; i < cells->size() && i * 4 < rgba.size(); ++i)
        rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = rgba[i * 4 + 3] = (*cells)[i];
    if (!mExploredTexture) {
        glGenTextures(1, &mExploredTexture);
        glBindTexture(GL_TEXTURE_2D, mExploredTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);   // soft edges between the cells
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, mExploredTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindTexture(GL_TEXTURE_2D, 0);
}

bool Renderer::InView(const Vec3& centre, float radius) const {
    if (!SphereInView(mCullViewProj, centre, radius)) return false;
    if (!mShadowCulling) return true;
    // the shadow pass: only what can throw its shadow into the camera's view - the sphere swept along the light down
    // to the ground, as one sphere around that stretch
    const float down = std::max(0.15f, -mSunDirection.y);
    const float length = std::max(0.f, centre.y + radius) / down;
    return SphereInView(mViewProj, centre + mSunDirection * (length * 0.5f), radius + length * 0.5f);
}

void Renderer::Draw(const RtsCamera& camera, int width, int height, const RenderSettings& settings,
                    const Lighting& light) {
    if (settings.showHelperLayers != mItemsShowHelpers) BuildItems(settings);
    mOpenAll = settings.openAllBuildings;
    mDrawCalls = 0;
    mCharacterDrawCalls = 0;
    const bool night = light.night;
    mDarkness = light.darkness;
    // smoke takes the light of the day (ambient and half the sun), never brighter than its own colour
    mSpriteLight = Vec3(std::min(1.f, light.ambient.x + light.sunColor.x * 0.5f),
                        std::min(1.f, light.ambient.y + light.sunColor.y * 0.5f),
                        std::min(1.f, light.ambient.z + light.sunColor.z * 0.5f));
    // milestone G.6: the remastered look (falls back to the original's where the driver cannot)
    mRemasterThisFrame = settings.remaster && mPost != nullptr;
    mTextures->SetMipmaps(mRemasterThisFrame);   // milestone G.9: Reborn's mipmaps belong to the remaster
    mTextures->SetAnisotropy(mRemasterThisFrame ? mAnisotropyMax : 1.f);

    // milestone G.10: the rain map, once per level when the weather first needs it
    if ((light.rain > 0 || light.wetness > 0 || light.snowCover > 0) && !mRainMapValid) RenderRainMap();
    mRainMapOn = mRainMapValid && mRainMapTexture;
    UpdateTrails(light, settings.time);   // milestone G.11

    // 1. shadow map, fitted around what the camera looks at
    Mat4 shadowViewProj = Mat4::Identity();
    const bool useShadows = settings.shadows && mShadowFramebuffer;
    mShadowsThisFrame = useShadows;
    if (useShadows) {
        // milestone G.6: the box steps (128 shadow texels at a time, its size in 10 m steps) and the sun follows in
        // 0.25 degree steps, so the city's part of the map can be kept between frames (and shadow edges do not crawl)
        const float radius = std::ceil(std::max(60.f, camera.distance * 2.2f) / 10.f) * 10.f;
        const Vec3 sun = Normalize(light.sunDirection);
        if (Dot(sun, mShadowSun) < 0.99999f) mShadowSun = sun;   // cos(0.25 degrees)
        const Vec3 up = std::fabs(mShadowSun.y) > 0.99f ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
        const Mat4 lightView = Mat4::LookAt(Vec3() - mShadowSun * 300.f, Vec3(), up);
        Vec3 c = lightView.TransformPoint(camera.target);
        const float step = 2.f * radius / kShadowMapSize * 128.f;
        c = Vec3(std::round(c.x / step) * step, std::round(c.y / step) * step, std::round(c.z / step) * step);
        shadowViewProj = Mat4::Ortho(c.x - radius, c.x + radius, c.y - radius, c.y + radius, -c.z - 400.f, -c.z + 400.f) *
                         lightView;
        mViewProj = camera.Projection((float)width / (float)std::max(1, height)) * camera.View();
        mSunDirection = Normalize(light.sunDirection);
        mShadowCulling = true;
        RenderShadowMap(shadowViewProj, night);
        mShadowCulling = false;
        mShadowDrawCalls = mDrawCalls;
    }

    // milestone G.8: the world at the render scale, FSR 1 brings it up to the window
    const int outWidth = width, outHeight = height;
    if (mRemasterThisFrame && mPost->CanUpscale()) {
        float scale = settings.renderScale;
        if (scale <= 0.f) scale = (double)width * height > 2560.0 * 1440.0 * 1.05 ? 0.67f : 1.f;
        scale = std::clamp(scale, 0.33f, 1.f);
        width = std::max(1, (int)std::lround(width * scale));
        height = std::max(1, (int)std::lround(height * scale));
    }
    if (mRemasterThisFrame &&
        !mPost->Begin(width, height, settings.smoothEdges ? PostProcess::kSamples : 1, outWidth, outHeight)) {
        mRemasterThisFrame = false;
        width = outWidth;
        height = outHeight;
    }
    if (!mRemasterThisFrame) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, width, height);
    }
    mSceneWidth = width;
    mSceneHeight = height;
    // textures as sharp as at the window's size (AMD's advice for FSR 1: mip bias log2(render / display))
    mLodBias = mRemasterThisFrame && width < outWidth ? std::log2((float)width / (float)outWidth) : 0.f;
    // the background only shows through gaps between models (and past the edge of the map): a dark shade of the fog,
    // not the light sky blue that looked like holes in the buildings
    glClearColor(light.fogColor.x * 0.3f, light.fogColor.y * 0.3f, light.fogColor.z * 0.3f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);   // the original data mixes winding orders; draw both sides
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, mShadowTexture);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, mExplorationOn ? mExploredTexture : 0);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, mRainMapOn ? mRainMapTexture : 0);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, mTrailsUploaded ? mTrailTexture : 0);
    glActiveTexture(GL_TEXTURE0);

    const Mat4 viewProj = camera.Projection((float)width / (float)std::max(1, height)) * camera.View();
    // the haze is measured from where an orbiting camera of the same zoom would be, so the original's high eye
    // (RtsCamera::fixedHeight) does not fog the picture more
    const Vec3 eye = camera.target + (camera.Eye() - camera.target) * (camera.distance / camera.EyeDistance());

    // 2. opaque (people and models outside the view are left out)
    mCull = true;
    mCullViewProj = viewProj;
    mCountCharacters = true;
    mCharactersDrawn = mCharactersCulled = 0;
    ChooseLights(camera.target, std::max(40.f, camera.EyeDistance() * 1.5f));
    for (ShaderProgram* program : {&mCharacterProgram, &mCrowdProgram}) {
        if (program == &mCrowdProgram && !mInstancing) continue;
        ApplyFrameUniforms(*program, viewProj, shadowViewProj, eye, light, useShadows, settings.time,
                           kCharacterAmbientBoost);
        program->Set("uRainState", mRainTop, mRainRange, 0.f, light.rain);   // the men are not wet streets
        program->Set("uSnow", 0.f, light.snow, 0.f, 0.f);                      // ... nor snowy ones
        ApplyLights(*program, true);
    }
    DrawCharacters(mCharacterProgram, mCrowdProgram, false);
    mCountCharacters = false;

    ApplyFrameUniforms(mWorldProgram, viewProj, shadowViewProj, eye, light, useShadows, settings.time, 1.f);
    ApplyLights(mWorldProgram, true);
    DrawStaticItems(mWorldProgram, BlendMode::Opaque, night, false);
    DrawDynamics(mWorldProgram, BlendMode::Opaque, false);

    // 3. blended: no depth writes so overlapping transparent surfaces do not cut each other
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    mWorldProgram.Set("uAlphaRef", kBlendedAlphaRef);
    mWorldProgram.Set("uBlendMode", 1.f);
    SetBlendState(BlendMode::Alpha);
    DrawWater(mWorldProgram, night);
    DrawStaticItems(mWorldProgram, BlendMode::Alpha, night, false);
    DrawDynamics(mWorldProgram, BlendMode::Alpha, false);

    // 4. additive
    SetBlendState(BlendMode::Additive);
    mWorldProgram.Set("uBlendMode", 2.f);
    DrawStaticItems(mWorldProgram, BlendMode::Additive, night, false);
    DrawDynamics(mWorldProgram, BlendMode::Additive, false);

    DrawSprites(viewProj, camera.Eye());   // tracers and sparks, still additive and without depth writes
    DrawRain(viewProj, camera, light, settings.time);   // milestone G.10

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);

    // the remastered look: occlusion, bloom, onto the window
    if (mRemasterThisFrame) {
        mPost->Finish(camera.Projection((float)width / (float)std::max(1, height)), settings.occlusion, settings.glow);
        width = outWidth;
        height = outHeight;
        glViewport(0, 0, width, height);
    }

    // 5. the HUD's portraits (into their own pictures), then back to the window
    mCull = false;
    mLodBias = 0.f;
    if (!portraits.empty()) {
        RenderPortraits();
        glViewport(0, 0, width, height);
    }
    if (!modelViews.empty()) {   // the weapon shop's models (milestone G.5)
        mLodBias = 0.f;   // the pictures are drawn at their own size
        RenderModelViews();
        glViewport(0, 0, width, height);
    }
}

// ---------------------------------------------------------------------------------------- sprites

void Renderer::DrawSprites(const Mat4& viewProj, const Vec3& eye) {
    if (sprites.empty()) return;
    if (!mSpriteVao) {
        glGenVertexArrays(1, &mSpriteVao);
        glGenBuffers(1, &mSpriteBuffer);
        glBindVertexArray(mSpriteVao);
        glBindBuffer(GL_ARRAY_BUFFER, mSpriteBuffer);
        constexpr GLsizei stride = 9 * sizeof(float);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, (void*)(5 * sizeof(float)));
    }
    mSpriteProgram.Use();
    mSpriteProgram.Set("uViewProj", viewProj);
    mSpriteProgram.Set("uTexture", 0);
    glBindVertexArray(mSpriteVao);
    glBindBuffer(GL_ARRAY_BUFFER, mSpriteBuffer);
    glActiveTexture(GL_TEXTURE0);
    // milestone G.9: the blended ones (smoke) first, farthest first, lit by the day; then the additive ones. One draw
    // per run of the same texture.
    std::vector<const SpriteDraw*> order;
    order.reserve(sprites.size());
    for (const SpriteDraw& s : sprites)
        if (s.blended) order.push_back(&s);
    std::sort(order.begin(), order.end(), [&](const SpriteDraw* a, const SpriteDraw* b) {
        const Vec3 da = (a->from + a->to) * 0.5f - eye, db = (b->from + b->to) * 0.5f - eye;
        return Dot(da, da) > Dot(db, db);
    });
    const size_t blendedCount = order.size();
    for (const SpriteDraw& s : sprites)
        if (!s.blended) order.push_back(&s);
    std::vector<float> v;
    auto flush = [&](const std::string& texture) {
        if (v.empty()) return;
        const Texture* t = mTextures->Get(texture);
        glBindTexture(GL_TEXTURE_2D, t ? t->id : 0);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(v.size() * sizeof(float)), v.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(v.size() / 9));
        ++mDrawCalls;
        v.clear();
    };
    std::string current;
    if (blendedCount > 0) SetBlendState(BlendMode::Alpha);
    for (size_t index = 0; index < order.size(); ++index) {
        const SpriteDraw& s = *order[index];
        if (index == blendedCount && blendedCount > 0) {   // from here on additive
            flush(current);
            current.clear();
            SetBlendState(BlendMode::Additive);
        }
        if (s.texture != current) {
            flush(current);
            current = s.texture;
        }
        const Vec3 color = s.blended ? Vec3(s.color.x * mSpriteLight.x, s.color.y * mSpriteLight.y, s.color.z * mSpriteLight.z)
                                     : s.color;
        Vec3 axis = s.to - s.from;
        Vec3 side;
        const Vec3 mid = (s.from + s.to) * 0.5f;
        Vec3 view = eye - mid;
        if (Length(axis) < 1e-4f) {   // a square facing the camera
            const Vec3 forward = Normalize(view);
            side = Normalize(Cross(forward, std::fabs(forward.y) > 0.95f ? Vec3(1, 0, 0) : Vec3(0, 1, 0))) * (s.width * 0.5f);
            axis = Normalize(Cross(side, forward)) * (s.width * 0.5f);
        } else {                      // a beam turned towards the camera
            side = Normalize(Cross(axis, view)) * (s.width * 0.5f);
            axis = axis * 0.5f;
        }
        const Vec3 c[4] = {mid - axis - side, mid - axis + side, mid + axis + side, mid + axis - side};
        const float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        for (int i : {0, 1, 2, 0, 2, 3}) {
            v.insert(v.end(), {c[i].x, c[i].y, c[i].z, uv[i][0], uv[i][1], color.x, color.y, color.z, s.alpha});
        }
    }
    flush(current);
    sprites.clear();
}

// ---------------------------------------------------------------------------------------- rain (milestone G.10)

void Renderer::RenderRainMap() {
    mRainMapValid = true;
    if (mSceneLo.x > mSceneHi.x) return;
    if (!mRainMapFramebuffer) {
        glGenTextures(1, &mRainMapTexture);
        glBindTexture(GL_TEXTURE_2D, mRainMapTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kRainMapSize, kRainMapSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);   // read as heights, not compared
        glGenFramebuffers(1, &mRainMapFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, mRainMapFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, mRainMapTexture, 0);
        const GLenum noColor = GL_NONE;
        glDrawBuffers(1, &noColor);
        const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        if (!complete) {
            LogWarn("rain map framebuffer incomplete; rain falls everywhere");
            glDeleteFramebuffers(1, &mRainMapFramebuffer);
            glDeleteTextures(1, &mRainMapTexture);
            mRainMapFramebuffer = mRainMapTexture = 0;
            return;
        }
    }
    // straight down: x across, z up the picture, height into the depth (the highest surface is the nearest)
    const float cx = (mSceneLo.x + mSceneHi.x) * 0.5f, cz = (mSceneLo.z + mSceneHi.z) * 0.5f;
    const float hx = std::max(1.f, (mSceneHi.x - mSceneLo.x) * 0.5f), hz = std::max(1.f, (mSceneHi.z - mSceneLo.z) * 0.5f);
    mRainTop = mSceneHi.y + 1.f;
    mRainRange = std::max(1.f, mRainTop - mSceneLo.y + 1.f);
    Mat4 viewProj = Mat4::Identity();
    float* m = viewProj.m;   // column-major
    m[0] = 1.f / hx;
    m[12] = -cx / hx;
    m[5] = 0.f;
    m[9] = 1.f / hz;
    m[13] = -cz / hz;
    m[6] = -2.f / mRainRange;
    m[10] = 0.f;
    m[14] = 2.f * mRainTop / mRainRange - 1.f;
    mRainArea[0] = cx;
    mRainArea[1] = cz;
    mRainArea[2] = 1.f / hx;
    mRainArea[3] = 1.f / hz;

    glBindFramebuffer(GL_FRAMEBUFFER, mRainMapFramebuffer);
    glViewport(0, 0, kRainMapSize, kRainMapSize);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glActiveTexture(GL_TEXTURE0);
    // every building closed, as the roofs really are (a cut-away is only how it is shown)
    std::vector<BuildingView> views;
    views.swap(mBuildingViews);
    const bool openAll = mOpenAll, cull = mCull;
    mOpenAll = false;
    mCull = false;
    mShadowProgram.Use();
    mShadowProgram.Set("uViewProj", viewProj);
    mShadowProgram.Set("uTexture", 0);
    const size_t calls = mDrawCalls;
    DrawStaticItems(mShadowProgram, BlendMode::Opaque, false, true);
    LogInfo("rain map: %.0f x %.0f m, heights %.1f .. %.1f m, %zu draws", hx * 2, hz * 2, mSceneLo.y, mSceneHi.y,
            mDrawCalls - calls);
    mDrawCalls = calls;
    mBuildingViews.swap(views);
    mOpenAll = openAll;
    mCull = cull;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::DrawRain(const Mat4& viewProj, const RtsCamera& camera, const Lighting& light, float time) {
    if (!mRainReady || (light.rain <= 0.01f && light.snow <= 0.01f)) return;
    const float half = std::clamp(camera.EyeDistance() * 0.6f, 20.f, 60.f);
    const float area = (half / 40.f) * (half / 40.f);
    const int streaks = std::min(24000, (int)(light.rain * 14000.f * area));
    const int splashes = std::min(5000, (int)(light.rain * 2600.f * area));
    mRainProgram.Use();
    mRainProgram.Set("uViewProj", viewProj);
    mRainProgram.Set("uEye", camera.Eye());
    mRainProgram.Set("uCentre", camera.target);
    mRainProgram.Set("uBox", half, 30.f, 9.f, 0.9f);
    mRainProgram.Set("uWind", light.wind);
    mRainProgram.Set("uTime", time);
    mRainProgram.Set("uRainMap", 4);
    mRainProgram.Set("uRainArea", mRainArea[0], mRainArea[1], mRainMapOn ? mRainArea[2] : 0.f, mRainMapOn ? mRainArea[3] : 0.f);
    mRainProgram.Set("uRainState", mRainTop, mRainRange, light.wetness, light.rain);
    mRainProgram.Set("uExplored", 2);
    mRainProgram.Set("uExploredScale", mExplorationOn ? mExploredScaleX : 0.f, mExplorationOn ? mExploredScaleZ : 0.f, 0.f, 0.f);
    // the drops take the light of the day (and a little of the lamps' glow at night)
    const Vec3 c = mSpriteLight * 0.85f + Vec3(0.08f, 0.08f, 0.1f);
    glBindVertexArray(mRainVao);
    SetBlendState(BlendMode::Alpha);
    if (light.snow > 0.01f) {   // milestone G.11: flakes, slow and swaying
        const int flakes = std::min(20000, (int)(light.snow * 11000.f * area));
        const Vec3 white = mSpriteLight * 1.05f + Vec3(0.12f, 0.12f, 0.13f);
        mRainProgram.Set("uBox", half, 25.f, 1.1f, 0.07f);
        mRainProgram.Set("uMode", 2);
        mRainProgram.Set("uColor", white.x, white.y, white.z, 0.8f);
        glDrawArrays(GL_TRIANGLES, 0, flakes * 6);
        ++mDrawCalls;
    }
    if (light.rain <= 0.01f) {
        glBindVertexArray(0);
        return;
    }
    mRainProgram.Set("uBox", half, 30.f, 9.f, 0.9f);
    mRainProgram.Set("uMode", 0);
    mRainProgram.Set("uColor", c.x, c.y, c.z, 0.28f + 0.14f * light.rain);
    glDrawArrays(GL_TRIANGLES, 0, streaks * 6);
    mRainProgram.Set("uMode", 1);
    mRainProgram.Set("uColor", c.x, c.y, c.z, 0.35f);
    glDrawArrays(GL_TRIANGLES, 0, splashes * 6);
    mDrawCalls += 2;
    glBindVertexArray(0);
}

// ---------------------------------------------------------------------------------------- snow tracks

bool Renderer::TrailTexel(const Vec3& p, float& u, float& v) const {
    if (!mTrailsWanted || mRainArea[2] <= 0) return false;
    u = ((p.x - mRainArea[0]) * mRainArea[2] * 0.5f + 0.5f) * kTrailSize;
    v = ((p.z - mRainArea[1]) * mRainArea[3] * 0.5f + 0.5f) * kTrailSize;
    return u >= 0 && v >= 0 && u < kTrailSize && v < kTrailSize;
}

void Renderer::StampTrail(const Vec3& at, const Vec3& direction, float halfLength, float halfWidth, uint8_t depth) {
    float u, v;
    if (!TrailTexel(at, u, v) || mTrails.empty()) return;
    const float perMetre = kTrailSize * mRainArea[2] * 0.5f;   // texels per metre (x and z alike: square texels)
    const float a = std::max(0.6f, halfLength * perMetre), b = std::max(0.5f, halfWidth * perMetre);
    const float dx = direction.x, dz = direction.z;
    const int r = (int)std::ceil(a) + 1;
    const int x0 = std::max(0, (int)u - r), x1 = std::min(kTrailSize - 1, (int)u + r);
    const int y0 = std::max(0, (int)v - r), y1 = std::min(kTrailSize - 1, (int)v + r);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float px = x + 0.5f - u, py = y + 0.5f - v;
            const float along = px * dx + py * dz, across = -px * dz + py * dx;
            const float e = (along * along) / (a * a) + (across * across) / (b * b);
            if (e > 1.f) continue;
            uint8_t& t = mTrails[(size_t)y * kTrailSize + x];
            t = std::max(t, (uint8_t)(depth * std::min(1.f, 1.6f * (1.f - e))));
        }
    mTrailDirty[0] = std::min(mTrailDirty[0], x0);
    mTrailDirty[1] = std::min(mTrailDirty[1], y0);
    mTrailDirty[2] = std::max(mTrailDirty[2], x1);
    mTrailDirty[3] = std::max(mTrailDirty[3], y1);
}

void Renderer::StampTrailLine(const Vec3& from, const Vec3& to, float halfWidth, uint8_t depth) {
    Vec3 d = to - from;
    d.y = 0;
    const float length = Length(d);
    if (length < 1e-3f) return;
    d = d * (1.f / length);
    const float step = std::max(0.05f, 0.5f / (kTrailSize * std::max(1e-6f, mRainArea[2]) * 0.5f));   // half a texel
    for (float t = 0; t <= length; t += step) StampTrail(from + d * t, d, halfWidth, halfWidth, depth);
}

void Renderer::UpdateTrails(const Lighting& light, float time) {
    mTrailsWanted = light.snowCover > 0.05f && mRainMapOn;
    if (!mTrailsWanted) return;
    if (mTrails.empty()) {
        mTrails.assign((size_t)kTrailSize * kTrailSize, 0);
        glGenTextures(1, &mTrailTexture);
        glBindTexture(GL_TEXTURE_2D, mTrailTexture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kTrailSize, kTrailSize, 0, GL_RED, GL_UNSIGNED_BYTE, mTrails.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        mTrailFadeAt = time + 1.f;
        mTrailsUploaded = true;
    }
    // new snow fills the tracks: once a second, faster the harder it snows (heavy snow: gone in about 12 s); without
    // snow they stay a long while (about 8 minutes)
    bool all = false;
    if (time >= mTrailFadeAt) {
        const int fade = light.snow > 0.05f ? (int)(4.f + 18.f * light.snow) : (std::fmod(time, 2.f) < 1.f ? 1 : 0);
        mTrailFadeAt = time + 1.f;
        if (fade > 0) {
            for (uint8_t& t : mTrails) t = (uint8_t)std::max(0, (int)t - fade);
            all = true;
        }
    }
    glBindTexture(GL_TEXTURE_2D, mTrailTexture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (all) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kTrailSize, kTrailSize, GL_RED, GL_UNSIGNED_BYTE, mTrails.data());
    } else if (mTrailDirty[2] >= mTrailDirty[0]) {
        const int x0 = mTrailDirty[0], y0 = mTrailDirty[1], w = mTrailDirty[2] - x0 + 1, h = mTrailDirty[3] - y0 + 1;
        glPixelStorei(GL_UNPACK_ROW_LENGTH, kTrailSize);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x0, y0, w, h, GL_RED, GL_UNSIGNED_BYTE, mTrails.data() + (size_t)y0 * kTrailSize + x0);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    mTrailDirty[0] = mTrailDirty[1] = kTrailSize;
    mTrailDirty[2] = mTrailDirty[3] = -1;
}

// ---------------------------------------------------------------------------------------- portraits

GLuint Renderer::PortraitTexture(int key) const {
    auto it = mPortraitTextures.find(key);
    return it != mPortraitTextures.end() ? it->second : 0;
}

// The original renders the selected man live into the HUD's portrait frame ("character render window"): its
// camera sits at the animation's crwcampos (character.ini), in front of the head. Reborn does the same with a
// fixed studio light, into one texture per man.
void Renderer::PreparePictureTarget() {
    if (!mPortraitFramebuffer) {
        glGenFramebuffers(1, &mPortraitFramebuffer);
        glGenTextures(1, &mPortraitDepth);   // a depth texture (the loader has no renderbuffer functions)
        glBindTexture(GL_TEXTURE_2D, mPortraitDepth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kPortraitSize, kPortraitSize, 0, GL_DEPTH_COMPONENT,
                     GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
}

namespace {
GLuint PictureTexture(std::map<int, GLuint>& textures, int key, int size) {
    GLuint& texture = textures[key];
    if (!texture) {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    return texture;
}
}  // namespace

// Milestone G.5: the weapon shop's models, each framed by its bounds in its own picture, lit from above front.
void Renderer::RenderModelViews() {
    PreparePictureTarget();
    Lighting studio;
    studio.sunDirection = Normalize(Vec3(-0.3f, -0.6f, -0.75f));
    studio.sunColor = Vec3(0.85f, 0.83f, 0.78f);
    studio.ambient = Vec3(0.55f, 0.56f, 0.6f);
    studio.fogDensity = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, mPortraitFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, mPortraitDepth, 0);
    glViewport(0, 0, kPortraitSize, kPortraitSize);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0);
    constexpr float kFov = 0.5f;
    for (const ModelViewDraw& v : modelViews) {
        if (!v.model) continue;
        const GLuint texture = PictureTexture(mModelViewTextures, v.key, kPortraitSize);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        const GLenum color = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &color);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const Vec3 lo(v.model->boundsMin[0], v.model->boundsMin[1], v.model->boundsMin[2]);
        const Vec3 hi(v.model->boundsMax[0], v.model->boundsMax[1], v.model->boundsMax[2]);
        const Vec3 centre = (lo + hi) * 0.5f;
        const float radius = std::max(0.01f, Length(hi - lo) * 0.5f);
        const float distance = radius / std::sin(kFov * 0.5f) * 1.02f;   // the whole model in any turn
        const Vec3 eye(0, 0, distance);
        const Mat4 viewProj = Mat4::Perspective(kFov, 1.f, distance * 0.05f, distance * 3.f) *
                              Mat4::LookAt(eye, Vec3(), Vec3(0, 1, 0));
        // tip: a rotation about X (the picture's horizontal axis); turn about the model's own up axis
        Mat4 tip = Mat4::Identity();
        const float c = std::cos(v.pitch), s = std::sin(v.pitch);
        tip.m[5] = c, tip.m[6] = s, tip.m[9] = -s, tip.m[10] = c;
        const Mat4 world = tip * Mat4::RotateY(v.yaw) * Mat4::Translate(Vec3() - centre);
        ApplyFrameUniforms(mWorldProgram, viewProj, Mat4::Identity(), eye, studio, false, 0, 1.f);
        ApplyLights(mWorldProgram, false);
        mWorldProgram.Set("uExploredScale", 0.f, 0.f, 0.f, 0.f);
        mWorldProgram.Set("uModel", world);
        glBindVertexArray(v.model->vao);
        for (const GpuLayer& layer : v.model->layers) {
            if (IsHelperLayer(layer.name)) continue;
            for (const DrawBatch& batch : layer.batches) {
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                mWorldProgram.Set("uColor", batch.color[0], batch.color[1], batch.color[2], 1.f);
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
        }
        glBindVertexArray(0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::RenderPortraits() {
    PreparePictureTarget();
    Lighting studio;
    studio.sunDirection = Normalize(Vec3(0.35f, -0.45f, 0.82f));   // onto his face (models face -Z), from above left
    studio.sunColor = Vec3(0.9f, 0.88f, 0.82f);
    studio.ambient = Vec3(0.62f, 0.64f, 0.7f);
    studio.fogDensity = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, mPortraitFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, mPortraitDepth, 0);
    glViewport(0, 0, kPortraitSize, kPortraitSize);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0);
    std::vector<CharacterDraw> one(1);
    const float outsideShade = mOutsideShade;
    mOutsideShade = 1.f;   // portraits are never darkened
    for (const PortraitDraw& p : portraits) {
        const GLuint texture = PictureTexture(mPortraitTextures, p.key, kPortraitSize);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        const GLenum color = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &color);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const Mat4 viewProj = Mat4::Perspective(p.fovY, 1.f, 0.05f, 20.f) * Mat4::LookAt(p.eye, p.target, Vec3(0, 1, 0));
        ApplyFrameUniforms(mCharacterProgram, viewProj, Mat4::Identity(), p.eye, studio, false, 0, 1.f);
        ApplyLights(mCharacterProgram, false);   // the portrait studio has only its own light
        mCharacterProgram.Set("uExploredScale", 0.f, 0.f, 0.f, 0.f);   // portraits stand at the origin: no fog of war
        one[0] = p.character;
        one[0].position = Vec3();
        one[0].yaw = 0;
        DrawCharacterList(mCharacterProgram, one, false);
    }
    mOutsideShade = outsideShade;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

}  // namespace reborn

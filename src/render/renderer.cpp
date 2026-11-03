// render/renderer.cpp - see renderer.h
#include "render/renderer.h"

#include "core/log.h"
#include "core/strings.h"
#include "formats/mmo_model.h"
#include "render/shader_sources.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace reborn {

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
    if (mShadowFramebuffer) glDeleteFramebuffers(1, &mShadowFramebuffer);
    if (mShadowTexture) glDeleteTextures(1, &mShadowTexture);
    if (mPortraitFramebuffer) glDeleteFramebuffers(1, &mPortraitFramebuffer);
    if (mPortraitDepth) glDeleteTextures(1, &mPortraitDepth);
    for (auto& entry : mPortraitTextures) glDeleteTextures(1, &entry.second);
}

bool Renderer::Init() {
    mTextures = std::make_unique<TextureCache>();
    mModels = std::make_unique<ModelCache>(*mTextures);

    bool ok = mWorldProgram.Build("world", shaders::kWorldVertex, shaders::kLitFragment);
    ok &= mCharacterProgram.Build("character", shaders::kCharacterVertex, shaders::kLitFragment);
    ok &= mShadowProgram.Build("shadow", shaders::kShadowVertex, shaders::kShadowFragment);
    ok &= mCharacterShadowProgram.Build("character shadow", shaders::kCharacterShadowVertex, shaders::kShadowFragment);
    ok &= mSpriteProgram.Build("sprite", shaders::kSpriteVertex, shaders::kSpriteFragment);
    if (!ok) return false;

    // depth texture the sun renders into; compared in the shader (sampler2DShadow)
    glGenTextures(1, &mShadowTexture);
    glBindTexture(GL_TEXTURE_2D, mShadowTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowMapSize, kShadowMapSize, 0, GL_DEPTH_COMPONENT,
                 GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

    glGenFramebuffers(1, &mShadowFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, mShadowFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, mShadowTexture, 0);
    const GLenum noColor = GL_NONE;
    glDrawBuffers(1, &noColor);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete) {
        LogWarn("shadow framebuffer incomplete; shadows disabled");
        mShadowFramebuffer = 0;
    }
    return true;
}

void Renderer::SetStaticScene(const std::vector<StaticObject>& objects) {
    mScene = objects;
    mBuildingViews.clear();
    BuildItems(RenderSettings{});
}

void Renderer::BuildItems(const RenderSettings& settings) {
    mItems.clear();
    mBuildingHasLid.clear();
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
        for (const SelectedLayer& selected : SelectLayers(*model, object, settings.showHelperLayers)) {
            Item& item = parts[(int)selected.part];
            (IsWaterLayer(selected.layer->name) ? item.waterLayers : item.layers).push_back(selected.layer);
        }
        if (object.buildingId >= 0 && !parts[(int)Part::Ceiling].layers.empty()) {
            if ((int)mBuildingHasLid.size() <= object.buildingId) mBuildingHasLid.resize(object.buildingId + 1, false);
            mBuildingHasLid[object.buildingId] = true;
        }
        for (Item& item : parts)
            if (!item.layers.empty() || !item.waterLayers.empty()) mItems.push_back(std::move(item));

        // the light a shop throws onto the pavement at night: additive, its material colour set to 0x1e5a5a5a
        // (gangland.exe 0x521016: 35 % grey at 12 % alpha) - a faint glow, not the texture's full white
        if (object.buildingId >= 0)
            if (const GpuLayer* light = model->Layer("lightfromshop")) {
                Item glow = base;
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

float Renderer::ShadeOf(int building) const {
    if (mOutsideShade >= 1.f) return 1.f;
    return std::find(mFocusBuildings.begin(), mFocusBuildings.end(), building) != mFocusBuildings.end() ? 1.f : mOutsideShade;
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
        if ((item.blend != blend && !glassOnly) || !IsVisible(item.visibility, night) || !PartVisible(item)) continue;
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
        if (item.waterLayers.empty() || !IsVisible(item.visibility, night) || !PartVisible(item)) continue;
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
            {0, bufferA, frameA, 0}, {1, bufferA, frameA, 12},
            {3, anim.frameBuffer, frameB, 0}, {4, anim.frameBuffer, frameB, 12}};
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
        }
    }
    glBindVertexArray(0);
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
    p.Set("uTime", time);
    p.Set("uEmissive", 0.f);
    p.Set("uAlphaRef", kOpaqueAlphaRef);
    p.Set("uBlendMode", 0.f);
    p.Set("uWater", 0.f);
    p.Set("uTexture", 0);
    p.Set("uShadowMap", 1);
    p.Set("uExplored", 2);
    p.Set("uExploredScale", mExplorationOn ? mExploredScaleX : 0.f, mExplorationOn ? mExploredScaleZ : 0.f, 0.f, 0.f);
}

// ---------------------------------------------------------------------------------------- passes

void Renderer::RenderShadowMap(const Mat4& shadowViewProj, bool night) {
    glBindFramebuffer(GL_FRAMEBUFFER, mShadowFramebuffer);
    glViewport(0, 0, kShadowMapSize, kShadowMapSize);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.f, 4.f);
    glActiveTexture(GL_TEXTURE0);

    mShadowProgram.Use();
    mShadowProgram.Set("uViewProj", shadowViewProj);
    mShadowProgram.Set("uTexture", 0);
    DrawStaticItems(mShadowProgram, BlendMode::Opaque, night, true);
    DrawDynamics(mShadowProgram, BlendMode::Opaque, true);

    mCharacterShadowProgram.Use();
    mCharacterShadowProgram.Set("uViewProj", shadowViewProj);
    mCharacterShadowProgram.Set("uTexture", 0);
    DrawCharacters(mCharacterShadowProgram, true);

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

void Renderer::Draw(const RtsCamera& camera, int width, int height, const RenderSettings& settings,
                    const Lighting& light) {
    if (settings.showHelperLayers != mItemsShowHelpers) BuildItems(settings);
    mOpenAll = settings.openAllBuildings;
    mDrawCalls = 0;
    const bool night = light.night;

    // 1. shadow map, fitted around what the camera looks at
    Mat4 shadowViewProj = Mat4::Identity();
    const bool useShadows = settings.shadows && mShadowFramebuffer;
    mShadowsThisFrame = useShadows;
    if (useShadows) {
        const float radius = std::max(60.f, camera.distance * 2.2f);
        const Vec3 centre = camera.target;
        const Vec3 up = std::fabs(light.sunDirection.y) > 0.99f ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
        const Mat4 lightView = Mat4::LookAt(centre - light.sunDirection * 300.f, centre, up);
        shadowViewProj = Mat4::Ortho(-radius, radius, -radius, radius, 1.f, 700.f) * lightView;
        RenderShadowMap(shadowViewProj, night);
    }

    glViewport(0, 0, width, height);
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
    glActiveTexture(GL_TEXTURE0);

    const Mat4 viewProj = camera.Projection((float)width / (float)std::max(1, height)) * camera.View();
    // the haze is measured from where an orbiting camera of the same zoom would be, so the original's high eye
    // (RtsCamera::fixedHeight) does not fog the picture more
    const Vec3 eye = camera.target + (camera.Eye() - camera.target) * (camera.distance / camera.EyeDistance());

    // 2. opaque
    ApplyFrameUniforms(mCharacterProgram, viewProj, shadowViewProj, eye, light, useShadows, settings.time,
                       kCharacterAmbientBoost);
    DrawCharacters(mCharacterProgram, false);

    ApplyFrameUniforms(mWorldProgram, viewProj, shadowViewProj, eye, light, useShadows, settings.time, 1.f);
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

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);

    // 5. the HUD's portraits (into their own pictures), then back to the window
    if (!portraits.empty()) {
        RenderPortraits();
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
    // one draw per texture, in the order they come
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
    for (const SpriteDraw& s : sprites) {
        if (s.texture != current) {
            flush(current);
            current = s.texture;
        }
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
            v.insert(v.end(), {c[i].x, c[i].y, c[i].z, uv[i][0], uv[i][1], s.color.x, s.color.y, s.color.z, s.alpha});
        }
    }
    flush(current);
    sprites.clear();
}

// ---------------------------------------------------------------------------------------- portraits

GLuint Renderer::PortraitTexture(int key) const {
    auto it = mPortraitTextures.find(key);
    return it != mPortraitTextures.end() ? it->second : 0;
}

// The original renders the selected man live into the HUD's portrait frame ("character render window"): its
// camera sits at the animation's crwcampos (character.ini), in front of the head. Reborn does the same with a
// fixed studio light, into one texture per man.
void Renderer::RenderPortraits() {
    if (!mPortraitFramebuffer) {
        glGenFramebuffers(1, &mPortraitFramebuffer);
        glGenTextures(1, &mPortraitDepth);   // a depth texture (the loader has no renderbuffer functions)
        glBindTexture(GL_TEXTURE_2D, mPortraitDepth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kPortraitSize, kPortraitSize, 0, GL_DEPTH_COMPONENT,
                     GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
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
        GLuint& texture = mPortraitTextures[p.key];
        if (!texture) {
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kPortraitSize, kPortraitSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        const GLenum color = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &color);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const Mat4 viewProj = Mat4::Perspective(p.fovY, 1.f, 0.05f, 20.f) * Mat4::LookAt(p.eye, p.target, Vec3(0, 1, 0));
        ApplyFrameUniforms(mCharacterProgram, viewProj, Mat4::Identity(), p.eye, studio, false, 0, 1.f);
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

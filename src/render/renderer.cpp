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
constexpr float kInteriorLight = 0.35f;       // open buildings: the room is lit from inside

/// "wall7" -> true, *number = 7
bool IsWallVariant(const std::string& layerName, int* number) {
    if (layerName.size() < 5 || !StartsWith(layerName, "wall")) return false;
    for (size_t i = 4; i < layerName.size(); ++i)
        if (!std::isdigit((unsigned char)layerName[i])) return false;
    *number = std::atoi(layerName.c_str() + 4);
    return true;
}

bool IsWaterLayer(const std::string& layerName) { return StartsWith(layerName, "water"); }

/// Picks the layers of a static object that should be drawn.
///   * explicit layer list (building tops, window drapes): exactly those
///   * otherwise all layers, except
///       - facades: only the requested "wall<N>" (or the lowest N if that one does not exist)
///       - helper layers (collision, path ...) unless showHelpers
///       - the open door and shop light, which the original shows only during gameplay events
///       - "inside"/"ceiling" (interior boxes) unless showInteriors
///   * an open building shows its interior and open door, but no ceiling, closed door or outer floor
std::vector<const GpuLayer*> SelectLayers(const GpuModel& model, const StaticObject& object,
                                          const RenderSettings& settings, bool open) {
    std::vector<const GpuLayer*> result;
    if (!object.layers.empty()) {
        for (const std::string& name : object.layers)
            if (const GpuLayer* layer = model.Layer(name)) result.push_back(layer);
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
            if (number == wall) result.push_back(&layer);
            continue;
        }
        if (open) {
            // "ground" lies in the same plane as the interior floor (they would z-fight)
            if (name == "ceiling" || name == "door closed" || name == "lightfromshop" || name == "ground") continue;
            if (name == "door open" || name == "inside") {
                result.push_back(&layer);
                continue;
            }
        }
        if (!settings.showHelperLayers && IsHelperLayer(name)) continue;
        if (name == "door open" || name == "lightfromshop") continue;
        if (!settings.showInteriors && (name == "inside" || name == "ceiling")) continue;
        result.push_back(&layer);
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
}

bool Renderer::Init() {
    mTextures = std::make_unique<TextureCache>();
    mModels = std::make_unique<ModelCache>(*mTextures);

    bool ok = mWorldProgram.Build("world", shaders::kWorldVertex, shaders::kLitFragment);
    ok &= mCharacterProgram.Build("character", shaders::kCharacterVertex, shaders::kLitFragment);
    ok &= mShadowProgram.Build("shadow", shaders::kShadowVertex, shaders::kShadowFragment);
    ok &= mCharacterShadowProgram.Build("character shadow", shaders::kCharacterShadowVertex, shaders::kShadowFragment);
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
    mOpenBuildings.clear();
    BuildItems(RenderSettings{});
}

void Renderer::SetOpenBuildings(const std::vector<int>& buildingIds) {
    mOpenBuildings = buildingIds;
    RenderSettings settings;
    settings.showInteriors = mItemsShowInteriors;
    settings.showHelperLayers = mItemsShowHelpers;
    BuildItems(settings);
}

void Renderer::BuildItems(const RenderSettings& settings) {
    mItems.clear();
    mItemsShowInteriors = settings.showInteriors;
    mItemsShowHelpers = settings.showHelperLayers;

    for (const StaticObject& object : mScene) {
        const bool open = object.buildingId >= 0 &&
                          std::find(mOpenBuildings.begin(), mOpenBuildings.end(), object.buildingId) != mOpenBuildings.end();
        if (open && object.generatedTop) continue;   // upper floors and roof are lifted off
        const GpuModel* model = mModels->Get(object.model);
        if (!model) continue;
        Item item;
        item.model = model;
        item.world = object.world;
        item.blend = object.blend;
        item.visibility = object.visibility;
        Item interior = item;   // an open building's interior is drawn as its own, self-lit item
        interior.emissive = kInteriorLight;
        for (const GpuLayer* layer : SelectLayers(*model, object, settings, open)) {
            if (open && layer->name == "inside") interior.layers.push_back(layer);
            else (IsWaterLayer(layer->name) ? item.waterLayers : item.layers).push_back(layer);
        }
        if (!item.layers.empty() || !item.waterLayers.empty()) mItems.push_back(std::move(item));
        if (!interior.layers.empty()) mItems.push_back(std::move(interior));
    }
    LogInfo("Renderer: %zu objects, %zu models, %zu textures", mItems.size(), mModels->Count(), mTextures->Count());
}

// ---------------------------------------------------------------------------------------- drawing helpers

void Renderer::DrawStaticItems(ShaderProgram& program, BlendMode blend, bool night, bool shadowPass) {
    for (const Item& item : mItems) {
        if (item.blend != blend || !IsVisible(item.visibility, night)) continue;
        program.Set("uModel", item.world);
        if (!shadowPass) {
            const bool litWindow = item.visibility == Visibility::NightOnly && blend == BlendMode::Opaque;
            program.Set("uEmissive", litWindow ? kLitWindowGlow : item.emissive);
        }
        glBindVertexArray(item.model->vao);
        for (const GpuLayer* layer : item.layers)
            for (const DrawBatch& batch : layer->batches) {
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                if (!shadowPass) program.Set("uColor", batch.color[0], batch.color[1], batch.color[2], 1.f);
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
    }
}

void Renderer::DrawWater(ShaderProgram& program, bool night) {
    program.Set("uEmissive", 0.f);
    for (const Item& item : mItems) {
        if (item.waterLayers.empty() || !IsVisible(item.visibility, night)) continue;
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
        glBindVertexArray(d.model->vao);
        for (const GpuLayer* layer : d.layers)
            for (const DrawBatch& batch : layer->batches) {
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                if (!shadowPass)
                    program.Set("uColor", batch.color[0] * d.tint.x, batch.color[1] * d.tint.y,
                                batch.color[2] * d.tint.z, 1.f);
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
    }
    glBindVertexArray(0);
}

void Renderer::DrawCharacters(ShaderProgram& program, bool shadowPass) {
    for (const CharacterDraw& c : characters) {
        if (!c.mesh || !c.animation || !c.textures || !c.animation->frameBuffer || c.animation->keyTimes.empty())
            continue;
        const MorphAnimation& anim = *c.animation;
        const MorphSample sample = SampleMorph(anim, c.animTime);
        const size_t frameA = sample.frameA, frameB = sample.frameB;

        program.Set("uModel", Mat4::Translate(c.position) * Mat4::RotateY(c.yaw));
        program.Set("uLerp", sample.lerp);
        if (!shadowPass) program.Set("uEmissive", c.highlight);

        // point attributes 0/1 at frame A and 3/4 at frame B inside the animation buffer
        glBindVertexArray(c.mesh->vao);
        const GLsizei stride = 6 * sizeof(float);
        const size_t frameBytes = c.mesh->vertexCount * stride;
        glBindBuffer(GL_ARRAY_BUFFER, anim.frameBuffer);
        const struct { GLuint location; size_t frame; size_t offset; } streams[] = {
            {0, frameA, 0}, {1, frameA, 12}, {3, frameB, 0}, {4, frameB, 12}};
        for (const auto& s : streams) {
            glEnableVertexAttribArray(s.location);
            glVertexAttribPointer(s.location, 3, GL_FLOAT, GL_FALSE, stride,
                                  (const void*)(uintptr_t)(s.frame * frameBytes + s.offset));
        }

        for (const MorphBatch& batch : c.mesh->batches) {
            if (batch.material < 0 || batch.material >= (int)c.textures->size()) continue;
            const Texture* texture = (*c.textures)[batch.material];
            if (!texture) continue;   // hidden material (weapon sockets ...)
            glBindTexture(GL_TEXTURE_2D, texture->id);
            if (!shadowPass) program.Set("uColor", c.tint.x, c.tint.y, c.tint.z, 1.f);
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

void Renderer::Draw(const RtsCamera& camera, int width, int height, const RenderSettings& settings,
                    const Lighting& light) {
    if (settings.showInteriors != mItemsShowInteriors || settings.showHelperLayers != mItemsShowHelpers)
        BuildItems(settings);
    mDrawCalls = 0;
    const bool night = light.night;

    // 1. shadow map, fitted around what the camera looks at
    Mat4 shadowViewProj = Mat4::Identity();
    const bool useShadows = settings.shadows && mShadowFramebuffer;
    if (useShadows) {
        const float radius = std::max(60.f, camera.distance * 2.2f);
        const Vec3 centre = camera.target;
        const Vec3 up = std::fabs(light.sunDirection.y) > 0.99f ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
        const Mat4 lightView = Mat4::LookAt(centre - light.sunDirection * 300.f, centre, up);
        shadowViewProj = Mat4::Ortho(-radius, radius, -radius, radius, 1.f, 700.f) * lightView;
        RenderShadowMap(shadowViewProj, night);
    }

    glViewport(0, 0, width, height);
    glClearColor(light.fogColor.x, light.fogColor.y, light.fogColor.z, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);   // the original data mixes winding orders; draw both sides
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, mShadowTexture);
    glActiveTexture(GL_TEXTURE0);

    const Mat4 viewProj = camera.Projection((float)width / (float)std::max(1, height)) * camera.View();
    const Vec3 eye = camera.Eye();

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

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

}  // namespace reborn

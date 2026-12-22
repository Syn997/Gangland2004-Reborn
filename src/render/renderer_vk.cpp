// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/renderer_vk.cpp - The world on Vulkan (milestone S.3b; members of Renderer, see renderer.h)
// =====================================================================================================
//  Renderer::Draw draws on both; here what Vulkan makes differently: the programs and targets at the start and the
//  sun's shadow map (the steps in docs/milestone_s_renderer_plan.md).
// =====================================================================================================
#include "render/renderer.h"
#include "render/renderer_internal.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"
#include "render/backend/vk/vk_raytracing.h"
#include "render/gfx.h"
#include "render/post/post_process.h"
#include "render/shaders/shader_sources.h"

#include <algorithm>
#include <cmath>

namespace reborn {

using namespace renderer_detail;


bool Renderer::InitVulkan() {
    mTextures = std::make_unique<TextureCache>();
    mModels = std::make_unique<ModelCache>(*mTextures);
    if (!mWorldProgram.Build("world", shaders::kWorldVertex, shaders::kLitFragment) ||
        !mCharacterProgram.Build("character", shaders::kCharacterVertex, shaders::kLitFragment))
        return false;
    // the people in batches (each type's key frames read as a texel buffer); without, each man on his own
    mInstancing = mCrowdProgram.Build("crowd", shaders::kCrowdVertex, shaders::InstancedLitFragment()) &&
                  mCrowdShadowProgram.Build("crowd shadow", shaders::kCrowdShadowVertex, shaders::kShadowFragment);
    if (!mInstancing) LogWarn("people are drawn one by one (the instanced shaders did not build)");
    // the sun's shadow map and the city's part of it kept between frames (as Init; texture ids of the device)
    if (mShadowProgram.Build("shadow", shaders::kShadowVertex, shaders::kShadowFragment) &&
        mCharacterShadowProgram.Build("character shadow", shaders::kCharacterShadowVertex, shaders::kShadowFragment)) {
        mShadowTexture = vk::GetDevice().CreateDepthTarget(kShadowMapSize, kShadowMapSize);
        mStaticShadowTexture = vk::GetDevice().CreateDepthTarget(kShadowMapSize, kShadowMapSize);
    }
    if (!mShadowTexture) LogWarn("shadow map: not available; shadows disabled");
    if (!mSpriteProgram.Build("sprite", shaders::kSpriteVertex, shaders::kSpriteFragment)) return false;
    mRainReady = mRainProgram.Build("rain", shaders::kRainVertex, shaders::kRainFragment);
    if (!mRainReady) LogWarn("rain: its shaders did not build; no falling rain");
    mAnisotropyMax = 8.f;   // the device takes at most what the card can (Device::TextureSampler)
    // the remastered look and the modern ones (as Init)
    auto post = std::make_unique<PostProcess>();
    if (post->Init()) mPost = std::move(post);
    else LogWarn("remastered look: its shaders did not build; original look");
    if (mPost && mPost->CanModern()) {
        mModernReady = mWorldModern.Build("world modern", shaders::Modern(shaders::kWorldVertex), shaders::Modern(shaders::kLitFragment)) &&
                       mCharacterModern.Build("character modern", shaders::Modern(shaders::kCharacterVertex),
                                              shaders::Modern(shaders::kLitFragment));
        mCrowdModernReady = mInstancing && mCrowdModern.Build("crowd modern", shaders::Modern(shaders::kCrowdVertex),
                                                              shaders::Modern(shaders::InstancedLitFragment()));
        if (mInstancing && !mCrowdModernReady) mModernReady = false;
        if (!mModernReady) LogWarn("modern look: its shaders did not build; the remaster's light");
        // the lamps' shadow cubes: a depth cube array (one cube a slot)
        if (mModernReady && vk::GetDevice().HasCubeArrays()) {
            mPointShadowsReady = mPointShadowProgram.Build("point shadow", shaders::kPointShadowVertex, shaders::kPointShadowFragment) &&
                                 mCharacterPointShadowProgram.Build("character point shadow", shaders::kCharacterPointShadowVertex,
                                                                    shaders::kPointShadowFragment) &&
                                 (!mInstancing || mCrowdPointShadowProgram.Build("crowd point shadow", shaders::kCrowdPointShadowVertex,
                                                                                 shaders::kPointShadowFragment));
            if (mPointShadowsReady) mPointShadowTexture = vk::GetDevice().CreateDepthCubeArray(kPointShadowSize, kPointShadowSlots);
            mPointShadowsReady = mPointShadowsReady && mPointShadowTexture;
        }
        if (mModernReady && !mPointShadowsReady) LogWarn("lamp shadows: not supported by the device");
        // milestone S.5: the same programs tracing their shadows, on a card with ray queries
        if (mModernReady && vk::GetRayScene().Ready()) {
            using shaders::Modern;
            using shaders::RayTraced;
            mRayReady = mWorldRay.Build("world ray", RayTraced(Modern(shaders::kWorldVertex), false),
                                        RayTraced(Modern(shaders::kLitFragment), true)) &&
                        mCharacterRay.Build("character ray", RayTraced(Modern(shaders::kCharacterVertex), false),
                                            RayTraced(Modern(shaders::kLitFragment), true)) &&
                        (!mInstancing || mCrowdRay.Build("crowd ray", RayTraced(Modern(shaders::kCrowdVertex), false),
                                                         RayTraced(Modern(shaders::InstancedLitFragment()), true)));
            if (!mRayReady) LogWarn("ray-traced shadows: their shaders did not build; shadow maps");
        }
    }
    LogInfo("Renderer: %s, look %s", vk::GetDevice().Describe().c_str(),
            mPost ? "remaster available" : "original only");
    return true;
}

// As RenderShadowMap: the city's casters into their own map when something they depend on changed, that map copied
// into the frame's, the moving things on top.
void Renderer::RenderShadowMapVulkan(const Mat4& shadowViewProj, bool night) {
    vk::Device& device = vk::GetDevice();
    const Mat4 deviceShadowViewProj = VulkanDepth(shadowViewProj);
    mShadowProgram.Use();
    mShadowProgram.Set("uViewProj", deviceShadowViewProj);
    mShadowProgram.Set("uTexture", 0);
    mCull = true;
    mCullViewProj = shadowViewProj;
    mCountCharacters = false;
    gfx::EnableDepthTest(true);
    gfx::DepthMask(true);
    gfx::EnableBlend(false);
    gfx::PolygonOffset(true, 2.f, 4.f);
    gfx::ActiveTexture(0);

    const bool keep = mStaticShadowTexture != 0;
    const uint64_t key = StaticShadowKey(night);
    const bool reuse = keep && mStaticShadowValid && key == mStaticShadowKey &&
                       std::equal(shadowViewProj.m, shadowViewProj.m + 16, mStaticShadowViewProj.m);
    if (!reuse) {
        device.BeginDepthPass(keep ? mStaticShadowTexture : mShadowTexture);
        const bool viewCulling = mShadowCulling;
        if (keep) mShadowCulling = false;
        DrawStaticItems(mShadowProgram, BlendMode::Opaque, night, true);
        mShadowCulling = viewCulling;
        device.EndDepthPass();
        if (keep) {
            mStaticShadowValid = true;
            mStaticShadowKey = key;
            mStaticShadowViewProj = shadowViewProj;
        }
        ++mShadowRebuilds;
    }
    device.BeginDepthPass(mShadowTexture, keep ? mStaticShadowTexture : mShadowTexture);
    DrawDynamics(mShadowProgram, BlendMode::Opaque, true);
    for (ShaderProgram* program : {&mCharacterShadowProgram, &mCrowdShadowProgram}) {
        if (program == &mCrowdShadowProgram && !mInstancing) continue;
        program->Use();
        program->Set("uViewProj", deviceShadowViewProj);
        program->Set("uTexture", 0);
    }
    DrawCharacters(mCharacterShadowProgram, mCrowdShadowProgram, true);
    device.EndDepthPass();
    gfx::PolygonOffset(false, 0.f, 0.f);
}

// Milestone S.5: a model's layer in the ray scene (made the first time it is seen): its batches without the glass,
// which casts no shadow (as in the shadow maps); cut-outs where the texture has alpha. Milestone S.5b: what only the
// reflections see apart - the glass of a solid item (1), a see-through item (2), an additive one's glows (3: never
// solid, the ray gathers their light as it passes); keyed `kind` bytes into the layer (never another layer's).
int Renderer::RayModel(const GpuModel& model, const GpuLayer& layer, int kind) {
    vk::RayScene& rays = vk::GetRayScene();
    const void* key = (const void*)((const char*)&layer + kind);
    const int known = rays.FindModel(key);
    if (known != -2) return known;
    std::vector<vk::RayGeometry> geometries;
    for (const DrawBatch& batch : layer.batches) {
        if (kind < 2 && (batch.opacity < 1.f) != (kind == 1)) continue;
        const bool cutOut = kind == 3 || (kind == 0 && batch.texture->hasAlpha);
        // milestone X.A: kinds 1 and 2 are glass - the record says so, with the batch's opacity
        const uint8_t glass = kind == 1 || kind == 2 ? (uint8_t)kind : (uint8_t)0;
        geometries.push_back({batch.firstIndex, batch.indexCount, batch.texture->id, cutOut, glass, batch.opacity});
    }
    return rays.MakeModel(key, model.vbo, model.ibo, geometries);
}

// Milestone S.5: what the sun's shadow map draws (the city's opaque items as DrawStaticItems' shadow pass picks
// them, the opaque dynamics), but all of it around - a ray may start anywhere in the picture and end far outside it -
// and the men within `radius` of `centre`, each in his pose of this frame (as DrawCrowd poses him).
bool Renderer::BuildRayScene(bool night, const Vec3& centre, float radius) {
    vk::RayScene& rays = vk::GetRayScene();
    rays.BeginFrame();
    // the city within kRayReach of where the camera looks (a whole district): further off nothing shows in a puddle or
    // shades what is in the picture, and the joined city would be some 60000 instances a frame
    constexpr float kRayReach = 220.f;
    std::vector<const Item*> around;
    for (const Sector& sector : mSectors)
        if (std::hypot(sector.centre.x - centre.x, sector.centre.z - centre.z) - sector.radius < kRayReach)
            for (uint32_t i : sector.items) around.push_back(&mItems[i]);
    for (const Item* one : around) {
        const Item& item = *one;
        if (item.classicOnly || !ItemVisible(item, night) || !PartVisible(item)) continue;
        // what glows in a reflection (milestone S.5b): the lit windows, the lit lamps' heads; milestone X.A.3: the
        // unlit items (neon signs), drawn at their texture's colour (not the rooms: Modern lights them)
        uint32_t flags = 0;
        if (item.emissive >= 0.95f && item.part != Part::Interior) flags = vk::RayScene::kGlowSign;
        if (item.visibility == Visibility::NightOnly) flags = vk::RayScene::kGlowWindow;
        if (item.lampSwitch >= 0 && item.lampLit) flags = vk::RayScene::kGlowLamp;
        if (item.blend != BlendMode::Opaque) {   // seen in the reflections only
            const bool additive = item.blend == BlendMode::Additive;
            for (const GpuLayer* layer : item.layers)
                rays.AddInstance(RayModel(*item.model, *layer, additive ? 3 : 2), item.world, vk::RayScene::kMaskGlass,
                                 additive ? vk::RayScene::kGlowAdditive : flags);
            continue;
        }
        const uint8_t mask = item.lampSwitch >= 0 ? vk::RayScene::kMaskLamp : vk::RayScene::kMaskWorld;
        for (const GpuLayer* layer : item.layers) {
            rays.AddInstance(RayModel(*item.model, *layer, 0), item.world, mask, flags);
            rays.AddInstance(RayModel(*item.model, *layer, 1), item.world, vk::RayScene::kMaskGlass, flags);
        }
    }
    for (const DynamicDraw& d : dynamics) {
        // not the interface's markers: lying a hand above the street, each was mirrored by the wet ground right under it
        // at the night's glow gain - a white blob in place of the ring
        if (!d.model || d.marker) continue;
        if (d.blend != BlendMode::Opaque) {
            const bool additive = d.blend == BlendMode::Additive;
            for (const GpuLayer* layer : d.layers)
                rays.AddInstance(RayModel(*d.model, *layer, additive ? 3 : 2), d.world, vk::RayScene::kMaskGlass,
                                 additive ? vk::RayScene::kGlowAdditive : 0u);
            continue;
        }
        for (const GpuLayer* layer : d.layers) {
            rays.AddInstance(RayModel(*d.model, *layer, 0), d.world, vk::RayScene::kMaskWorld);
            rays.AddInstance(RayModel(*d.model, *layer, 1), d.world, vk::RayScene::kMaskGlass);
        }
    }
    const float reach2 = radius * radius;
    for (const CharacterDraw& c : characters) {
        if (!c.mesh || !c.animation || !c.textures || !c.mesh->frameBuffer || c.animation->keyTimes.empty()) continue;
        const Vec3 away = c.position - centre;
        if (away.x * away.x + away.z * away.z > reach2) continue;
        std::vector<vk::RayGeometry>& geometries = mRayManGeometry[{c.mesh, c.textures}];
        if (geometries.empty())
            for (const MorphBatch& batch : c.mesh->batches) {
                if (batch.material < 0 || batch.material >= (int)c.textures->size()) continue;
                const Texture* texture = (*c.textures)[batch.material];
                if (!texture) continue;   // hidden material (weapon sockets ...)
                geometries.push_back({batch.firstIndex, batch.indexCount, texture->id, texture->hasAlpha});
            }
        if (geometries.empty()) continue;
        const MorphAnimation& anim = *c.animation;
        const MorphSample sample = SampleMorph(anim, c.animTime);
        vk::RayScene::ManPose pose;
        pose.frameBuffer = c.mesh->frameBuffer;
        pose.uvBuffer = c.mesh->uvBuffer;
        pose.indexBuffer = c.mesh->indexBuffer;
        pose.vertexCount = (uint32_t)c.mesh->vertexCount;
        pose.frameA = anim.firstFrame + (uint32_t)sample.frameA;
        pose.frameB = anim.firstFrame + (uint32_t)sample.frameB;
        pose.lerp = sample.lerp;
        if (c.blendFrom && c.blendWeight > 0 && c.blendFrom->frameBuffer && !c.blendFrom->keyTimes.empty()) {
            const MorphSample old = SampleMorph(*c.blendFrom, c.blendFromTime);
            pose.frameC = c.blendFrom->firstFrame + (uint32_t)old.frameA;
            pose.frameD = c.blendFrom->firstFrame + (uint32_t)old.frameB;
            pose.oldLerp = old.lerp;
            pose.oldWeight = std::clamp(c.blendWeight, 0.f, 1.f);
        }
        pose.geometries = &geometries;
        rays.AddMan(pose, Mat4::Translate(c.position) * Mat4::RotateY(c.yaw), vk::RayScene::kMaskMen);
    }
    return rays.Build();
}

}  // namespace reborn

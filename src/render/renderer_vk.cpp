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

}  // namespace reborn

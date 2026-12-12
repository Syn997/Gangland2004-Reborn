// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/renderer_vk.cpp - The world on Vulkan (milestone S.3b; members of Renderer, see renderer.h)
// =====================================================================================================
//  The same passes as Renderer::Draw, through render/gfx.h, into the device's scene pass. So far the original
//  look's city, cars and people (opaque, see-through and additive); no shadows, sprites, rain or remaster yet
//  (the steps in docs/milestone_s_renderer_plan.md).
// =====================================================================================================
#include "render/renderer.h"
#include "render/renderer_internal.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"
#include "render/gfx.h"
#include "render/shaders/shader_sources.h"

#include <algorithm>

namespace reborn {

using namespace renderer_detail;

bool Renderer::InitVulkan() {
    mTextures = std::make_unique<TextureCache>();
    mModels = std::make_unique<ModelCache>(*mTextures);
    if (!mWorldProgram.Build("world", shaders::kWorldVertex, shaders::kLitFragment) ||
        !mCharacterProgram.Build("character", shaders::kCharacterVertex, shaders::kLitFragment))
        return false;
    // the people in batches (each type's key frames read as a texel buffer); without, each man on his own
    mInstancing = mCrowdProgram.Build("crowd", shaders::kCrowdVertex, shaders::InstancedLitFragment());
    if (!mInstancing) LogWarn("people are drawn one by one (the instanced shaders did not build)");
    mAnisotropyMax = 8.f;   // the device takes at most what the card can (Device::TextureSampler)
    LogInfo("Renderer: %s, original look (the world without shadows and effects so far)",
            vk::GetDevice().Describe().c_str());
    return true;
}

void Renderer::DrawVulkan(const RtsCamera& camera, int width, int height, const RenderSettings& settings,
                          const Lighting& light) {
    if (settings.showHelperLayers != mItemsShowHelpers) BuildItems(settings);
    mOpenAll = settings.openAllBuildings;
    mDrawCalls = 0;
    mCharacterDrawCalls = 0;
    mShadowDrawCalls = 0;
    const bool night = light.night;
    mDarkness = light.darkness;
    mRemasterThisFrame = mModernThisFrame = mTemporalThisFrame = mRecordMotion = false;
    mShadowsThisFrame = mLightShadowsThisFrame = mCoverageThisFrame = false;
    mMotionValid = false;
    gKeepAlpha = false;
    mRainMapOn = false;
    mTextures->SetMipmaps(true);
    mTextures->SetAnisotropy(mAnisotropyMax);
    mSceneWidth = width;
    mSceneHeight = height;
    mLodBias = 0.f;

    const float background[4] = {light.fogColor.x * 0.3f, light.fogColor.y * 0.3f, light.fogColor.z * 0.3f, 1.f};
    vk::GetDevice().BeginScenePass(background);
    gfx::EnableDepthTest(true);
    gfx::DepthMask(true);
    gfx::EnableBlend(false);
    for (int unit : {1, 4, 5}) {   // the shadow map, the rain map, the trails: not yet
        gfx::ActiveTexture(unit);
        gfx::BindTexture2D(0);
    }
    gfx::ActiveTexture(2);
    gfx::BindTexture2D(mExplorationOn ? mExploredTexture : 0);
    gfx::ActiveTexture(0);

    const Mat4 viewProj = camera.Projection((float)width / (float)std::max(1, height)) * camera.View();
    // Vulkan's depth runs 0..1 where OpenGL's runs -1..1: z' = (z + w) / 2
    Mat4 deviceViewProj = viewProj;
    for (int column = 0; column < 4; ++column)
        deviceViewProj.m[column * 4 + 2] = 0.5f * (viewProj.m[column * 4 + 2] + viewProj.m[column * 4 + 3]);
    const Vec3 eye = camera.target + (camera.Eye() - camera.target) * (camera.distance / camera.EyeDistance());

    mCull = true;
    mCullViewProj = viewProj;
    ChooseLights(camera.target, std::max(40.f, camera.EyeDistance() * 1.5f));
    // the people first, as Draw
    mCountCharacters = true;
    mCharactersDrawn = mCharactersCulled = 0;
    for (ShaderProgram* program : {&mCharacterProgram, &mCrowdProgram}) {
        if (program == &mCrowdProgram && !mInstancing) continue;
        ApplyFrameUniforms(*program, deviceViewProj, Mat4::Identity(), eye, light, false, settings.time,
                           kCharacterAmbientBoost);
        program->Set("uRainState", mRainTop, mRainRange, 0.f, light.rain);   // the men are not wet streets
        program->Set("uSnow", 0.f, light.snow, 0.f, 0.f);                      // ... nor snowy ones
        ApplyLights(*program, true);
    }
    DrawCharacters(mCharacterProgram, mCrowdProgram, false);
    mCountCharacters = false;

    ShaderProgram& world = mWorldProgram;
    ApplyFrameUniforms(world, deviceViewProj, Mat4::Identity(), eye, light, false, settings.time, 1.f);
    ApplyLights(world, true);
    DrawStaticItems(world, BlendMode::Opaque, night, false);
    DrawDynamics(world, BlendMode::Opaque, false);

    // see-through, then additive: blended over what is there, without depth writes (as Draw)
    gfx::EnableBlend(true);
    gfx::DepthMask(false);
    world.Set("uAlphaRef", kBlendedAlphaRef);
    world.Set("uBlendMode", 1.f);
    gfx::SetBlendFunc(false, false);
    DrawWater(world, night);
    DrawStaticItems(world, BlendMode::Alpha, night, false);
    DrawDynamics(world, BlendMode::Alpha, false);
    gfx::SetBlendFunc(true, false);
    world.Set("uBlendMode", 2.f);
    DrawStaticItems(world, BlendMode::Additive, night, false);
    DrawDynamics(world, BlendMode::Additive, false);
    gfx::DepthMask(true);
    gfx::EnableBlend(false);
    mCull = false;

    vk::GetDevice().EndScenePass();
}

}  // namespace reborn

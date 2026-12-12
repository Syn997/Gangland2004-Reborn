// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/renderer_vk.cpp - The world on Vulkan (milestone S.3b; members of Renderer, see renderer.h)
// =====================================================================================================
//  The same passes as Renderer::Draw, through render/gfx.h, into the device's scene pass. So far the original
//  look's city, cars and people (opaque, see-through and additive) with the sun's shadows, smoke and sparks,
//  rain and snow; no remaster yet
//  (the steps in docs/milestone_s_renderer_plan.md).
// =====================================================================================================
#include "render/renderer.h"
#include "render/renderer_internal.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"
#include "render/gfx.h"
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
    LogInfo("Renderer: %s, original look",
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
    mLightShadowsThisFrame = mCoverageThisFrame = false;
    mMotionValid = false;
    gKeepAlpha = false;
    mTextures->SetMipmaps(true);
    mTextures->SetAnisotropy(mAnisotropyMax);
    mSceneWidth = width;
    mSceneHeight = height;
    mLodBias = 0.f;
    // smoke takes the light of the day (ambient and half the sun), never brighter than its own colour
    mSpriteLight = Vec3(std::min(1.f, light.ambient.x + light.sunColor.x * 0.5f),
                        std::min(1.f, light.ambient.y + light.sunColor.y * 0.5f),
                        std::min(1.f, light.ambient.z + light.sunColor.z * 0.5f));
    // the rain map once per level when the weather first needs it, the snow's tracks (as Draw)
    if ((light.rain > 0 || light.wetness > 0 || light.snowCover > 0) && !mRainMapValid) RenderRainMap();
    mRainMapOn = mRainMapValid && mRainMapTexture;
    UpdateTrails(light, settings.time);

    // 1. the sun's shadow map, fitted around what the camera looks at (as Draw)
    Mat4 shadowViewProj = Mat4::Identity();
    const bool useShadows = settings.shadows && mShadowTexture;
    mShadowsThisFrame = useShadows;
    if (useShadows) {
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
        RenderShadowMapVulkan(shadowViewProj, night);
        mShadowCulling = false;
        mShadowDrawCalls = mDrawCalls;
    }

    const float background[4] = {light.fogColor.x * 0.3f, light.fogColor.y * 0.3f, light.fogColor.z * 0.3f, 1.f};
    vk::GetDevice().BeginScenePass(background);
    gfx::EnableDepthTest(true);
    gfx::DepthMask(true);
    gfx::EnableBlend(false);
    gfx::ActiveTexture(1);
    gfx::BindTexture2D(useShadows ? mShadowTexture : 0);
    gfx::ActiveTexture(4);
    gfx::BindTexture2D(mRainMapOn ? mRainMapTexture : 0);
    gfx::ActiveTexture(5);
    gfx::BindTexture2D(mTrailsUploaded ? mTrailTexture : 0);
    gfx::ActiveTexture(2);
    gfx::BindTexture2D(mExplorationOn ? mExploredTexture : 0);
    gfx::ActiveTexture(0);

    const Mat4 viewProj = camera.Projection((float)width / (float)std::max(1, height)) * camera.View();
    const Mat4 deviceViewProj = VulkanDepth(viewProj);
    const Vec3 eye = camera.target + (camera.Eye() - camera.target) * (camera.distance / camera.EyeDistance());

    mCull = true;
    mCullViewProj = viewProj;
    ChooseLights(camera.target, std::max(40.f, camera.EyeDistance() * 1.5f));
    // the people first, as Draw
    mCountCharacters = true;
    mCharactersDrawn = mCharactersCulled = 0;
    for (ShaderProgram* program : {&mCharacterProgram, &mCrowdProgram}) {
        if (program == &mCrowdProgram && !mInstancing) continue;
        ApplyFrameUniforms(*program, deviceViewProj, shadowViewProj, eye, light, useShadows, settings.time,
                           kCharacterAmbientBoost);
        program->Set("uRainState", mRainTop, mRainRange, 0.f, light.rain);   // the men are not wet streets
        program->Set("uSnow", 0.f, light.snow, 0.f, 0.f);                      // ... nor snowy ones
        ApplyLights(*program, true);
    }
    DrawCharacters(mCharacterProgram, mCrowdProgram, false);
    mCountCharacters = false;

    ShaderProgram& world = mWorldProgram;
    ApplyFrameUniforms(world, deviceViewProj, shadowViewProj, eye, light, useShadows, settings.time, 1.f);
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
    DrawSprites(deviceViewProj, camera.Eye());   // tracers and sparks, still additive and without depth writes
    DrawRain(deviceViewProj, camera, light, settings.time);
    gfx::DepthMask(true);
    gfx::EnableBlend(false);
    mCull = false;

    vk::GetDevice().EndScenePass();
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

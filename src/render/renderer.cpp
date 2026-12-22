// SPDX-License-Identifier: GPL-3.0-or-later
// render/renderer.cpp - see renderer.h
#include "render/renderer.h"
#include "render/renderer_internal.h"

#include "core/log.h"
#include "core/strings.h"
#include "formats/mmo_model.h"
#include "render/backend/vk/vk_device.h"
#include "render/gpu.h"
#include "render/post/post_process.h"
#include "render/shaders/shader_sources.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>


namespace reborn {

using namespace renderer_detail;

namespace renderer_detail {
bool gKeepAlpha = false;
}

// ---------------------------------------------------------------------------------------- setup

Renderer::~Renderer() {
    if (gpu::ActiveApi() == gpu::Api::Vulkan) {   // the device's textures (the device frees what is left when it goes)
        for (GLuint texture : {mShadowTexture, mStaticShadowTexture, mExploredTexture, mRainMapTexture, mTrailTexture})
            gpu::DeleteTexture(texture);
        gpu::DeleteTexture(mPortraitDepth);
        gpu::DeleteTexture(mPointShadowTexture);
        for (uint32_t buffer : {mLightTbo, mTileTbo})
            if (buffer) vk::GetDevice().DeleteBuffer(buffer);
        mPost.reset();   // its targets while the device is there
        for (auto& entry : mPortraitTextures) gpu::DeleteTexture(entry.second);
        for (auto& entry : mModelViewTextures) gpu::DeleteTexture(entry.second);
        return;
    }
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
    for (GLuint* t : {&mLightTexture, &mTileTexture, &mPointShadowTexture})
        if (*t) glDeleteTextures(1, t);
    if (mPointShadowFbo) glDeleteFramebuffers(1, &mPointShadowFbo);
    for (GLuint* b : {&mLightTbo, &mTileTbo})
        if (*b) glDeleteBuffers(1, b);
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
    }
    // up to 8x anisotropic filtering (milestone Q.2: in the original look too, so not only on OpenGL 4.5+)
    if (glVersion >= 46 || HasGlExtension("GL_ARB_texture_filter_anisotropic") ||
        HasGlExtension("GL_EXT_texture_filter_anisotropic")) {
        GLfloat most = 1.f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &most);
        mAnisotropyMax = std::max(1.f, std::min(8.f, most));
    }
    // milestone M.2: the modern looks' programs (the lit shader with MODERN) and the tiles' light lists
    if (mPost && mPost->CanModern()) {
        mModernReady = mWorldModern.Build("world modern", shaders::Modern(shaders::kWorldVertex), shaders::Modern(shaders::kLitFragment)) &&
                       mCharacterModern.Build("character modern", shaders::Modern(shaders::kCharacterVertex),
                                              shaders::Modern(shaders::kLitFragment));
        mCrowdModernReady = mInstancing && mCrowdModern.Build("crowd modern", shaders::Modern(shaders::kCrowdVertex),
                                                              shaders::Modern(shaders::InstancedLitFragment()));
        if (mInstancing && !mCrowdModernReady) mModernReady = false;
        // milestone M.5: the lamps' shadow cubes
        if (mModernReady) {
            mPointShadowsReady = mPointShadowProgram.Build("point shadow", shaders::kPointShadowVertex, shaders::kPointShadowFragment) &&
                                 mCharacterPointShadowProgram.Build("character point shadow", shaders::kCharacterPointShadowVertex,
                                                                    shaders::kPointShadowFragment) &&
                                 (!mInstancing || mCrowdPointShadowProgram.Build("crowd point shadow", shaders::kCrowdPointShadowVertex,
                                                                                 shaders::kPointShadowFragment));
            glGenTextures(1, &mPointShadowTexture);
            glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, mPointShadowTexture);
            glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, GL_DEPTH_COMPONENT24, kPointShadowSize, kPointShadowSize,
                         6 * kPointShadowSlots, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, 0);
            if (mPointShadowsReady) {
                glGenFramebuffers(1, &mPointShadowFbo);
                glBindFramebuffer(GL_FRAMEBUFFER, mPointShadowFbo);
                glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, mPointShadowTexture, 0, 0);
                const GLenum noColor = GL_NONE;
                glDrawBuffers(1, &noColor);
                mPointShadowsReady = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
            }
            if (!mPointShadowsReady) LogWarn("lamp shadows: not supported by the driver");
        }
        if (mModernReady) {
            glGenBuffers(1, &mLightTbo);
            glGenBuffers(1, &mTileTbo);
            glGenTextures(1, &mLightTexture);
            glGenTextures(1, &mTileTexture);
        } else {
            LogWarn("modern look: its shaders did not build; the remaster's light");
        }
    }
    LogInfo("Renderer: OpenGL %d.%d, look %s, anisotropy up to %.0fx, programs %d cached / %d compiled", glVersion / 10,
            glVersion % 10, mPost ? "remaster available" : "original only", mAnisotropyMax,
            ShaderProgram::CachedPrograms(), ShaderProgram::CompiledPrograms());
    return true;
}

void Renderer::ResetHistory() {
    mMotionValid = false;
    mPrevMotion.clear();
    mPrevCharacters.clear();
    if (mPost) mPost->ResetHistory();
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
    if (gpu::ActiveApi() == gpu::Api::Vulkan) {   // read linear and clamped, as below
        if (!mExploredTexture) mExploredTexture = gpu::CreateTexture(gpu::PixelFormat::Rgba8, width, height, rgba.data());
        else gpu::UpdateTexture(mExploredTexture, gpu::PixelFormat::Rgba8, width, height, rgba.data());
        return;
    }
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
    const bool vulkan = OnVulkan();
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
    // milestone G.9 made mipmaps for the textures (the original's have none); milestone Q.2: in the original look too,
    // trilinear with up to 8x anisotropic filtering - still frames are alike (the textures are mostly magnified), but
    // the pavement and facades in the distance no longer shimmer while the camera moves
    mTextures->SetMipmaps(true);
    mTextures->SetAnisotropy(mAnisotropyMax);
    // milestone M.2: the modern looks (part of the remaster)
    mModernThisFrame = mRemasterThisFrame && mModernReady && settings.modern > 0;
    gKeepAlpha = mModernThisFrame;

    // milestone G.10: the rain map, once per level when the weather first needs it
    // (milestone M.2: the modern looks need it too - a room's lamps light only what is under a roof)
    const bool modernWanted = mRemasterThisFrame && mModernReady && settings.modern > 0;
    if ((light.rain > 0 || light.wetness > 0 || light.snowCover > 0 || modernWanted) && !mRainMapValid) RenderRainMap();
    mRainMapOn = mRainMapValid && mRainMapTexture;
    UpdateTrails(light, settings.time);   // milestone G.11

    // the people anywhere near the picture (their shadows and those of the lamps beside it fall into it): the passes -
    // every lamp's shadow is six - do not go through a whole city's
    {
        const Mat4 view = camera.Projection((float)width / (float)std::max(1, height)) * camera.View();
        const size_t all = characters.size();
        characters.erase(std::remove_if(characters.begin(), characters.end(),
                                        [&](const CharacterDraw& c) { return !SphereInView(view, c.position, kPeopleAround); }),
                         characters.end());
        mCharactersFar = all - characters.size();
    }

    // 1. shadow map, fitted around what the camera looks at
    Mat4 shadowViewProj = Mat4::Identity();
    const bool useShadows = settings.shadows && (vulkan ? mShadowTexture != 0 : mShadowFramebuffer != 0);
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
        if (vulkan) RenderShadowMapVulkan(shadowViewProj, night);
        else RenderShadowMap(shadowViewProj, night);
        mShadowCulling = false;
        mShadowDrawCalls = mDrawCalls;
    }

    // milestone S.5: ray-traced shadows (the modern look on Vulkan, a card with ray queries): this frame's scene,
    // built before the scene's pass begins
    mRayThisFrame = mRayBounceThisFrame = false;
    if (vulkan && mModernThisFrame && mRayReady && settings.rayTracing && settings.shadows) {
        mRayThisFrame = BuildRayScene(night, camera.target, std::max(60.f, camera.distance * 2.2f) + 40.f);
        ++mRayFrame;
    }

    // milestone G.8: the world at the render scale, FSR 1 brings it up to the window
    const int outWidth = width, outHeight = height;
    if (mRemasterThisFrame && mPost->CanUpscale()) {
        float scale = settings.renderScale;
        if (scale <= 0.f) scale = 1.f;   // "Auto" is decided by the App (UpdateAutoRenderScale)
        scale = std::clamp(scale, 0.33f, 1.f);
        width = std::max(1, (int)std::lround(width * scale));
        height = std::max(1, (int)std::lround(height * scale));
    }
    // milestone S.2: the modern looks smooth their edges over time instead of with 4x multisampling (when it can)
    mTemporalThisFrame = mModernThisFrame && settings.temporal && mPost->CanTemporal();
    const int sceneSamples = mTemporalThisFrame ? 1 : settings.smoothEdges ? PostProcess::kSamples : 1;
    if (mRemasterThisFrame) mPost->SetUpscaler((upscale::Kind)settings.upscaler);   // milestone S.4
    if (mRemasterThisFrame && !mPost->Begin(width, height, sceneSamples, outWidth, outHeight, mTemporalThisFrame)) {
        mRemasterThisFrame = false;
        width = outWidth;
        height = outHeight;
    }
    if (!mRemasterThisFrame) {
        if (!vulkan) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, width, height);
        }
        mModernThisFrame = gKeepAlpha = false;
        mTemporalThisFrame = false;
        mRayThisFrame = false;
    }
    // milestone S.5c: the traced ambient (one ray a pixel) only where the picture is smoothed over time
    mRayBounceThisFrame = mRayThisFrame && mTemporalThisFrame && settings.rayBounce;
    mRayDebug = mRayThisFrame ? settings.rayDebug : 0;   // milestone X.A.0
    if (!mTemporalThisFrame) mMotionValid = false;   // a temporal frame after others starts without history
    mRecordMotion = mTemporalThisFrame;
    mSceneWidth = width;
    mSceneHeight = height;
    // textures as sharp as at the window's size (AMD's advice for FSR 1: mip bias log2(render / display))
    mLodBias = mRemasterThisFrame && width < outWidth ? std::log2((float)width / (float)outWidth) : 0.f;
    // the background only shows through gaps between models (and past the edge of the map): a dark shade of the fog,
    // not the light sky blue that looked like holes in the buildings
    float background[4];
    if (mModernThisFrame) {   // linear light; alpha 0: the background mirrors nothing
        const Vec3 c = ToLinear(light.fogColor * 0.3f) * kLightScale;
        background[0] = c.x, background[1] = c.y, background[2] = c.z, background[3] = 0.f;
    } else {
        background[0] = light.fogColor.x * 0.3f, background[1] = light.fogColor.y * 0.3f;
        background[2] = light.fogColor.z * 0.3f, background[3] = 1.f;
    }
    if (vulkan) {   // milestone S.3b: the frame's scene (cleared as it begins) or the remaster's (cleared in it)
        if (mRemasterThisFrame) vk::GetDevice().ClearAttachments(background, true, true);   // the velocity to 0
        else vk::GetDevice().BeginScenePass(background, settings.smoothEdges ? PostProcess::kSamples : 1);
    } else {
        glClearColor(background[0], background[1], background[2], background[3]);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (mTemporalThisFrame) {   // the velocity: nothing moved where nothing is drawn
            const float still[4] = {0.f, 0.f, 0.f, 0.f};
            glClearBufferfv(GL_COLOR, 1, still);
        }
    }
    gfx::EnableDepthTest(true);
    if (!vulkan) glDisable(GL_CULL_FACE);   // the original data mixes winding orders; draw both sides
    gfx::ActiveTexture(1);
    gfx::BindTexture2D(vulkan && !useShadows ? 0 : mShadowTexture);
    gfx::ActiveTexture(2);
    gfx::BindTexture2D(mExplorationOn ? mExploredTexture : 0);
    gfx::ActiveTexture(4);
    gfx::BindTexture2D(mRainMapOn ? mRainMapTexture : 0);
    gfx::ActiveTexture(5);
    gfx::BindTexture2D(mTrailsUploaded ? mTrailTexture : 0);
    gfx::ActiveTexture(0);

    Mat4 projection = camera.Projection((float)width / (float)std::max(1, height));
    const Mat4 steadyViewProj = projection * camera.View();   // without the jitter (the velocity, the next frame)
    const Mat4 steadyProjection = projection;
    const Mat4 prevViewProjForPost = mMotionValid ? mPrevViewProj : steadyViewProj;
    if (mTemporalThisFrame) {
        // milestone S.2: this frame's sub-pixel offset, Halton 2 / 3 (8 positions spread evenly over the pixel), added
        // to clip x / y in proportion to w - the whole picture moves by it, depth is unchanged
        // (milestone S.4: as many positions as the upscaler wants at this ratio)
        mJitterIndex = mJitterIndex % (uint32_t)mPost->JitterPhases(width, outWidth) + 1;
        auto halton = [](uint32_t i, uint32_t base) {
            float f = 1.f, r = 0.f;
            for (; i > 0; i /= base) {
                f /= (float)base;
                r += f * (float)(i % base);
            }
            return r;
        };
        const float dx = (halton(mJitterIndex, 2) - 0.5f) * 2.f / (float)width;
        const float dy = (halton(mJitterIndex, 3) - 0.5f) * 2.f / (float)height;
        for (int column = 0; column < 4; ++column) {
            projection.m[column * 4 + 0] += dx * projection.m[column * 4 + 3];
            projection.m[column * 4 + 1] += dy * projection.m[column * 4 + 3];
        }
        mPost->SetJitter(dx * (float)width * 0.5f, dy * (float)height * 0.5f);   // in pixels, rows as the NDC's y
        mPost->SetCamera(camera.View(), steadyProjection, steadyViewProj, prevViewProjForPost);
    }
    const Mat4 viewProj = projection * camera.View();
    const Mat4 deviceViewProj = vulkan ? VulkanDepth(viewProj) : viewProj;   // what the shaders project with
    const Mat4 prevViewProj = mMotionValid ? mPrevViewProj : steadyViewProj;
    // the haze is measured from where an orbiting camera of the same zoom would be, so the original's high eye
    // (RtsCamera::fixedHeight) does not fog the picture more
    const Vec3 eye = camera.target + (camera.Eye() - camera.target) * (camera.distance / camera.EyeDistance());

    // 2. opaque (people and models outside the view are left out)
    mCull = true;
    mCullViewProj = viewProj;
    mCountCharacters = true;
    mCharactersDrawn = 0;
    mCharactersCulled = mCharactersFar;
    ChooseLights(camera.target, std::max(40.f, camera.EyeDistance() * 1.5f));
    ModernPost modernPost;
    // (milestone S.5: traced, the lamps need no shadow cubes)
    mLightShadowsThisFrame = mModernThisFrame && mPointShadowsReady && settings.lightShadows && !mRayThisFrame;
    if (mModernThisFrame) {
        BuildModernLights(viewProj, width, height, camera.target, std::max(40.f, camera.EyeDistance() * 1.5f), night,
                          modernPost);
        RenderPointShadows(night);   // milestone M.5 (binds the scene again)
        gfx::ActiveTexture(8);
        gfx::BindTextureCubeArray(mPointShadowTexture);
        gfx::ActiveTexture(0);
    }
    ShaderProgram& characterProgram = mRayThisFrame ? mCharacterRay : mModernThisFrame ? mCharacterModern : mCharacterProgram;
    ShaderProgram& crowdProgram = mRayThisFrame ? mCrowdRay : mModernThisFrame ? mCrowdModern : mCrowdProgram;
    ShaderProgram& worldProgram = mRayThisFrame ? mWorldRay : mModernThisFrame ? mWorldModern : mWorldProgram;
    // milestone Q.2: alpha-to-coverage for the cut-outs when the picture is multisampled (not in Modern: its opaque
    // alpha carries the reflections)
    const int samples = gfx::Samples();
    mSceneSamples = samples;
    // Classic: alpha-to-coverage; Modern writes the same coverage as a sample mask (its alpha carries the reflections)
    mCoverageThisFrame = samples > 1;
    if (mCoverageThisFrame && !mModernThisFrame) gfx::AlphaToCoverage(true);
    for (ShaderProgram* program : {&characterProgram, &crowdProgram}) {
        if (program == &crowdProgram && !mInstancing) continue;
        ApplyFrameUniforms(*program, deviceViewProj, shadowViewProj, eye, light, useShadows, settings.time,
                           kCharacterAmbientBoost);
        program->Set("uRainState", mRainTop, mRainRange, 0.f, light.rain);   // the men are not wet streets
        program->Set("uSnow", 0.f, light.snow, 0.f, 0.f);                      // ... nor snowy ones
        ApplyLights(*program, true);
        if (mModernThisFrame) {
            ApplyModernUniforms(*program, light, night);
            program->Set("uCurViewProj", steadyViewProj);   // milestone S.2
            program->Set("uPrevViewProj", prevViewProj);
            program->Set("uBump", 1.5f);
            program->Set("uMen", 1.f);
            program->Set("uMenFill", kNightMenFill * std::clamp(light.darkness, 0.f, 1.f));
        }
    }
    DrawCharacters(characterProgram, crowdProgram, false);
    mCountCharacters = false;

    ApplyFrameUniforms(worldProgram, deviceViewProj, shadowViewProj, eye, light, useShadows, settings.time, 1.f);
    ApplyLights(worldProgram, true);
    if (mModernThisFrame) {
        ApplyModernUniforms(worldProgram, light, night);
        worldProgram.Set("uCurViewProj", steadyViewProj);   // milestone S.2
        worldProgram.Set("uPrevViewProj", prevViewProj);
    }
    DrawStaticItems(worldProgram, BlendMode::Opaque, night, false);
    DrawDynamics(worldProgram, BlendMode::Opaque, false);
    gfx::AlphaToCoverage(false);
    mCoverageThisFrame = false;
    worldProgram.Set("uCoverage", 0.f);
    characterProgram.Use();
    characterProgram.Set("uCoverage", 0.f);
    if (mInstancing) {
        crowdProgram.Use();
        crowdProgram.Set("uCoverage", 0.f);
    }
    worldProgram.Use();

    // 3. blended: no depth writes so overlapping transparent surfaces do not cut each other (milestone S.2: and no
    // velocity - a pane of glass keeps the motion of what is behind it)
    if (mTemporalThisFrame) gfx::ColorMask1(false);
    gfx::EnableBlend(true);
    gfx::DepthMask(false);
    worldProgram.Set("uAlphaRef", kBlendedAlphaRef);
    worldProgram.Set("uBlendMode", 1.f);
    SetBlendState(BlendMode::Alpha);
    DrawWater(worldProgram, night);
    DrawStaticItems(worldProgram, BlendMode::Alpha, night, false);
    DrawDynamics(worldProgram, BlendMode::Alpha, false);

    // 4. additive
    SetBlendState(BlendMode::Additive);
    worldProgram.Set("uBlendMode", 2.f);
    DrawStaticItems(worldProgram, BlendMode::Additive, night, false);
    DrawDynamics(worldProgram, BlendMode::Additive, false);

    DrawSprites(deviceViewProj, camera.Eye());   // tracers and sparks, still additive and without depth writes
    DrawRain(deviceViewProj, camera, light, settings.time);   // milestone G.10

    gfx::DepthMask(true);
    gfx::EnableBlend(false);
    gfx::UnbindModel();
    if (mTemporalThisFrame) gfx::ColorMask1(true);
    // milestone S.2: where everything is now is where it was for the next frame
    if (mRecordMotion) {
        mPrevMotion.swap(mNextMotion);
        mNextMotion.clear();
        mPrevCharacters.swap(mNextCharacters);
        mNextCharacters.clear();
        mPrevViewProj = steadyViewProj;
        mMotionValid = true;
        mRecordMotion = false;
    } else if (!mPrevMotion.empty() || !mPrevCharacters.empty()) {
        mPrevMotion.clear();
        mPrevCharacters.clear();
    }

    // the remastered look: occlusion, bloom, onto the window
    if (mRemasterThisFrame) {
        if (mModernThisFrame) {   // milestone M.2: the light in the air, reflections, the tone curve
            modernPost.grade = settings.modern;
            modernPost.viewProj = viewProj;
            modernPost.eye = camera.Eye();
            modernPost.shadowMap = useShadows ? mShadowTexture : 0;
            modernPost.shadowViewProj = shadowViewProj;
            modernPost.sunDirection = Normalize(light.sunDirection);
            modernPost.sunColor = ToLinear(light.sunColor) * (kLightScale * kSunShare);
            // milestone Q.3: no veil in clear weather by day; at night half the clear haze stays for the lamps' halos
            const float clearAir = light.clearHaze * (1.f - 0.5f * std::clamp(light.darkness, 0.f, 1.f));
            modernPost.medium[0] = std::max(0.f, light.fogDensity - clearAir) * 0.45f;
            modernPost.medium[1] = light.groundFog * 0.6f;
            modernPost.medium[2] = std::max(1.f, light.groundFogHeight);
            modernPost.medium[3] = 1.f;
            modernPost.exposure = kModernExposure;
        }
        // milestone S.5c: the traced light (smoothed over time) is occluded already by what its rays meet: no
        // screen-space occlusion on top
        mPost->Finish(projection, settings.occlusion && !mRayBounceThisFrame, settings.glow, mModernThisFrame ? &modernPost : nullptr);
        gKeepAlpha = false;
        width = outWidth;
        height = outHeight;
        if (!vulkan) glViewport(0, 0, width, height);
    } else if (vulkan) {
        vk::GetDevice().EndScenePass();   // the interface is drawn on top without depth
    }

    // 5. the HUD's portraits (into their own pictures), then back to the window
    mCull = false;
    mLodBias = 0.f;
    if (!portraits.empty()) {
        RenderPortraits();
        if (!vulkan) glViewport(0, 0, width, height);
    }
    if (!modelViews.empty()) {   // the weapon shop's models (milestone G.5)
        mLodBias = 0.f;   // the pictures are drawn at their own size
        RenderModelViews();
        if (!vulkan) glViewport(0, 0, width, height);
    }
}

}  // namespace reborn

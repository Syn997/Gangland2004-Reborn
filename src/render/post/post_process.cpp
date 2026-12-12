// SPDX-License-Identifier: GPL-3.0-or-later
// render/post/post_process.cpp - see post_process.h
#include "render/post/post_process.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"
#include "render/gfx.h"
#include "render/gpu.h"
#include "render/shaders/shader_sources.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

constexpr float kAoRadius = 0.7f;        // metres around a point that can close it in
constexpr float kAoStrength = 0.75f;     // how dark a fully closed-in corner gets (1 = black)
constexpr float kGtaoRadius = 1.0f;      // Q.3: the modern look's (GTAO) reach in metres ...
constexpr float kGtaoStrength = 0.75f;   // ... and how much of its darkening is used (as the SSAO: never black)
constexpr float kBloomThreshold = 0.8f;  // brightness (0..1 scene whites) where the glow starts
constexpr float kBloomStrength = 0.5f;
constexpr float kTaaSharpenStops = 0.5f; // milestone S.2: RCAS after the temporal anti-aliasing (0 = strongest)

GLuint MakeTexture(GLenum internalFormat, GLenum format, GLenum type, int width, int height, GLenum filter) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    gfx::BindTexture2D(texture);
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internalFormat, width, height, 0, format, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

GLuint MakeFramebuffer(GLuint color, GLuint depth, GLenum target) {
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    if (color) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, color, 0);
    if (depth) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, target, depth, 0);
    const GLenum buffer = color ? GL_COLOR_ATTACHMENT0 : GL_NONE;
    glDrawBuffers(1, &buffer);
    return fbo;
}

bool OnVulkan() {
    return gpu::ActiveApi() == gpu::Api::Vulkan;
}

// Vulkan: a colour target cleared once, so that it can be read before it is first drawn into
GLuint VkTarget(VkFormat format, int width, int height, bool nearest = false, bool storage = false) {
    vk::Device& device = vk::GetDevice();
    const GLuint id = device.CreateColorTarget(width, height, format, 1, nearest, storage);
    if (!id) return 0;
    vk::Device::TargetPass clear;
    clear.color[0] = id;
    clear.clearColor = true;
    device.BeginTargetPass(clear);
    device.EndTargetPass();
    return id;
}

}  // namespace

PostProcess::~PostProcess() {
    Release();
    if (mEmptyVao) glDeleteVertexArrays(1, &mEmptyVao);
}

bool PostProcess::Init() {
    bool ok = mSsao.Build("post ssao", shaders::kFullscreenVertex, shaders::kSsaoFragment);
    ok &= mBright.Build("post bright", shaders::kFullscreenVertex, shaders::kBrightFragment);
    ok &= mBlur.Build("post blur", shaders::kFullscreenVertex, shaders::kBlurFragment);
    ok &= mComposite.Build("post composite", shaders::kFullscreenVertex, shaders::kCompositeFragment);
    if (!ok) return false;
    // FSR 1 (milestone G.8): without it the scene is always drawn at the window's size
    mCanUpscale = mEasu.Build("post fsr easu", shaders::kFullscreenVertex, shaders::kFsrEasuFragment) &&
                  mRcas.Build("post fsr rcas", shaders::kFullscreenVertex, shaders::kFsrRcasFragment);
    if (!mCanUpscale) LogWarn("FSR 1 did not build: the world is drawn at the window's size");
    // milestone M.2: the modern looks (without them: the remaster's light)
    mCanModern = mVolume.Build("post volume", shaders::kFullscreenVertex, shaders::kVolumeFragment) &&
                 mCompositeModern.Build("post composite modern", shaders::kFullscreenVertex, shaders::kCompositeModernFragment) &&
                 mGtao.Build("post gtao", shaders::kFullscreenVertex, shaders::kGtaoFragment);
    if (!mCanModern) LogWarn("modern look: its post shaders did not build; the remaster's light");
    // milestone S.2: without it the modern look keeps the 4x multisampling
    mCanTemporal = mCanModern && mCanUpscale && mTaa.Build("post taa", shaders::kFullscreenVertex, shaders::kTaaFragment);
    if (mCanModern && !mCanTemporal) LogWarn("temporal anti-aliasing did not build; 4x multisampling");
    if (!OnVulkan()) glGenVertexArrays(1, &mEmptyVao);   // the full-screen triangle comes from gl_VertexID
    return true;
}

void PostProcess::Release() {
    if (OnVulkan()) {   // the framebuffer fields name colour targets (deleted with the textures)
        for (GLuint* fbo : {&mSceneFbo, &mResolveFbo, &mAoFbo, &mBloomFbo[0], &mBloomFbo[1], &mLowFbo, &mUpFbo,
                            &mVolumeFbo, &mVelocityFbo, &mTaaInputFbo, &mHistoryFbo[0], &mHistoryFbo[1]})
            *fbo = 0;
        for (GLuint* t : {&mSceneColor, &mSceneDepth, &mResolveColor, &mResolveDepth, &mAoTexture, &mBloomTexture[0],
                          &mBloomTexture[1], &mLowColor, &mUpColor, &mVolumeTexture, &mSceneVelocity,
                          &mVelocityTexture, &mTaaInput, &mHistory[0], &mHistory[1], &mWindowColor, &mUpscaledColor})
            if (*t) gpu::DeleteTexture(*t), *t = 0;
        mUpscalerReady = false;
        mWidth = mHeight = 0;
        mHistoryValid = false;
        return;
    }
    for (GLuint* fbo : {&mSceneFbo, &mResolveFbo, &mAoFbo, &mBloomFbo[0], &mBloomFbo[1], &mLowFbo, &mUpFbo, &mVolumeFbo,
                        &mVelocityFbo, &mTaaInputFbo, &mHistoryFbo[0], &mHistoryFbo[1]})
        if (*fbo) glDeleteFramebuffers(1, fbo), *fbo = 0;
    for (GLuint* t : {&mSceneColor, &mSceneDepth, &mResolveColor, &mResolveDepth, &mAoTexture, &mBloomTexture[0],
                      &mBloomTexture[1], &mLowColor, &mUpColor, &mVolumeTexture, &mSceneVelocity, &mVelocityTexture,
                      &mTaaInput, &mHistory[0], &mHistory[1]})
        if (*t) glDeleteTextures(1, t), *t = 0;
    mWidth = mHeight = 0;
    mHistoryValid = false;
}

bool PostProcess::MakeTargetsVulkan(int width, int height) {
    vk::Device& device = vk::GetDevice();
    constexpr VkFormat kHdr = VK_FORMAT_R16G16B16A16_SFLOAT, kVelocity = VK_FORMAT_R16G16_SFLOAT;
    const int halfW = std::max(1, width / 2), halfH = std::max(1, height / 2);
    bool complete = true;
    if (mSamples > 1) {   // drawn into, resolved as the scene's pass ends
        mSceneColor = device.CreateColorTarget(width, height, kHdr, mSamples);
        mSceneDepth = device.CreateDepthTarget(width, height, false, mSamples);
        complete &= mSceneColor && mSceneDepth;
        if (mTemporal) complete &= (mSceneVelocity = device.CreateColorTarget(width, height, kVelocity, mSamples)) != 0;
    }
    mResolveColor = mResolveFbo = VkTarget(kHdr, width, height);
    mResolveDepth = device.CreateDepthTarget(width, height, false);
    complete &= mResolveColor && mResolveDepth;
    if (mTemporal) {
        mVelocityTexture = mVelocityFbo = VkTarget(kVelocity, width, height, true);
        mTaaInput = mTaaInputFbo = VkTarget(kHdr, width, height);
        complete &= mVelocityTexture && mTaaInput;
        for (int i = 0; i < 2; ++i) complete &= (mHistory[i] = mHistoryFbo[i] = VkTarget(kHdr, width, height)) != 0;
    }
    complete &= (mAoTexture = mAoFbo = VkTarget(VK_FORMAT_R8_UNORM, halfW, halfH)) != 0;
    complete &= (mVolumeTexture = mVolumeFbo = VkTarget(kHdr, halfW, halfH)) != 0;
    for (int i = 0; i < 2; ++i)
        complete &= (mBloomTexture[i] = mBloomFbo[i] = VkTarget(kHdr, std::max(1, width / 4), std::max(1, height / 4))) != 0;
    mSceneFbo = mSceneColor ? mSceneColor : mResolveColor;   // a scene to draw into
    return complete;
}

bool PostProcess::MakeTargets(int width, int height) {
    Release();
    mWidth = width;
    mHeight = height;
    if (OnVulkan()) {
        if (!MakeTargetsVulkan(width, height)) {
            LogWarn("remastered look: the scene targets could not be made (%d x %d); original look", width, height);
            Release();
            return false;
        }
        LogInfo("remastered look: scene targets %d x %d, %s", width, height,
                mTemporal ? "temporal anti-aliasing" : (mSamples > 1 ? "4x multisampled" : "no smoothing"));
        return true;
    }
    // the scene: multisampled colour (16-bit float) and depth
    glGenTextures(1, &mSceneColor);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, mSceneColor);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, mSamples, GL_RGBA16F, width, height, GL_TRUE);
    glGenTextures(1, &mSceneDepth);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, mSceneDepth);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, mSamples, GL_DEPTH_COMPONENT24, width, height, GL_TRUE);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
    mSceneFbo = MakeFramebuffer(mSceneColor, mSceneDepth, GL_TEXTURE_2D_MULTISAMPLE);
    if (mTemporal) {   // milestone S.2: the velocity as the second draw buffer
        glGenTextures(1, &mSceneVelocity);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, mSceneVelocity);
        glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, mSamples, GL_RG16F, width, height, GL_TRUE);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, mSceneFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D_MULTISAMPLE, mSceneVelocity, 0);
        const GLenum buffers[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        glDrawBuffers(2, buffers);
    }
    bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (mTemporal) {
        mVelocityTexture = MakeTexture(GL_RG16F, GL_RG, GL_FLOAT, width, height, GL_NEAREST);
        mVelocityFbo = MakeFramebuffer(mVelocityTexture, 0, GL_TEXTURE_2D);
        complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        mTaaInput = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, width, height, GL_LINEAR);
        mTaaInputFbo = MakeFramebuffer(mTaaInput, 0, GL_TEXTURE_2D);
        complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        for (int i = 0; i < 2; ++i) {
            mHistory[i] = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, width, height, GL_LINEAR);
            mHistoryFbo[i] = MakeFramebuffer(mHistory[i], 0, GL_TEXTURE_2D);
            complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
    }
    // resolved copies
    mResolveColor = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, width, height, GL_LINEAR);
    mResolveDepth = MakeTexture(GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_FLOAT, width, height, GL_NEAREST);
    mResolveFbo = MakeFramebuffer(mResolveColor, mResolveDepth, GL_TEXTURE_2D);
    complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    // occlusion at half size, bloom at a quarter
    mAoTexture = MakeTexture(GL_R8, GL_RED, GL_UNSIGNED_BYTE, std::max(1, width / 2), std::max(1, height / 2), GL_LINEAR);
    mAoFbo = MakeFramebuffer(mAoTexture, 0, GL_TEXTURE_2D);
    complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    // milestone M.2: the light in the air, half size
    mVolumeTexture = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, std::max(1, width / 2), std::max(1, height / 2), GL_LINEAR);
    mVolumeFbo = MakeFramebuffer(mVolumeTexture, 0, GL_TEXTURE_2D);
    complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    for (int i = 0; i < 2; ++i) {
        mBloomTexture[i] = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, std::max(1, width / 4), std::max(1, height / 4), GL_LINEAR);
        mBloomFbo[i] = MakeFramebuffer(mBloomTexture[i], 0, GL_TEXTURE_2D);
        complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    gfx::BindTexture2D(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete) {
        LogWarn("remastered look: the scene buffers could not be made (%d x %d); original look", width, height);
        Release();
        return false;
    }
    LogInfo("remastered look: scene buffers %d x %d, %s", width, height,
            mTemporal ? "temporal anti-aliasing" : (mSamples > 1 ? "4x multisampled" : "no smoothing"));
    return true;
}

void PostProcess::MakeUpscaleTargets() {
    if (OnVulkan()) {
        for (GLuint* t : {&mLowColor, &mUpColor, &mWindowColor, &mUpscaledColor})
            if (*t) gpu::DeleteTexture(*t), *t = 0;
        mLowFbo = mUpFbo = 0;
        mUpscaleReady = mUpscalerReady = false;
        // the last pass reads gl_FragCoord as OpenGL does (row 0 at the bottom): a target, not the frame
        mWindowColor = VkTarget(VK_FORMAT_R8G8B8A8_UNORM, mOutWidth, mOutHeight);
        if (mUpscaler && mTemporal) {   // milestone S.4: also at the window's own size (it smooths the edges)
            mUpscaledColor = VkTarget(VK_FORMAT_R16G16B16A16_SFLOAT, mOutWidth, mOutHeight, false, true);
            mUpscalerReady = mUpscaledColor && mUpscaler->Prepare(mWidth, mHeight, mOutWidth, mOutHeight);
            mHistoryValid = false;
        }
        if (!mCanUpscale || (mOutWidth == mWidth && mOutHeight == mHeight)) return;
        if (!mTemporal) mLowColor = mLowFbo = VkTarget(VK_FORMAT_R16G16B16A16_SFLOAT, mWidth, mHeight);
        mUpColor = mUpFbo = VkTarget(VK_FORMAT_R16G16B16A16_SFLOAT, mOutWidth, mOutHeight, true);
        mUpscaleReady = mUpColor && (mTemporal || mLowColor);
        if (mUpscaleReady) LogInfo("FSR 1: the world at %d x %d, upscaled to %d x %d", mWidth, mHeight, mOutWidth, mOutHeight);
        else LogWarn("FSR 1: the upscaling targets could not be made; drawn at the window's size");
        return;
    }
    for (GLuint* fbo : {&mLowFbo, &mUpFbo})
        if (*fbo) glDeleteFramebuffers(1, fbo), *fbo = 0;
    for (GLuint* t : {&mLowColor, &mUpColor})
        if (*t) glDeleteTextures(1, t), *t = 0;
    mUpscaleReady = false;
    if (!mCanUpscale || (mOutWidth == mWidth && mOutHeight == mHeight)) return;
    // milestone S.2: with the temporal anti-aliasing EASU reads its history; the picture at the scene's size is not needed
    if (!mTemporal) mLowColor = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, mWidth, mHeight, GL_LINEAR);
    bool complete = true;
    if (mLowColor) {
        mLowFbo = MakeFramebuffer(mLowColor, 0, GL_TEXTURE_2D);
        complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    mUpColor = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, mOutWidth, mOutHeight, GL_NEAREST);
    mUpFbo = MakeFramebuffer(mUpColor, 0, GL_TEXTURE_2D);
    complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    gfx::BindTexture2D(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete) {
        LogWarn("FSR 1: the upscaling buffers could not be made; drawn at the window's size");
        for (GLuint* fbo : {&mLowFbo, &mUpFbo})
            if (*fbo) glDeleteFramebuffers(1, fbo), *fbo = 0;
        mUpscaleReady = false;
        return;
    }
    mUpscaleReady = true;
    LogInfo("FSR 1: the world at %d x %d, upscaled to %d x %d", mWidth, mHeight, mOutWidth, mOutHeight);
}

bool PostProcess::Begin(int width, int height, int samples, int outWidth, int outHeight, bool temporal) {
    if (width <= 0 || height <= 0) return false;
    samples = std::max(1, samples);
    temporal = temporal && mCanTemporal;
    if (temporal != mTemporal) {
        mTemporal = temporal;
        mWidth = 0;   // remade below
    }
    if (outWidth <= 0 || outHeight <= 0 || !mCanUpscale) outWidth = width, outHeight = height;
    if (samples != mSamples) {
        mSamples = samples;
        mWidth = 0;   // remade below
    }
    const bool sizeChanged = width != mWidth || height != mHeight || !mSceneFbo;
    if (sizeChanged && !MakeTargets(width, height)) return false;
    if (sizeChanged || outWidth != mOutWidth || outHeight != mOutHeight) {
        mOutWidth = outWidth;
        mOutHeight = outHeight;
        MakeUpscaleTargets();
    }
    BindScene();
    return true;
}

void PostProcess::BindScene() const {
    if (!OnVulkan()) {
        glBindFramebuffer(GL_FRAMEBUFFER, mSceneFbo);
        glViewport(0, 0, mWidth, mHeight);
        return;
    }
    // drawn on where it was (cleared by the renderer); multisampled: resolved into the single-sample targets
    vk::Device::TargetPass pass;
    if (mSamples > 1) {
        pass.color[0] = mSceneColor;
        pass.resolve[0] = mResolveColor;
        pass.depth = mSceneDepth;
        pass.depthResolve = mResolveDepth;
        if (mTemporal) pass.color[1] = mSceneVelocity, pass.resolve[1] = mVelocityTexture;
    } else {
        pass.color[0] = mResolveColor;
        pass.depth = mResolveDepth;
        if (mTemporal) pass.color[1] = mVelocityTexture;
    }
    vk::GetDevice().BeginTargetPass(pass);
}

void PostProcess::Fullscreen(ShaderProgram& program, GLuint framebuffer, int width, int height) {
    if (OnVulkan()) {   // into the colour target, or (0) the window's picture
        vk::Device::TargetPass pass;
        pass.color[0] = framebuffer ? framebuffer : mWindowColor;
        pass.clearColor = true;   // all of it is drawn
        vk::GetDevice().BeginTargetPass(pass);
        program.Use();
        gfx::DrawGenerated(3);
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, width, height);
    program.Use();
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void PostProcess::SetUpscaler(upscale::Kind kind) {
    if (!OnVulkan()) kind = upscale::Kind::None;
    if (kind == mUpscalerKind) return;
    mUpscalerKind = kind;
    mUpscaler.reset();
    if (kind != upscale::Kind::None) {
        mUpscaler = upscale::Create(kind);
        if (!mUpscaler) LogWarn("%s could not be started; Reborn's temporal anti-aliasing instead", upscale::Name(kind));
    }
    mOutWidth = mOutHeight = 0;   // its targets are made by the next Begin
}

int PostProcess::JitterPhases(int renderWidth, int outWidth) const {
    if (mUpscaler && mTemporal) return std::max(1, mUpscaler->JitterPhases(renderWidth, outWidth));
    return 8;
}

// milestone S.4: the composite (in mTaaInput), the depth and the velocity to the upscaler, its picture onto the frame
bool PostProcess::UpscaleExternal(const Mat4& projection) {
    upscale::Frame frame;
    frame.color = mTaaInput;
    frame.depth = mResolveDepth;
    frame.velocity = mVelocityTexture;
    frame.output = mUpscaledColor;
    frame.renderWidth = mWidth, frame.renderHeight = mHeight;
    frame.outWidth = mOutWidth, frame.outHeight = mOutHeight;
    frame.jitterX = mJitterX, frame.jitterY = mJitterY;
    frame.sharpness = 0.6f;   // its RCAS: as crisp as Reborn's TAA + RCAS
    // the velocity is (now - then) in UV; the upscalers want (then - now) in pixels
    frame.motionScaleX = -(float)mWidth, frame.motionScaleY = -(float)mHeight;
    // OpenGL's projection: m10 = (f + n) / (n - f), m14 = 2fn / (n - f), m5 = 1 / tan(fovY / 2)
    frame.cameraNear = projection.m[14] / (projection.m[10] - 1.f);
    frame.cameraFar = projection.m[14] / (projection.m[10] + 1.f);
    frame.fovY = 2.f * std::atan(1.f / projection.m[5]);
    const auto now = std::chrono::steady_clock::now();
    const float ms = std::chrono::duration<float, std::milli>(now - mLastFinish).count();
    frame.frameMs = (ms > 0.f && ms < 200.f) ? ms : 16.7f;
    mLastFinish = now;
    frame.reset = !mHistoryValid;
    frame.view = mView.m, frame.projection = mProjection.m;
    frame.viewProj = mViewProj.m, frame.prevViewProj = mPrevViewProj.m;
    if (!mUpscaler->Dispatch(frame)) return false;
    mHistoryValid = true;
    if (mUpscaler->Sharpens()) {
        vk::GetDevice().BlitToFrame(mUpscaledColor);
        return true;
    }
    // XeSS does not sharpen: FSR 1's RCAS as after Reborn's TAA, onto the window's picture
    gfx::ActiveTexture(0);
    gfx::BindTexture2D(mUpscaledColor);
    mRcas.Use();
    mRcas.Set("uInput", 0);
    mRcas.Set("uSharpness", std::exp2(-kTaaSharpenStops));
    Fullscreen(mRcas, 0, mOutWidth, mOutHeight);
    gfx::BindTexture2D(0);
    vk::GetDevice().BlitToFrame(mWindowColor);
    return true;
}

void PostProcess::Finish(const Mat4& projection, bool occlusion, bool glow, const ModernPost* modern) {
    if (modern && !mCanModern) modern = nullptr;
    if (!mSceneFbo) return;
    const bool vulkan = OnVulkan();
    // 1. resolve the multisampled scene (Vulkan: done as its pass ends)
    if (!vulkan) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, mSceneFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mResolveFbo);
    glBlitFramebuffer(0, 0, mWidth, mHeight, 0, 0, mWidth, mHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBlitFramebuffer(0, 0, mWidth, mHeight, 0, 0, mWidth, mHeight, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    if (mTemporal) {   // milestone S.2: and the velocity
        glReadBuffer(GL_COLOR_ATTACHMENT1);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mVelocityFbo);
        glBlitFramebuffer(0, 0, mWidth, mHeight, 0, 0, mWidth, mHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
    }
    }

    gfx::EnableDepthTest(false);
    gfx::EnableBlend(false);
    gfx::DepthMask(false);
    if (!vulkan) glBindVertexArray(mEmptyVao);
    const int halfW = std::max(1, mWidth / 2), halfH = std::max(1, mHeight / 2);
    const int quarterW = std::max(1, mWidth / 4), quarterH = std::max(1, mHeight / 4);

    // 2. ambient occlusion from the depth (switched off: none, a white picture)
    gfx::ActiveTexture(0);
    if (occlusion && modern) {   // Q.3: GTAO
        gfx::BindTexture2D(mResolveDepth);
        mGtao.Use();
        mGtao.Set("uDepth", 0);
        mGtao.Set("uProjection", projection.m[0], projection.m[5], projection.m[10], projection.m[14]);
        mGtao.Set("uRadius", kGtaoRadius);
        mGtao.Set("uSize", (float)halfW, (float)halfH, (float)mWidth, (float)mHeight);
        Fullscreen(mGtao, mAoFbo, halfW, halfH);
    } else if (occlusion) {
        gfx::BindTexture2D(mResolveDepth);
        mSsao.Use();
        mSsao.Set("uDepth", 0);
        mSsao.Set("uProjection", projection.m[0], projection.m[5], projection.m[10], projection.m[14]);
        mSsao.Set("uRadius", kAoRadius);
        mSsao.Set("uStrength", kAoStrength);
        Fullscreen(mSsao, mAoFbo, halfW, halfH);
    } else if (vulkan) {
        vk::Device::TargetPass white;
        white.color[0] = mAoTexture;
        white.clearColor = true;
        white.clear[0] = white.clear[1] = white.clear[2] = white.clear[3] = 1.f;
        vk::GetDevice().BeginTargetPass(white);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, mAoFbo);
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    // 3. bloom: the bright parts at a quarter size, blurred across and down, twice
    gfx::BindTexture2D(mResolveColor);
    if (glow) {
    mBright.Use();
    mBright.Set("uScene", 0);
    mBright.Set("uThreshold", modern ? 1.4f : kBloomThreshold);   // modern: linear light, lit windows reach 2 - 3
    mBright.Set("uTexel", 1.f / mWidth, 1.f / mHeight, 0.f, 0.f);
    Fullscreen(mBright, mBloomFbo[0], quarterW, quarterH);
    mBlur.Use();
    mBlur.Set("uSource", 0);
    for (int pass = 0; pass < 4; ++pass) {
        const bool across = pass % 2 == 0;
        gfx::BindTexture2D(mBloomTexture[pass % 2]);
        mBlur.Set("uStep", across ? 1.f / quarterW : 0.f, across ? 0.f : 1.f / quarterH, 0.f, 0.f);
        Fullscreen(mBlur, mBloomFbo[(pass + 1) % 2], quarterW, quarterH);
    }
    }

    // 3b. milestone M.2: the light in the air (modern looks, when there is haze to light)
    const bool air = modern && (modern->medium[0] > 0.f || modern->medium[1] > 0.f) && modern->medium[3] > 0.f;
    if (air) {
        gfx::ActiveTexture(0);
        gfx::BindTexture2D(mResolveDepth);
        gfx::ActiveTexture(1);
        gfx::BindTexture2D(modern->shadowMap);
        mVolume.Use();
        mVolume.Set("uDepth", 0);
        mVolume.Set("uShadowMap", 1);
        mVolume.Set("uInvViewProj", Inverse(modern->viewProj));
        mVolume.Set("uShadowViewProj", modern->shadowViewProj);
        mVolume.Set("uEye", modern->eye);
        mVolume.Set("uSunDirection", modern->sunDirection);
        mVolume.Set("uSunColor", modern->sunColor);
        mVolume.Set("uMedium", modern->medium[0], modern->medium[1], modern->medium[2], modern->medium[3]);
        mVolume.Set("uUseShadows", modern->shadowMap ? 1.f : 0.f);
        mVolume.Set("uLightCount", modern->lightCount);
        if (modern->lightCount > 0) {
            mVolume.SetArray4("uLightPosition", modern->lightPosition, modern->lightCount);
            mVolume.SetArray4("uLightColor", modern->lightColor, modern->lightCount);
        }
        Fullscreen(mVolume, mVolumeFbo, halfW, halfH);
        gfx::BindTexture2D(0);
    }

    // 4. composite onto the window
    gfx::ActiveTexture(0);
    gfx::BindTexture2D(mResolveColor);
    gfx::ActiveTexture(1);
    gfx::BindTexture2D(mAoTexture);
    gfx::ActiveTexture(2);
    gfx::BindTexture2D(mBloomTexture[0]);
    gfx::ActiveTexture(3);
    gfx::BindTexture2D(mResolveDepth);
    ShaderProgram& composite = modern ? mCompositeModern : mComposite;
    composite.Use();
    composite.Set("uScene", 0);
    composite.Set("uAo", 1);
    composite.Set("uBloom", 2);
    composite.Set("uDepth", 3);
    composite.Set("uBloomStrength", glow ? (modern ? 0.35f : kBloomStrength) : 0.f);
    composite.Set("uAoTexel", 1.f / halfW, 1.f / halfH, 0.f, 0.f);
    if (modern) {
        gfx::ActiveTexture(4);
        gfx::BindTexture2D(mVolumeTexture);
        composite.Set("uVolume", 4);
        composite.Set("uVolumeOn", air ? 1.f : 0.f);
        composite.Set("uViewProj", modern->viewProj);
        composite.Set("uInvViewProj", Inverse(modern->viewProj));
        composite.Set("uEye", modern->eye);
        composite.Set("uExposure", modern->exposure);
        composite.Set("uGrade", modern->grade);
        composite.Set("uProjection", projection.m[0], projection.m[5], projection.m[10], projection.m[14]);
        composite.Set("uAoStrength", occlusion ? kGtaoStrength : 0.f);
    }
    const bool upscale = Upscaling();
    Fullscreen(composite, mTemporal ? mTaaInputFbo : upscale ? mLowFbo : 0, mWidth, mHeight);
    GLuint picture = mLowColor;   // what EASU upscales
    if (mTemporal && mUpscalerReady && UpscaleExternal(projection)) {   // milestone S.4
        for (int unit : {4, 3, 2, 1, 0}) {
            gfx::ActiveTexture(unit);
            gfx::BindTexture2D(0);
        }
        gfx::DepthMask(true);
        gfx::EnableDepthTest(true);
        return;
    }
    if (mTemporal) {
        // 4b. milestone S.2: the new frame into the history, then sharpened onto the window (or upscaled first)
        const int next = 1 - mHistoryIndex;
        gfx::ActiveTexture(0);
        gfx::BindTexture2D(mTaaInput);
        gfx::ActiveTexture(1);
        gfx::BindTexture2D(mHistory[mHistoryIndex]);
        gfx::ActiveTexture(2);
        gfx::BindTexture2D(mVelocityTexture);
        gfx::ActiveTexture(3);
        gfx::BindTexture2D(mResolveDepth);
        mTaa.Use();
        mTaa.Set("uCurrent", 0);
        mTaa.Set("uHistory", 1);
        mTaa.Set("uVelocity", 2);
        mTaa.Set("uDepth", 3);
        mTaa.Set("uTexel", 1.f / mWidth, 1.f / mHeight, (float)mWidth, (float)mHeight);
        mTaa.Set("uReset", mHistoryValid ? 0.f : 1.f);
        Fullscreen(mTaa, mHistoryFbo[next], mWidth, mHeight);
        mHistoryIndex = next;
        mHistoryValid = true;
        picture = mHistory[next];
        if (!upscale) {
            gfx::ActiveTexture(0);
            gfx::BindTexture2D(picture);
            mRcas.Use();
            mRcas.Set("uInput", 0);
            mRcas.Set("uSharpness", std::exp2(-kTaaSharpenStops));
            Fullscreen(mRcas, 0, mWidth, mHeight);
        }
    }
    if (upscale) {
        // 5. FSR 1 (milestone G.8): EASU to the window's size, RCAS sharpens onto the window. Constants as
        // FsrEasuCon(viewport = input = scene size, output = window size) and FsrRcasCon(0.5 stops)
        const float inW = (float)mWidth, inH = (float)mHeight, outW = (float)mOutWidth, outH = (float)mOutHeight;
        gfx::ActiveTexture(0);
        gfx::BindTexture2D(picture);
        mEasu.Use();
        mEasu.Set("uInput", 0);
        mEasu.Set("uCon0", inW / outW, inH / outH, 0.5f * inW / outW - 0.5f, 0.5f * inH / outH - 0.5f);
        mEasu.Set("uCon1", 1.f / inW, 1.f / inH, 1.f / inW, -1.f / inH);
        mEasu.Set("uCon2", -1.f / inW, 2.f / inH, 1.f / inW, 2.f / inH);
        mEasu.Set("uCon3", 0.f, 4.f / inH, 0.f, 0.f);
        Fullscreen(mEasu, mUpFbo, mOutWidth, mOutHeight);
        gfx::BindTexture2D(mUpColor);
        mRcas.Use();
        mRcas.Set("uInput", 0);
        mRcas.Set("uSharpness", std::exp2(-0.5f));   // a little softer than AMD's 0.2 stops: the original's
                                                      // textures are already crisp
        Fullscreen(mRcas, 0, mOutWidth, mOutHeight);
    }
    for (int unit : {4, 3, 2, 1, 0}) {
        gfx::ActiveTexture(unit);
        gfx::BindTexture2D(0);
    }
    if (vulkan) vk::GetDevice().BlitToFrame(mWindowColor);   // then back to the frame (the interface on top)
    else glBindVertexArray(0);
    gfx::DepthMask(true);
    gfx::EnableDepthTest(true);
}

}  // namespace reborn

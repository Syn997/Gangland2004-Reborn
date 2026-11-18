// render/post_process.cpp - see post_process.h
#include "render/post_process.h"

#include "core/log.h"
#include "render/shader_sources.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

constexpr float kAoRadius = 0.7f;        // metres around a point that can close it in
constexpr float kAoStrength = 0.75f;     // how dark a fully closed-in corner gets (1 = black)
constexpr float kBloomThreshold = 0.8f;  // brightness (0..1 scene whites) where the glow starts
constexpr float kBloomStrength = 0.5f;

GLuint MakeTexture(GLenum internalFormat, GLenum format, GLenum type, int width, int height, GLenum filter) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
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
    glGenVertexArrays(1, &mEmptyVao);   // the full-screen triangle comes from gl_VertexID
    return true;
}

void PostProcess::Release() {
    for (GLuint* fbo : {&mSceneFbo, &mResolveFbo, &mAoFbo, &mBloomFbo[0], &mBloomFbo[1], &mLowFbo, &mUpFbo})
        if (*fbo) glDeleteFramebuffers(1, fbo), *fbo = 0;
    for (GLuint* t : {&mSceneColor, &mSceneDepth, &mResolveColor, &mResolveDepth, &mAoTexture, &mBloomTexture[0],
                      &mBloomTexture[1], &mLowColor, &mUpColor})
        if (*t) glDeleteTextures(1, t), *t = 0;
    mWidth = mHeight = 0;
}

bool PostProcess::MakeTargets(int width, int height) {
    Release();
    mWidth = width;
    mHeight = height;
    // the scene: multisampled colour (16-bit float) and depth
    glGenTextures(1, &mSceneColor);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, mSceneColor);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, mSamples, GL_RGBA16F, width, height, GL_TRUE);
    glGenTextures(1, &mSceneDepth);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, mSceneDepth);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, mSamples, GL_DEPTH_COMPONENT24, width, height, GL_TRUE);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
    mSceneFbo = MakeFramebuffer(mSceneColor, mSceneDepth, GL_TEXTURE_2D_MULTISAMPLE);
    bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    // resolved copies
    mResolveColor = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, width, height, GL_LINEAR);
    mResolveDepth = MakeTexture(GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_FLOAT, width, height, GL_NEAREST);
    mResolveFbo = MakeFramebuffer(mResolveColor, mResolveDepth, GL_TEXTURE_2D);
    complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    // occlusion at half size, bloom at a quarter
    mAoTexture = MakeTexture(GL_R8, GL_RED, GL_UNSIGNED_BYTE, std::max(1, width / 2), std::max(1, height / 2), GL_LINEAR);
    mAoFbo = MakeFramebuffer(mAoTexture, 0, GL_TEXTURE_2D);
    complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    for (int i = 0; i < 2; ++i) {
        mBloomTexture[i] = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, std::max(1, width / 4), std::max(1, height / 4), GL_LINEAR);
        mBloomFbo[i] = MakeFramebuffer(mBloomTexture[i], 0, GL_TEXTURE_2D);
        complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete) {
        LogWarn("remastered look: the scene buffers could not be made (%d x %d); original look", width, height);
        Release();
        return false;
    }
    LogInfo("remastered look: scene buffers %d x %d, %dx multisampled", width, height, mSamples);
    return true;
}

void PostProcess::MakeUpscaleTargets() {
    for (GLuint* fbo : {&mLowFbo, &mUpFbo})
        if (*fbo) glDeleteFramebuffers(1, fbo), *fbo = 0;
    for (GLuint* t : {&mLowColor, &mUpColor})
        if (*t) glDeleteTextures(1, t), *t = 0;
    if (!mCanUpscale || (mOutWidth == mWidth && mOutHeight == mHeight)) return;
    mLowColor = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, mWidth, mHeight, GL_LINEAR);
    mLowFbo = MakeFramebuffer(mLowColor, 0, GL_TEXTURE_2D);
    bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    mUpColor = MakeTexture(GL_RGBA16F, GL_RGBA, GL_FLOAT, mOutWidth, mOutHeight, GL_NEAREST);
    mUpFbo = MakeFramebuffer(mUpColor, 0, GL_TEXTURE_2D);
    complete &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete) {
        LogWarn("FSR 1: the upscaling buffers could not be made; drawn at the window's size");
        for (GLuint* fbo : {&mLowFbo, &mUpFbo})
            if (*fbo) glDeleteFramebuffers(1, fbo), *fbo = 0;
        return;
    }
    LogInfo("FSR 1: the world at %d x %d, upscaled to %d x %d", mWidth, mHeight, mOutWidth, mOutHeight);
}

bool PostProcess::Begin(int width, int height, int samples, int outWidth, int outHeight) {
    if (width <= 0 || height <= 0) return false;
    samples = std::max(1, samples);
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
    glBindFramebuffer(GL_FRAMEBUFFER, mSceneFbo);
    glViewport(0, 0, width, height);
    return true;
}

void PostProcess::Fullscreen(ShaderProgram& program, GLuint framebuffer, int width, int height) {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, width, height);
    program.Use();
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void PostProcess::Finish(const Mat4& projection, bool occlusion, bool glow) {
    if (!mSceneFbo) return;
    // 1. resolve the multisampled scene
    glBindFramebuffer(GL_READ_FRAMEBUFFER, mSceneFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mResolveFbo);
    glBlitFramebuffer(0, 0, mWidth, mHeight, 0, 0, mWidth, mHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBlitFramebuffer(0, 0, mWidth, mHeight, 0, 0, mWidth, mHeight, GL_DEPTH_BUFFER_BIT, GL_NEAREST);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glBindVertexArray(mEmptyVao);
    const int halfW = std::max(1, mWidth / 2), halfH = std::max(1, mHeight / 2);
    const int quarterW = std::max(1, mWidth / 4), quarterH = std::max(1, mHeight / 4);

    // 2. ambient occlusion from the depth (switched off: none, a white picture)
    glActiveTexture(GL_TEXTURE0);
    if (occlusion) {
        glBindTexture(GL_TEXTURE_2D, mResolveDepth);
        mSsao.Use();
        mSsao.Set("uDepth", 0);
        mSsao.Set("uProjection", projection.m[0], projection.m[5], projection.m[10], projection.m[14]);
        mSsao.Set("uRadius", kAoRadius);
        mSsao.Set("uStrength", kAoStrength);
        Fullscreen(mSsao, mAoFbo, halfW, halfH);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, mAoFbo);
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    // 3. bloom: the bright parts at a quarter size, blurred across and down, twice
    glBindTexture(GL_TEXTURE_2D, mResolveColor);
    if (glow) {
    mBright.Use();
    mBright.Set("uScene", 0);
    mBright.Set("uThreshold", kBloomThreshold);
    mBright.Set("uTexel", 1.f / mWidth, 1.f / mHeight, 0.f, 0.f);
    Fullscreen(mBright, mBloomFbo[0], quarterW, quarterH);
    mBlur.Use();
    mBlur.Set("uSource", 0);
    for (int pass = 0; pass < 4; ++pass) {
        const bool across = pass % 2 == 0;
        glBindTexture(GL_TEXTURE_2D, mBloomTexture[pass % 2]);
        mBlur.Set("uStep", across ? 1.f / quarterW : 0.f, across ? 0.f : 1.f / quarterH, 0.f, 0.f);
        Fullscreen(mBlur, mBloomFbo[(pass + 1) % 2], quarterW, quarterH);
    }
    }

    // 4. composite onto the window
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, mResolveColor);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, mAoTexture);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, mBloomTexture[0]);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, mResolveDepth);
    mComposite.Use();
    mComposite.Set("uScene", 0);
    mComposite.Set("uAo", 1);
    mComposite.Set("uBloom", 2);
    mComposite.Set("uDepth", 3);
    mComposite.Set("uBloomStrength", glow ? kBloomStrength : 0.f);
    mComposite.Set("uAoTexel", 1.f / halfW, 1.f / halfH, 0.f, 0.f);
    const bool upscale = Upscaling();
    Fullscreen(mComposite, upscale ? mLowFbo : 0, mWidth, mHeight);
    if (upscale) {
        // 5. FSR 1 (milestone G.8): EASU to the window's size, RCAS sharpens onto the window. Constants as
        // FsrEasuCon(viewport = input = scene size, output = window size) and FsrRcasCon(0.5 stops)
        const float inW = (float)mWidth, inH = (float)mHeight, outW = (float)mOutWidth, outH = (float)mOutHeight;
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, mLowColor);
        mEasu.Use();
        mEasu.Set("uInput", 0);
        mEasu.Set("uCon0", inW / outW, inH / outH, 0.5f * inW / outW - 0.5f, 0.5f * inH / outH - 0.5f);
        mEasu.Set("uCon1", 1.f / inW, 1.f / inH, 1.f / inW, -1.f / inH);
        mEasu.Set("uCon2", -1.f / inW, 2.f / inH, 1.f / inW, 2.f / inH);
        mEasu.Set("uCon3", 0.f, 4.f / inH, 0.f, 0.f);
        Fullscreen(mEasu, mUpFbo, mOutWidth, mOutHeight);
        glBindTexture(GL_TEXTURE_2D, mUpColor);
        mRcas.Use();
        mRcas.Set("uInput", 0);
        mRcas.Set("uSharpness", std::exp2(-0.5f));   // a little softer than AMD's 0.2 stops: the original's
                                                      // textures are already crisp
        Fullscreen(mRcas, 0, mOutWidth, mOutHeight);
    }
    for (GLenum unit : {GL_TEXTURE3, GL_TEXTURE2, GL_TEXTURE1, GL_TEXTURE0}) {
        glActiveTexture(unit);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

}  // namespace reborn

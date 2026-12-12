// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/post/post_process.h - The remastered look (milestone G.6): the world into an HDR buffer, then light
// =====================================================================================================
//  With Look = Remaster (OpenGL 4.5+) the renderer draws the world into this stage's scene buffer instead of
//  the window, then Finish() puts it on the window:
//
//      scene       RGBA16F + depth, 4x multisampled (smooth edges)
//      resolve     to single-sample colour and depth textures
//      ssao        half size: how much of the half sphere around each point is closed in by what is near
//                  (corners, the foot of a wall, under a car); 12 samples, 0.7 m, depth only
//      bloom       quarter size: what is brighter than the scene's whites (lamp heads, their pools of light,
//                  lit windows at night, muzzle flashes, fires), blurred twice
//      composite   colour x ambient occlusion + bloom, onto the window (the UI is drawn after it)
//      fsr         milestone G.8: when the world is drawn smaller than the window (Render scale), the composite goes
//                  into a picture of that size, FSR 1's EASU upscales it to the window size and RCAS sharpens it
//                  onto the window; the UI is drawn after it at the full size
//
//  Milestone S.3b, on Vulkan: the same passes into targets of the device (render/backend/vk/vk_device.h); the
//  texture fields hold the device's ids and a framebuffer field the id of the colour target it draws into. The
//  multisampled scene resolves as its pass ends; the last pass draws into a picture of the window's size that is
//  copied onto the frame.
//
//  The original's colours are kept: no tone curve, no colour grade - only the occlusion darkens and the
//  bloom adds. The HUD portraits and the shop's models are drawn without it.
//
//  Milestone M.2 / M.4, the modern looks (ModernPost): the scene is linear light and its alpha says how much an
//  opaque surface mirrors; then
//      volume      half size: the light in the air - the sun through the shadow map (shafts) and the lamps, along
//                  each view ray through the haze and the ground fog
//      composite   occlusion, reflections in the wet (screen space), the light in the air, bloom, exposure and the
//                  tone curve (Modern: the original's mood with a soft shoulder; Cinematic: ACES and a film grade)
//
//  Milestone S.2, temporal anti-aliasing (modern looks, instead of the 4x multisampling): the scene gets a second
//  colour buffer, the velocity (how far each point moved on the screen since the last frame, written by the world's
//  shaders). The camera is jittered by less than a pixel every frame (Renderer::Draw); after the composite
//      taa         the new picture blended into the history of the earlier ones (shaders/post/taa.frag)
//      rcas        sharpened onto the window (FSR 1's RCAS) - or EASU upscales the result first (Render scale)
//
//  Milestone S.4, on Vulkan: an upscaler of a GPU maker (render/upscale/upscaler.h: FSR 3, DLSS, XeSS) can take the
//  place of taa / easu / rcas: it gets the composite, the depth and the velocity at the scene's size and writes the
//  smoothed picture at the window's size, which is copied onto the frame. If it fails, Reborn's TAA does the frame.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/backend/gl/gl_api.h"
#include "render/shader_program.h"
#include "render/upscale/upscaler.h"

#include <chrono>
#include <memory>

namespace reborn {

/// What the modern looks' passes need of the frame (milestone M.2).
struct ModernPost {
    int grade = 1;                     // 1 modern, 2 cinematic
    Mat4 viewProj = Mat4::Identity();  // the camera's (the scene's size)
    Vec3 eye;
    GLuint shadowMap = 0;              // the sun's (compare texture); 0 = no shadows
    Mat4 shadowViewProj = Mat4::Identity();
    Vec3 sunDirection{0, -1, 0}, sunColor;   // linear
    float medium[4] = {0, 0, 5, 1};    // haze per metre, ground fog, its height, strength
    int lightCount = 0;                // the nearest lamps (for their halos)
    float lightPosition[64] = {}, lightColor[64] = {};
    float exposure = 1.f;
};

class PostProcess {
public:
    PostProcess() = default;
    ~PostProcess();
    PostProcess(const PostProcess&) = delete;
    PostProcess& operator=(const PostProcess&) = delete;

    /// Builds the shaders. False if the driver cannot (the renderer then keeps the original look).
    bool Init();
    /// Binds the scene buffer of this size (made or resized as needed) as the target of the world. `outWidth` /
    /// `outHeight`: the window; larger than the scene = upscaled with FSR 1 (0 = the same size).
    bool Begin(int width, int height, int samples = kSamples, int outWidth = 0, int outHeight = 0, bool temporal = false);
    /// Temporal anti-aliasing could be built (milestone S.2).
    bool CanTemporal() const { return mCanTemporal; }
    /// The history is not used in the next frame (a new level, a jump of the camera).
    void ResetHistory() { mHistoryValid = false; }
    /// FSR 1 could be built (OpenGL 4.0 textureGather).
    bool CanUpscale() const { return mCanUpscale; }
    /// Resolves, adds occlusion and bloom, and draws the result onto the window (framebuffer 0).
    /// `projection` is the camera's (for rebuilding positions from depth).
    /// `occlusion` / `glow`: the effects switched on (milestone G.7: one setting each).
    void Finish(const Mat4& projection, bool occlusion = true, bool glow = true, const ModernPost* modern = nullptr);

    static constexpr int kSamples = 4;

    /// Milestone S.4: the upscaler that replaces Reborn's TAA (Vulkan, temporal frames); Kind::None = Reborn's own.
    /// Made when the kind changes; one that cannot be made leaves Reborn's TAA.
    void SetUpscaler(upscale::Kind kind);
    /// How many jitter positions the camera should cycle through (8 for Reborn's TAA).
    int JitterPhases(int renderWidth, int outWidth) const;
    /// This frame's camera offset in pixels of the scene (as Renderer::Draw moved the projection).
    void SetJitter(float x, float y) { mJitterX = x, mJitterY = y; }
    /// This frame's camera without the jitter, and the last frame's view x projection (DLSS wants them).
    void SetCamera(const Mat4& view, const Mat4& projection, const Mat4& viewProj, const Mat4& prevViewProj) {
        mView = view, mProjection = projection, mViewProj = viewProj, mPrevViewProj = prevViewProj;
    }

private:
    void Release();
    bool MakeTargets(int width, int height);
    bool MakeTargetsVulkan(int width, int height);
    void Fullscreen(ShaderProgram& program, GLuint framebuffer, int width, int height);

    ShaderProgram mSsao, mBright, mBlur, mComposite, mEasu, mRcas;
    ShaderProgram mVolume, mCompositeModern;   // milestone M.2
    ShaderProgram mGtao;                       // Q.3: the modern look's occlusion
    ShaderProgram mTaa;                        // milestone S.2
    bool mCanTemporal = false, mTemporal = false, mHistoryValid = false;
    GLuint mSceneVelocity = 0;                         // multisampled like the scene: attachment 1 while temporal
    GLuint mVelocityFbo = 0, mVelocityTexture = 0;     // resolved
    GLuint mTaaInputFbo = 0, mTaaInput = 0;            // the composite
    GLuint mHistoryFbo[2] = {0, 0}, mHistory[2] = {0, 0};
    int mHistoryIndex = 0;
    bool mCanModern = false;
    GLuint mVolumeFbo = 0, mVolumeTexture = 0;   // half size
public:
    bool CanModern() const { return mCanModern; }
    /// Binds the scene buffer again (after drawing elsewhere in the middle of the scene: the lamps' shadows).
    void BindScene() const;
private:
    bool mCanUpscale = false;
    int mOutWidth = 0, mOutHeight = 0;
    GLuint mLowFbo = 0, mLowColor = 0;    // the composite at the scene's size (upscaled from)
    GLuint mUpFbo = 0, mUpColor = 0;      // EASU's result at the window's size (sharpened from)
    GLuint mWindowColor = 0;              // Vulkan: the last pass, copied onto the frame (as OpenGL's framebuffer 0)
    // milestone S.4
    upscale::Kind mUpscalerKind = upscale::Kind::None;
    std::unique_ptr<upscale::Upscaler> mUpscaler;
    GLuint mUpscaledColor = 0;            // its output at the window's size (a storage image)
    bool mUpscalerReady = false;
    float mJitterX = 0.f, mJitterY = 0.f;
    Mat4 mView = Mat4::Identity(), mProjection = Mat4::Identity(), mViewProj = Mat4::Identity(),
         mPrevViewProj = Mat4::Identity();
    std::chrono::steady_clock::time_point mLastFinish{};
    bool UpscaleExternal(const Mat4& projection);
    bool mUpscaleReady = false;
    bool Upscaling() const { return mUpscaleReady && (mOutWidth != mWidth || mOutHeight != mHeight); }
    void MakeUpscaleTargets();
    GLuint mEmptyVao = 0;
    int mWidth = 0, mHeight = 0, mSamples = kSamples;
    GLuint mSceneFbo = 0, mSceneColor = 0, mSceneDepth = 0;         // multisampled
    GLuint mResolveFbo = 0, mResolveColor = 0, mResolveDepth = 0;   // single sample
    GLuint mAoFbo = 0, mAoTexture = 0;                              // half size
    GLuint mBloomFbo[2] = {0, 0}, mBloomTexture[2] = {0, 0};        // quarter size, ping-pong
};

}  // namespace reborn

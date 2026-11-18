// =====================================================================================================
//  render/post_process.h - The remastered look (milestone G.6): the world into an HDR buffer, then light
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
//  The original's colours are kept: no tone curve, no colour grade - only the occlusion darkens and the
//  bloom adds. The HUD portraits and the shop's models are drawn without it.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/gl_api.h"
#include "render/shader.h"

namespace reborn {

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
    bool Begin(int width, int height, int samples = kSamples, int outWidth = 0, int outHeight = 0);
    /// FSR 1 could be built (OpenGL 4.0 textureGather).
    bool CanUpscale() const { return mCanUpscale; }
    /// Resolves, adds occlusion and bloom, and draws the result onto the window (framebuffer 0).
    /// `projection` is the camera's (for rebuilding positions from depth).
    /// `occlusion` / `glow`: the effects switched on (milestone G.7: one setting each).
    void Finish(const Mat4& projection, bool occlusion = true, bool glow = true);

    static constexpr int kSamples = 4;

private:
    void Release();
    bool MakeTargets(int width, int height);
    void Fullscreen(ShaderProgram& program, GLuint framebuffer, int width, int height);

    ShaderProgram mSsao, mBright, mBlur, mComposite, mEasu, mRcas;
    bool mCanUpscale = false;
    int mOutWidth = 0, mOutHeight = 0;
    GLuint mLowFbo = 0, mLowColor = 0;    // the composite at the scene's size (upscaled from)
    GLuint mUpFbo = 0, mUpColor = 0;      // EASU's result at the window's size (sharpened from)
    bool Upscaling() const { return mLowFbo && (mOutWidth != mWidth || mOutHeight != mHeight); }
    void MakeUpscaleTargets();
    GLuint mEmptyVao = 0;
    int mWidth = 0, mHeight = 0, mSamples = kSamples;
    GLuint mSceneFbo = 0, mSceneColor = 0, mSceneDepth = 0;         // multisampled
    GLuint mResolveFbo = 0, mResolveColor = 0, mResolveDepth = 0;   // single sample
    GLuint mAoFbo = 0, mAoTexture = 0;                              // half size
    GLuint mBloomFbo[2] = {0, 0}, mBloomTexture[2] = {0, 0};        // quarter size, ping-pong
};

}  // namespace reborn

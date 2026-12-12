// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/upscale/upscaler.h - The vendors' temporal upscalers on Vulkan (milestone S.4)
// =====================================================================================================
//  In the modern look with temporal smoothing the world is drawn with a jittered camera and writes how far each
//  point moved (milestone S.2). Reborn's own TAA (shaders/post/taa.frag) and FSR 1 turn that into the window's
//  picture; an upscaler here does the same job instead, from the same inputs:
//
//      colour      the composite at the render size (tone mapped)
//      depth       the scene's depth (0 near .. 1 far, as OpenGL's window depth)
//      velocity    texture coordinates, this frame minus the last (render size)
//      jitter      the camera's sub-pixel offset this frame, in pixels
//
//  and writes the picture at the window's size. Each one is a library of its vendor, loaded at run time from the
//  exe's folder; a PC without it keeps Reborn's TAA:
//
//      FSR 3.1     amd_fidelityfx_vk.dll   AMD FidelityFX API; built from the MIT-licensed SDK 1.1.4
//                                          (tools/build_fsr3.ps1) and shipped with Reborn
//      XeSS        libxess.dll             Intel's (binary only): used when the player put it there, not shipped;
//                                          it needs extensions and features switched on as the device is made
//                                          (render/upscale/vk_requirements.h)
//      DLSS        sl.*.dll, nvngx_dlss.dll  NVIDIA's (binary only) through Streamline: the same; Vulkan is taken
//                                          through Streamline's interposer when it is there
//
//  The pictures' rows are OpenGL's (row 0 at the bottom); an upscaler sees the world upside down, which changes
//  nothing for it as long as the jitter and the motion are given in the same rows.
// =====================================================================================================
#pragma once

#include <cstdint>
#include <memory>

namespace reborn::upscale {

enum class Kind { None = 0, Fsr3 = 1, Dlss = 2, Xess = 3 };   // None: Reborn's own TAA (+ FSR 1)

const char* Name(Kind kind);

/// One frame's inputs (device texture ids, see render/backend/vk/vk_device.h).
struct Frame {
    uint32_t color = 0, depth = 0, velocity = 0, output = 0;
    int renderWidth = 0, renderHeight = 0, outWidth = 0, outHeight = 0;
    float jitterX = 0.f, jitterY = 0.f;             // pixels, as the camera was moved
    float motionScaleX = 0.f, motionScaleY = 0.f;   // velocity x this = pixels from this frame to the last
    float cameraNear = 0.1f, cameraFar = 1000.f, fovY = 1.f;   // fovY in radians
    float frameMs = 16.7f;
    float sharpness = 0.5f;                         // 0 none .. 1 most
    bool reset = false;                             // nothing of the last frames is used
    // the camera, OpenGL's matrices (column-major, clip space -1 .. 1), without the jitter (DLSS wants them)
    const float* view = nullptr;
    const float* projection = nullptr;
    const float* viewProj = nullptr;
    const float* prevViewProj = nullptr;            // the last frame's
};

class Upscaler {
public:
    virtual ~Upscaler() = default;
    virtual Kind GetKind() const = 0;
    /// It sharpens its picture itself (else Reborn's RCAS does, as after its TAA).
    virtual bool Sharpens() const { return true; }
    /// Ready for this render and output size (made again when they change).
    virtual bool Prepare(int renderWidth, int renderHeight, int outWidth, int outHeight) = 0;
    /// How many jitter positions the camera cycles through at this ratio.
    virtual int JitterPhases(int renderWidth, int outWidth) const = 0;
    /// Recorded into the frame's command buffer (outside any pass); false: nothing was done.
    virtual bool Dispatch(const Frame& frame) = 0;
};

/// This PC can use it: Vulkan runs and the vendor's library is in the exe's folder.
bool Available(Kind kind);
/// Null where it is not available or could not start.
std::unique_ptr<Upscaler> Create(Kind kind);

// the implementations (one file each)
std::unique_ptr<Upscaler> CreateFsr3();
bool Fsr3Available();
std::unique_ptr<Upscaler> CreateXess();
bool XessAvailable();
std::unique_ptr<Upscaler> CreateDlss();
bool DlssAvailable();

}  // namespace reborn::upscale

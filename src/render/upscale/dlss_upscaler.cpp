// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/upscale/dlss_upscaler.cpp - NVIDIA DLSS through Streamline on Vulkan (milestone S.4)
// =====================================================================================================
//  DLSS comes as NVIDIA's closed libraries: Streamline's sl.interposer.dll, sl.common.dll, sl.dlss.dll and the
//  model nvngx_dlss.dll. Reborn does not ship them; when the player has put them next to the exe (and the interposer
//  carries NVIDIA's signature), Streamline is started before anything of Vulkan and Vulkan's functions are taken
//  through its vkGetInstanceProcAddr: it then adds what DLSS needs to the instance and the device (extensions,
//  features, a queue) and follows the swap chain and the presents, as its "manual hooking" guide describes. No
//  updates are downloaded (OTA off).
//
//  Each frame: a frame token, the camera's constants, the options (mode from the render scale's ratio, output size),
//  the four images tagged in the layouts they are in, then the evaluation into the frame's command buffer. The
//  device binds everything again after it (BeginExternal).
// =====================================================================================================
#ifdef _WIN32   // the vendor's library is a Windows DLL; other systems: upscalers_unavailable.cpp

#include "render/backend/vk/vk_api.h"   // first: the Vulkan declarations without prototypes

#include "render/upscale/upscaler.h"
#include "render/upscale/vk_requirements.h"

#include "core/log.h"
#include "core/math_types.h"
#include "render/backend/vk/vk_device.h"

#include <sl.h>
#include <sl_dlss.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <sl_security.h>

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>

namespace reborn::upscale {

namespace {

namespace fs = std::filesystem;

// Reborn's own id for Streamline / NGX (an application without an id from NVIDIA names its project)
constexpr const char* kProjectId = "7d4f2b1e-58c3-4a6e-9f0d-2e61b8a4c935";

struct Streamline {
    void* handle = nullptr;
    bool started = false;     // slInit succeeded; Vulkan goes through the interposer
    bool supported = false;   // DLSS runs on the device that was made
    PFun_slInit* init = nullptr;
    PFun_slShutdown* shutdown = nullptr;
    PFun_slIsFeatureSupported* isFeatureSupported = nullptr;
    PFun_slGetFeatureFunction* getFeatureFunction = nullptr;
    PFun_slGetNewFrameToken* newFrameToken = nullptr;
    PFun_slSetConstants* setConstants = nullptr;
    PFun_slSetTagForFrame* setTagForFrame = nullptr;
    PFun_slEvaluateFeature* evaluateFeature = nullptr;
    PFun_slFreeResources* freeResources = nullptr;
    PFun_slDLSSSetOptions* setOptions = nullptr;
    PFun_slDLSSGetOptimalSettings* optimalSettings = nullptr;
    std::wstring folder;      // the exe's, where the plugins are
};

Streamline& Sl() {
    static Streamline sl;
    return sl;
}

void Message(sl::LogType type, const char* message) {
    std::string text = message ? message : "";
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    if (type == sl::LogType::eError) LogWarn("Streamline: %s", text.c_str());
    else if (type == sl::LogType::eWarn) LogInfo("Streamline: %s", text.c_str());
}

template <typename F>
bool Take(void* handle, F*& function, const char* name) {
    function = reinterpret_cast<F*>(SDL_LoadFunction(handle, name));
    return function != nullptr;
}

// row-major for Streamline: OpenGL's column-major array read as rows is the transpose (the row-vector form)
sl::float4x4 ToSl(const Mat4& m) {
    sl::float4x4 out;
    for (int r = 0; r < 4; ++r) out.setRow(r, sl::float4(m.m[r * 4 + 0], m.m[r * 4 + 1], m.m[r * 4 + 2], m.m[r * 4 + 3]));
    return out;
}

Mat4 FromArray(const float* a) {
    Mat4 m = Mat4::Identity();
    if (a) std::memcpy(m.m, a, sizeof(m.m));
    return m;
}

sl::DLSSMode ModeFor(float ratio) {
    if (ratio < 1.15f) return sl::DLSSMode::eDLAA;
    if (ratio < 1.6f) return sl::DLSSMode::eMaxQuality;          // 1.5
    if (ratio < 1.85f) return sl::DLSSMode::eBalanced;           // 1.72
    if (ratio < 2.5f) return sl::DLSSMode::eMaxPerformance;      // 2
    return sl::DLSSMode::eUltraPerformance;                      // 3
}

sl::Resource Tag(const vk::Device::ImageInfo& image, VkImageLayout layout) {
    sl::Resource r(sl::ResourceType::eTex2d, (void*)image.image, nullptr, (void*)image.view, (uint32_t)layout);
    r.width = (uint32_t)image.width;
    r.height = (uint32_t)image.height;
    r.nativeFormat = (uint32_t)image.format;
    r.mipLevels = 1;
    r.arrayLayers = 1;
    r.usage = (uint32_t)image.usage;
    return r;
}

class Dlss final : public Upscaler {
public:
    ~Dlss() override {
        Streamline& sl = Sl();
        if (mPrepared && sl.started) {
            vk::vkDeviceWaitIdle(vk::GetDevice().Handle());
            sl.freeResources(sl::kFeatureDLSS, mViewport);
        }
    }

    Kind GetKind() const override { return Kind::Dlss; }
    bool Sharpens() const override { return false; }   // DLSS's own sharpening is deprecated: Reborn's RCAS

    bool Prepare(int renderWidth, int renderHeight, int outWidth, int outHeight) override {
        Streamline& sl = Sl();
        mOptions = sl::DLSSOptions{};
        mOptions.mode = ModeFor((float)outWidth / (float)std::max(1, renderWidth));
        mOptions.outputWidth = (uint32_t)outWidth;
        mOptions.outputHeight = (uint32_t)outHeight;
        mOptions.colorBuffersHDR = sl::Boolean::eFalse;   // the composite is tone mapped
        mOptions.useAutoExposure = sl::Boolean::eFalse;
        sl::DLSSOptimalSettings optimal{};
        if (sl.optimalSettings(mOptions, optimal) != sl::Result::eOk) {
            LogWarn("DLSS: no settings for %d x %d", outWidth, outHeight);
            return false;
        }
        if ((uint32_t)renderWidth < optimal.renderWidthMin || (uint32_t)renderWidth > optimal.renderWidthMax)
            LogWarn("DLSS: %d x %d is outside the mode's %u .. %u wide", renderWidth, renderHeight,
                    optimal.renderWidthMin, optimal.renderWidthMax);
        if (sl.setOptions(mViewport, mOptions) != sl::Result::eOk) {
            LogWarn("DLSS: the options were refused");
            return false;
        }
        mPrepared = true;
        LogInfo("DLSS: %d x %d upscaled to %d x %d (mode %u)", renderWidth, renderHeight, outWidth, outHeight,
                (unsigned)mOptions.mode);
        return true;
    }

    int JitterPhases(int renderWidth, int outWidth) const override {
        const float ratio = (float)outWidth / (float)std::max(1, renderWidth);
        return std::max(8, (int)std::ceil(8.f * ratio * ratio));
    }

    bool Dispatch(const Frame& frame) override {
        Streamline& sl = Sl();
        if (!mPrepared || !sl.started) return false;
        vk::Device& device = vk::GetDevice();
        vk::Device::ImageInfo color, depth, velocity, output;
        if (!device.GetImage(frame.color, color) || !device.GetImage(frame.depth, depth) ||
            !device.GetImage(frame.velocity, velocity) || !device.GetImage(frame.output, output))
            return false;
        sl::FrameToken* token = nullptr;
        if (sl.newFrameToken(token, nullptr) != sl::Result::eOk || !token) return false;

        // the camera (no jitter); the motion: Reborn's is (now - then) in texture coordinates, DLSS wants
        // (then - now) as a share of the picture: -1
        const Mat4 view = FromArray(frame.view), projection = FromArray(frame.projection);
        const Mat4 viewProj = FromArray(frame.viewProj), prevViewProj = FromArray(frame.prevViewProj);
        const Mat4 clipToPrevClip = prevViewProj * Inverse(viewProj);
        const Mat4 world = Inverse(view);   // the camera's axes and place
        sl::Constants c{};
        c.cameraViewToClip = ToSl(projection);
        c.clipToCameraView = ToSl(Inverse(projection));
        c.clipToLensClip = ToSl(Mat4::Identity());
        c.clipToPrevClip = ToSl(clipToPrevClip);
        c.prevClipToClip = ToSl(Inverse(clipToPrevClip));
        c.jitterOffset = {frame.jitterX, frame.jitterY};
        c.mvecScale = {frame.motionScaleX / (float)std::max(1, frame.renderWidth),
                       frame.motionScaleY / (float)std::max(1, frame.renderHeight)};
        c.cameraPinholeOffset = {0.f, 0.f};
        c.cameraPos = {world.m[12], world.m[13], world.m[14]};
        c.cameraRight = {world.m[0], world.m[1], world.m[2]};
        c.cameraUp = {world.m[4], world.m[5], world.m[6]};
        c.cameraFwd = {-world.m[8], -world.m[9], -world.m[10]};
        c.cameraNear = frame.cameraNear;
        c.cameraFar = frame.cameraFar;
        c.cameraFOV = frame.fovY;
        c.cameraAspectRatio = (float)frame.renderWidth / (float)std::max(1, frame.renderHeight);
        c.depthInverted = sl::Boolean::eFalse;
        c.cameraMotionIncluded = sl::Boolean::eTrue;
        c.motionVectors3D = sl::Boolean::eFalse;
        c.reset = frame.reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
        c.orthographicProjection = sl::Boolean::eFalse;
        c.motionVectorsDilated = sl::Boolean::eFalse;
        c.motionVectorsJittered = sl::Boolean::eFalse;
        if (sl.setConstants(c, *token, mViewport) != sl::Result::eOk) return Failed("the constants were refused");
        if (sl.setOptions(mViewport, mOptions) != sl::Result::eOk) return Failed("the options were refused");

        VkCommandBuffer commands = device.BeginExternal();
        if (!commands) return false;
        for (uint32_t id : {frame.color, frame.depth, frame.velocity})
            device.TransitionTexture(id, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        device.TransitionTexture(frame.output, VK_IMAGE_LAYOUT_GENERAL);
        sl::Resource colorIn = Tag(color, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        sl::Resource depthIn = Tag(depth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        sl::Resource motionIn = Tag(velocity, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        sl::Resource colorOut = Tag(output, VK_IMAGE_LAYOUT_GENERAL);
        const sl::Extent inExtent{0, 0, (uint32_t)frame.renderWidth, (uint32_t)frame.renderHeight};
        const sl::Extent outExtent{0, 0, (uint32_t)frame.outWidth, (uint32_t)frame.outHeight};
        const sl::ResourceTag tags[] = {
            sl::ResourceTag(&colorIn, sl::kBufferTypeScalingInputColor, sl::ResourceLifecycle::eOnlyValidNow, &inExtent),
            sl::ResourceTag(&depthIn, sl::kBufferTypeDepth, sl::ResourceLifecycle::eOnlyValidNow, &inExtent),
            sl::ResourceTag(&motionIn, sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eOnlyValidNow, &inExtent),
            sl::ResourceTag(&colorOut, sl::kBufferTypeScalingOutputColor, sl::ResourceLifecycle::eOnlyValidNow,
                            &outExtent)};
        auto* buffer = reinterpret_cast<sl::CommandBuffer*>(commands);
        if (sl.setTagForFrame(*token, mViewport, tags, 4, buffer) != sl::Result::eOk)
            return Failed("the images were refused");
        const sl::BaseStructure* inputs[] = {&mViewport};
        if (sl.evaluateFeature(sl::kFeatureDLSS, *token, inputs, 1, buffer) != sl::Result::eOk)
            return Failed("the frame failed");
        return true;
    }

private:
    bool Failed(const char* what) {
        if (!mWarned) LogWarn("DLSS: %s; Reborn's TAA instead", what);
        mWarned = true;
        return false;
    }

    sl::ViewportHandle mViewport{0};
    sl::DLSSOptions mOptions{};
    bool mPrepared = false;
    bool mWarned = false;
};

}  // namespace

// ------------------------------------------------------------------------------------------ vk_requirements.h

void* LoaderEntry(void* loader) {
    Streamline& sl = Sl();
    std::string base;
    if (char* b = SDL_GetBasePath()) {
        base = b;
        SDL_free(b);
    }
    const fs::path folder = fs::u8path(base);
    const fs::path interposer = folder / "sl.interposer.dll";
    if (!fs::exists(interposer)) return loader;
    for (const char* plugin : {"sl.common.dll", "sl.dlss.dll", "nvngx_dlss.dll"})
        if (!fs::exists(folder / plugin)) {
            LogInfo("DLSS: %s is missing next to the exe; not offered", plugin);
            return loader;
        }
    // only NVIDIA's own interposer is loaded (its embedded signature)
    if (!sl::security::verifyEmbeddedSignature(interposer.wstring().c_str())) {
        LogWarn("DLSS: sl.interposer.dll does not carry NVIDIA's signature; not loaded");
        return loader;
    }
    sl.handle = SDL_LoadObject(interposer.u8string().c_str());
    if (!sl.handle) {
        LogWarn("DLSS: sl.interposer.dll could not be loaded (%s)", SDL_GetError());
        return loader;
    }
    void* entry = SDL_LoadFunction(sl.handle, "vkGetInstanceProcAddr");
    bool complete = entry != nullptr;
    complete &= Take(sl.handle, sl.init, "slInit");
    complete &= Take(sl.handle, sl.shutdown, "slShutdown");
    complete &= Take(sl.handle, sl.isFeatureSupported, "slIsFeatureSupported");
    complete &= Take(sl.handle, sl.getFeatureFunction, "slGetFeatureFunction");
    complete &= Take(sl.handle, sl.newFrameToken, "slGetNewFrameToken");
    complete &= Take(sl.handle, sl.setConstants, "slSetConstants");
    complete &= Take(sl.handle, sl.setTagForFrame, "slSetTagForFrame");
    complete &= Take(sl.handle, sl.evaluateFeature, "slEvaluateFeature");
    complete &= Take(sl.handle, sl.freeResources, "slFreeResources");
    if (!complete) {
        LogWarn("DLSS: sl.interposer.dll lacks functions of Streamline's API");
        SDL_UnloadObject(sl.handle);
        sl.handle = nullptr;
        return loader;
    }
    sl.folder = folder.wstring();
    const wchar_t* paths[] = {sl.folder.c_str()};
    const sl::Feature features[] = {sl::kFeatureDLSS};
    sl::Preferences preferences{};
    preferences.showConsole = false;
    preferences.logLevel = sl::LogLevel::eDefault;
    preferences.pathsToPlugins = paths;
    preferences.numPathsToPlugins = 1;
    preferences.logMessageCallback = Message;
    // Reborn hooks Vulkan itself (through the interposer's functions); nothing is downloaded
    preferences.flags = sl::PreferenceFlags::eDisableCLStateTracking | sl::PreferenceFlags::eUseManualHooking |
                        sl::PreferenceFlags::eUseFrameBasedResourceTagging;
    preferences.featuresToLoad = features;
    preferences.numFeaturesToLoad = 1;
    preferences.engine = sl::EngineType::eCustom;
    preferences.engineVersion = "Gangland Reborn";
    preferences.projectId = kProjectId;
    preferences.renderAPI = sl::RenderAPI::eVulkan;
    const sl::Result result = sl.init(preferences, sl::kSDKVersion);
    if (result != sl::Result::eOk) {
        LogWarn("DLSS: Streamline did not start (%d)", (int)result);
        SDL_UnloadObject(sl.handle);
        sl.handle = nullptr;
        return loader;
    }
    sl.started = true;
    LogInfo("DLSS: Streamline started; Vulkan goes through it");
    return entry;
}

void DeviceMade(VkInstance, VkPhysicalDevice physical, VkDevice) {
    Streamline& sl = Sl();
    if (!sl.started) return;
    sl::AdapterInfo adapter{};
    adapter.vkPhysicalDevice = physical;
    const sl::Result result = sl.isFeatureSupported(sl::kFeatureDLSS, adapter);
    if (result != sl::Result::eOk) {
        LogInfo("DLSS: not supported on this graphics card or driver (%d)", (int)result);
        return;
    }
    if (sl.getFeatureFunction(sl::kFeatureDLSS, "slDLSSSetOptions", reinterpret_cast<void*&>(sl.setOptions)) !=
            sl::Result::eOk ||
        sl.getFeatureFunction(sl::kFeatureDLSS, "slDLSSGetOptimalSettings",
                              reinterpret_cast<void*&>(sl.optimalSettings)) != sl::Result::eOk) {
        LogWarn("DLSS: its functions are missing");
        return;
    }
    sl.supported = true;
    LogInfo("DLSS: available");
}

void DeviceClosing() {
    Streamline& sl = Sl();
    if (!sl.started) return;
    sl.shutdown();
    sl.started = sl.supported = false;
}

bool DlssAvailable() {
    return Sl().supported;
}

std::unique_ptr<Upscaler> CreateDlss() {
    if (!Sl().supported) return nullptr;
    return std::make_unique<Dlss>();
}

}  // namespace reborn::upscale

#endif  // _WIN32

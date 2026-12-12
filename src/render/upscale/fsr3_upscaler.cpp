// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/upscale/fsr3_upscaler.cpp - AMD FSR 3.1 through the FidelityFX API (milestone S.4)
// =====================================================================================================
//  amd_fidelityfx_vk.dll is loaded from the exe's folder (SDL_LoadObject) and its five entry points taken; the
//  context is made for the render and output sizes with the Vulkan backend on Reborn's device, and each frame's
//  dispatch is recorded into the frame's command buffer. FidelityFX moves the images to what it needs and back to
//  the states it is told they are in.
// =====================================================================================================
#ifdef _WIN32   // the vendor's library is a Windows DLL; other systems: upscalers_unavailable.cpp

#include "render/backend/vk/vk_api.h"   // first: the Vulkan declarations without prototypes

#include "render/upscale/upscaler.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"

#include <ffx_api/ffx_api.h>
#include <ffx_api/ffx_upscale.h>
#include <ffx_api/vk/ffx_api_vk.h>

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>

namespace reborn::upscale {

namespace {

constexpr const char* kLibrary = "amd_fidelityfx_vk.dll";

std::string LibraryPath() {
    std::string path = kLibrary;
    if (char* base = SDL_GetBasePath()) {
        path = std::string(base) + kLibrary;
        SDL_free(base);
    }
    return path;
}

void Message(uint32_t type, const wchar_t* message) {
    std::string text;
    for (const wchar_t* c = message; c && *c; ++c) text += (*c < 128) ? (char)*c : '?';
    if (type == FFX_API_MESSAGE_TYPE_ERROR) LogWarn("FSR 3: %s", text.c_str());
    else LogInfo("FSR 3: %s", text.c_str());
}

// FidelityFX asks for some functions by the names of the extensions they came from (vkGetBufferMemoryRequirements2KHR);
// the device is Vulkan 1.3 and has them in its core under the plain names, the extensions are not switched on
PFN_vkVoidFunction VKAPI_CALL DeviceProcAddr(VkDevice device, const char* name) {
    PFN_vkVoidFunction function = vk::vkGetDeviceProcAddr(device, name);
    const size_t length = std::strlen(name);
    if (!function && length > 3 && std::strcmp(name + length - 3, "KHR") == 0)
        function = vk::vkGetDeviceProcAddr(device, std::string(name, length - 3).c_str());
    return function;
}

// what FidelityFX needs to know of one of the device's images
FfxApiResource Resource(const vk::Device::ImageInfo& image, uint32_t state) {
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = image.format;
    info.extent = {(uint32_t)image.width, (uint32_t)image.height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.usage = image.usage;
    return ffxApiGetResourceVK((void*)image.image, ffxApiGetImageResourceDescriptionVK(image.image, info, 0), state);
}

class Fsr3 final : public Upscaler {
public:
    ~Fsr3() override {
        DestroyContext();
        if (mLibrary) SDL_UnloadObject(mLibrary);
    }

    bool Load() {
        const std::string path = LibraryPath();
        mLibrary = SDL_LoadObject(path.c_str());
        if (!mLibrary) {
            LogWarn("FSR 3: %s could not be loaded (%s)", path.c_str(), SDL_GetError());
            return false;
        }
        mCreate = (PfnFfxCreateContext)SDL_LoadFunction(mLibrary, "ffxCreateContext");
        mDestroy = (PfnFfxDestroyContext)SDL_LoadFunction(mLibrary, "ffxDestroyContext");
        mQuery = (PfnFfxQuery)SDL_LoadFunction(mLibrary, "ffxQuery");
        mDispatch = (PfnFfxDispatch)SDL_LoadFunction(mLibrary, "ffxDispatch");
        if (!mCreate || !mDestroy || !mQuery || !mDispatch) {
            LogWarn("FSR 3: %s lacks the FidelityFX API", path.c_str());
            return false;
        }
        return true;
    }

    Kind GetKind() const override { return Kind::Fsr3; }

    bool Prepare(int renderWidth, int renderHeight, int outWidth, int outHeight) override {
        if (mContext && renderWidth == mRenderWidth && renderHeight == mRenderHeight && outWidth == mOutWidth &&
            outHeight == mOutHeight)
            return true;
        DestroyContext();
        vk::Device& device = vk::GetDevice();
        ffxCreateBackendVKDesc backend{};
        backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
        backend.vkDevice = device.Handle();
        backend.vkPhysicalDevice = device.PhysicalHandle();
        backend.vkDeviceProcAddr = DeviceProcAddr;
        ffxCreateContextDescUpscale desc{};
        desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        desc.header.pNext = &backend.header;
        // the composite is tone mapped (0 .. 1, perceptual), the depth OpenGL's (near 0, a finite far plane)
        desc.flags = FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
        desc.maxRenderSize = {(uint32_t)renderWidth, (uint32_t)renderHeight};
        desc.maxUpscaleSize = {(uint32_t)outWidth, (uint32_t)outHeight};
        desc.fpMessage = Message;
        if (mCreate(&mContext, &desc.header, nullptr) != FFX_API_RETURN_OK) {
            LogWarn("FSR 3: the context could not be made (%d x %d to %d x %d)", renderWidth, renderHeight, outWidth,
                    outHeight);
            mContext = nullptr;
            return false;
        }
        mRenderWidth = renderWidth, mRenderHeight = renderHeight, mOutWidth = outWidth, mOutHeight = outHeight;
        LogInfo("FSR 3: %d x %d upscaled to %d x %d", renderWidth, renderHeight, outWidth, outHeight);
        return true;
    }

    int JitterPhases(int renderWidth, int outWidth) const override {
        int32_t phases = 0;
        if (mContext) {
            ffxQueryDescUpscaleGetJitterPhaseCount query{};
            query.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTERPHASECOUNT;
            query.renderWidth = (uint32_t)renderWidth;
            query.displayWidth = (uint32_t)outWidth;
            query.pOutPhaseCount = &phases;
            ffxContext context = mContext;
            mQuery(&context, &query.header);
        }
        if (phases <= 0) {   // FSR's rule: 8 x the area ratio
            const float ratio = (float)outWidth / (float)std::max(1, renderWidth);
            phases = (int32_t)std::ceil(8.f * ratio * ratio);
        }
        return phases;
    }

    bool Dispatch(const Frame& frame) override {
        if (!mContext) return false;
        vk::Device& device = vk::GetDevice();
        vk::Device::ImageInfo color, depth, velocity, output;
        if (!device.GetImage(frame.color, color) || !device.GetImage(frame.depth, depth) ||
            !device.GetImage(frame.velocity, velocity) || !device.GetImage(frame.output, output))
            return false;
        VkCommandBuffer commands = device.BeginExternal();
        if (!commands) return false;
        for (uint32_t id : {frame.color, frame.depth, frame.velocity})
            device.TransitionTexture(id, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        device.TransitionTexture(frame.output, VK_IMAGE_LAYOUT_GENERAL);
        ffxDispatchDescUpscale d{};
        d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        d.commandList = (void*)commands;
        d.color = Resource(color, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.depth = Resource(depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.motionVectors = Resource(velocity, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
        d.output = Resource(output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        d.jitterOffset = {frame.jitterX, frame.jitterY};
        d.motionVectorScale = {frame.motionScaleX, frame.motionScaleY};
        d.renderSize = {(uint32_t)frame.renderWidth, (uint32_t)frame.renderHeight};
        d.upscaleSize = {(uint32_t)frame.outWidth, (uint32_t)frame.outHeight};
        d.enableSharpening = frame.sharpness > 0.f;
        d.sharpness = frame.sharpness;
        d.frameTimeDelta = frame.frameMs;
        d.preExposure = 1.f;
        d.reset = frame.reset;
        d.cameraNear = frame.cameraNear;
        d.cameraFar = frame.cameraFar;
        d.cameraFovAngleVertical = frame.fovY;
        d.viewSpaceToMetersFactor = 1.f;   // the world is in metres
        const bool ok = mDispatch(&mContext, &d.header) == FFX_API_RETURN_OK;
        if (!ok && !mWarned) {
            LogWarn("FSR 3: the dispatch failed; Reborn's TAA instead");
            mWarned = true;
        }
        return ok;
    }

private:
    void DestroyContext() {
        if (!mContext) return;
        vk::vkDeviceWaitIdle(vk::GetDevice().Handle());   // its resources may still be in use by frames in flight
        mDestroy(&mContext, nullptr);
        mContext = nullptr;
    }

    void* mLibrary = nullptr;
    PfnFfxCreateContext mCreate = nullptr;
    PfnFfxDestroyContext mDestroy = nullptr;
    PfnFfxQuery mQuery = nullptr;
    PfnFfxDispatch mDispatch = nullptr;
    ffxContext mContext = nullptr;
    int mRenderWidth = 0, mRenderHeight = 0, mOutWidth = 0, mOutHeight = 0;
    bool mWarned = false;
};

}  // namespace

bool Fsr3Available() {
    static const bool found = std::filesystem::exists(std::filesystem::u8path(LibraryPath()));
    return found;
}

std::unique_ptr<Upscaler> CreateFsr3() {
    auto fsr = std::make_unique<Fsr3>();
    if (!fsr->Load()) return nullptr;
    return fsr;
}

}  // namespace reborn::upscale

#endif  // _WIN32

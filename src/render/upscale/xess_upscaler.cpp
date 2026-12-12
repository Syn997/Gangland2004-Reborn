// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/upscale/xess_upscaler.cpp - Intel XeSS super resolution on Vulkan (milestone S.4)
// =====================================================================================================
//  libxess.dll is Intel's and binary only: Reborn does not ship it. When the player has put it next to the exe it
//  is loaded as the Vulkan instance is made, because XeSS needs extensions and features that only the instance and
//  the device being made can switch on (vk_requirements.h); without it nothing changes. The context is made for the
//  window's size and the quality preset whose ratio matches the render scale (100 % = XeSS as anti-aliasing only).
//  XeSS does no synchronisation of its own: the device's layout changes are full barriers.
// =====================================================================================================
#ifdef _WIN32   // the vendor's library is a Windows DLL; other systems: upscalers_unavailable.cpp

#include "render/backend/vk/vk_api.h"   // first: the Vulkan declarations without prototypes

#include "render/upscale/upscaler.h"
#include "render/upscale/vk_requirements.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"

#include <xess/xess_vk.h>

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <type_traits>

namespace reborn::upscale {

namespace {

// ------------------------------------------------------------------------------------------ the library

struct Library {
    void* handle = nullptr;
    bool tried = false;
    bool usable = false;   // loaded, and the instance / device were made with what it asked for
    decltype(&xessVKGetRequiredInstanceExtensions) requiredInstanceExtensions = nullptr;
    decltype(&xessVKGetRequiredDeviceExtensions) requiredDeviceExtensions = nullptr;
    decltype(&xessVKGetRequiredDeviceFeatures) requiredDeviceFeatures = nullptr;
    decltype(&xessVKCreateContext) createContext = nullptr;
    decltype(&xessVKInit) init = nullptr;
    decltype(&xessVKExecute) execute = nullptr;
    decltype(&xessDestroyContext) destroyContext = nullptr;
    decltype(&xessSetVelocityScale) setVelocityScale = nullptr;
    decltype(&xessGetOptimalInputResolution) optimalInputResolution = nullptr;
    decltype(&xessGetVersion) getVersion = nullptr;
};

Library& Lib() {
    static Library library;
    return library;
}

// loads libxess.dll from the exe's folder, once; false when it is not there or not complete
bool Load() {
    Library& lib = Lib();
    if (lib.tried) return lib.handle != nullptr;
    lib.tried = true;
    std::string path = "libxess.dll";
    if (char* base = SDL_GetBasePath()) {
        path = std::string(base) + path;
        SDL_free(base);
    }
    if (!std::filesystem::exists(std::filesystem::u8path(path))) return false;
    lib.handle = SDL_LoadObject(path.c_str());
    if (!lib.handle) {
        LogWarn("XeSS: %s could not be loaded (%s)", path.c_str(), SDL_GetError());
        return false;
    }
    bool complete = true;
    auto take = [&](auto& function, const char* name) {
        function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(SDL_LoadFunction(lib.handle, name));
        complete &= function != nullptr;
    };
    take(lib.requiredInstanceExtensions, "xessVKGetRequiredInstanceExtensions");
    take(lib.requiredDeviceExtensions, "xessVKGetRequiredDeviceExtensions");
    take(lib.requiredDeviceFeatures, "xessVKGetRequiredDeviceFeatures");
    take(lib.createContext, "xessVKCreateContext");
    take(lib.init, "xessVKInit");
    take(lib.execute, "xessVKExecute");
    take(lib.destroyContext, "xessDestroyContext");
    take(lib.setVelocityScale, "xessSetVelocityScale");
    take(lib.optimalInputResolution, "xessGetOptimalInputResolution");
    take(lib.getVersion, "xessGetVersion");
    if (!complete) {
        LogWarn("XeSS: %s lacks functions of the XeSS API", path.c_str());
        SDL_UnloadObject(lib.handle);
        lib.handle = nullptr;
        return false;
    }
    xess_version_t version{};
    lib.getVersion(&version);
    LogInfo("XeSS: %s, version %u.%u.%u", path.c_str(), version.major, version.minor, version.patch);
    return true;
}

void AddUnique(std::vector<const char*>& list, const char* name) {
    for (const char* have : list)
        if (std::strcmp(have, name) == 0) return;
    list.push_back(name);
}

// ------------------------------------------------------------------------------------------ the upscaler

// the preset whose scale (window / render) is nearest to this one
xess_quality_settings_t Preset(float ratio) {
    struct Entry {
        float ratio;
        xess_quality_settings_t preset;
    };
    static const Entry kPresets[] = {{1.0f, XESS_QUALITY_SETTING_AA},
                                     {1.3f, XESS_QUALITY_SETTING_ULTRA_QUALITY_PLUS},
                                     {1.5f, XESS_QUALITY_SETTING_ULTRA_QUALITY},
                                     {1.7f, XESS_QUALITY_SETTING_QUALITY},
                                     {2.0f, XESS_QUALITY_SETTING_BALANCED},
                                     {2.3f, XESS_QUALITY_SETTING_PERFORMANCE},
                                     {3.0f, XESS_QUALITY_SETTING_ULTRA_PERFORMANCE}};
    const Entry* best = &kPresets[0];
    for (const Entry& e : kPresets)
        if (std::fabs(e.ratio - ratio) < std::fabs(best->ratio - ratio)) best = &e;
    return best->preset;
}

xess_vk_image_view_info View(const vk::Device::ImageInfo& image) {
    const bool depth = image.format == VK_FORMAT_D32_SFLOAT || image.format == VK_FORMAT_D24_UNORM_S8_UINT ||
                       image.format == VK_FORMAT_D16_UNORM || image.format == VK_FORMAT_D32_SFLOAT_S8_UINT;
    xess_vk_image_view_info view{};
    view.imageView = image.view;
    view.image = image.image;
    view.subresourceRange = {(VkImageAspectFlags)(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1,
                             0, 1};
    view.format = image.format;
    view.width = (unsigned)image.width;
    view.height = (unsigned)image.height;
    return view;
}

class Xess final : public Upscaler {
public:
    ~Xess() override { DestroyContext(); }

    Kind GetKind() const override { return Kind::Xess; }
    bool Sharpens() const override { return false; }

    bool Prepare(int renderWidth, int renderHeight, int outWidth, int outHeight) override {
        const xess_quality_settings_t preset = Preset((float)outWidth / (float)std::max(1, renderWidth));
        if (mContext && outWidth == mOutWidth && outHeight == mOutHeight && preset == mPreset) return true;
        DestroyContext();
        Library& lib = Lib();
        vk::Device& device = vk::GetDevice();
        if (lib.createContext(device.InstanceHandle(), device.PhysicalHandle(), device.Handle(), &mContext) !=
            XESS_RESULT_SUCCESS) {
            LogWarn("XeSS: the context could not be made");
            mContext = nullptr;
            return false;
        }
        xess_vk_init_params_t init{};
        init.outputResolution = {(uint32_t)outWidth, (uint32_t)outHeight};
        init.qualitySetting = preset;
        // the composite is tone mapped (0 .. 1); the motion is at the render size, the depth OpenGL's (0 near)
        init.initFlags = XESS_INIT_FLAG_LDR_INPUT_COLOR;
        const xess_result_t result = lib.init(mContext, &init);
        if (result != XESS_RESULT_SUCCESS) {
            LogWarn("XeSS: could not be set up for %d x %d (%d)", outWidth, outHeight, (int)result);
            DestroyContext();
            return false;
        }
        xess_2d_t optimal{}, least{}, most{};
        lib.optimalInputResolution(mContext, &init.outputResolution, preset, &optimal, &least, &most);
        if ((uint32_t)renderWidth < least.x || (uint32_t)renderWidth > most.x)
            LogWarn("XeSS: %d x %d is outside the preset's %u .. %u wide", renderWidth, renderHeight, least.x, most.x);
        mOutWidth = outWidth, mOutHeight = outHeight, mPreset = preset;
        LogInfo("XeSS: %d x %d upscaled to %d x %d (preset %d)", renderWidth, renderHeight, outWidth, outHeight,
                (int)preset);
        return true;
    }

    int JitterPhases(int renderWidth, int outWidth) const override {
        // Intel's guide: the native sequence's length (8) times the area ratio
        const float ratio = (float)outWidth / (float)std::max(1, renderWidth);
        return std::max(8, (int)std::ceil(8.f * ratio * ratio));
    }

    bool Dispatch(const Frame& frame) override {
        if (!mContext) return false;
        Library& lib = Lib();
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
        lib.setVelocityScale(mContext, frame.motionScaleX, frame.motionScaleY);
        xess_vk_execute_params_t e{};
        e.colorTexture = View(color);
        e.velocityTexture = View(velocity);
        e.depthTexture = View(depth);
        e.outputTexture = View(output);
        e.jitterOffsetX = frame.jitterX;
        e.jitterOffsetY = frame.jitterY;
        e.exposureScale = 1.f;
        e.resetHistory = frame.reset ? 1u : 0u;
        e.inputWidth = (uint32_t)frame.renderWidth;
        e.inputHeight = (uint32_t)frame.renderHeight;
        const xess_result_t result = lib.execute(mContext, commands, &e);
        if (result != XESS_RESULT_SUCCESS && !mWarned) {
            LogWarn("XeSS: the frame failed (%d); Reborn's TAA instead", (int)result);
            mWarned = true;
        }
        return result == XESS_RESULT_SUCCESS;
    }

private:
    void DestroyContext() {
        if (!mContext) return;
        vk::vkDeviceWaitIdle(vk::GetDevice().Handle());   // its resources may still be in use by frames in flight
        Lib().destroyContext(mContext);
        mContext = nullptr;
    }

    xess_context_handle_t mContext = nullptr;
    int mOutWidth = 0, mOutHeight = 0;
    xess_quality_settings_t mPreset = XESS_QUALITY_SETTING_AA;
    bool mWarned = false;
};

}  // namespace

// ------------------------------------------------------------------------------------------ vk_requirements.h

void AddInstanceRequirements(std::vector<const char*>& extensions, uint32_t& apiVersion) {
    if (!Load()) return;
    Library& lib = Lib();
    uint32_t count = 0, version = 0;
    const char* const* names = nullptr;
    if (lib.requiredInstanceExtensions(&count, &names, &version) != XESS_RESULT_SUCCESS) {
        LogWarn("XeSS: this PC's Vulkan does not offer what it needs");
        return;
    }
    for (uint32_t i = 0; i < count; ++i) AddUnique(extensions, names[i]);
    apiVersion = std::max(apiVersion, version);
    lib.usable = true;   // until the device says otherwise
}

void AddDeviceRequirements(VkInstance instance, VkPhysicalDevice physical, std::vector<const char*>& extensions,
                           void*& features) {
    Library& lib = Lib();
    if (!lib.usable) return;
    uint32_t count = 0;
    const char* const* names = nullptr;
    if (lib.requiredDeviceExtensions(instance, physical, &count, &names) != XESS_RESULT_SUCCESS ||
        lib.requiredDeviceFeatures(instance, physical, &features) != XESS_RESULT_SUCCESS) {
        LogWarn("XeSS: this graphics card does not offer what it needs");
        lib.usable = false;
        return;
    }
    for (uint32_t i = 0; i < count; ++i) AddUnique(extensions, names[i]);
}

void DeviceRequirementsRefused() {
    Lib().usable = false;
}

bool XessAvailable() {
    return Lib().usable;
}

std::unique_ptr<Upscaler> CreateXess() {
    if (!Lib().usable) return nullptr;
    return std::make_unique<Xess>();
}

}  // namespace reborn::upscale

#endif  // _WIN32

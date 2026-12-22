// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/vk_device.cpp - see vk_device.h
#include "render/backend/vk/vk_device.h"

#include "core/log.h"
#include "render/backend/vk/vk_draw.h"
#include "render/backend/vk/vk_raytracing.h"
#include "render/upscale/vk_requirements.h"

#include <SDL.h>
#include <SDL_vulkan.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace reborn::vk {

namespace {
// REBORN_VK_VALIDATION: the validation layer's reports, each kind (message id) logged the first three times and counted
struct ValidationReports {
    std::unordered_map<int32_t, uint64_t> counts;
    std::unordered_map<int32_t, std::string> names;
    uint64_t total = 0;
};
ValidationReports& Reports() {
    static ValidationReports reports;
    return reports;
}
VKAPI_ATTR VkBool32 VKAPI_CALL OnValidation(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                            VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data,
                                            void*) {
    ValidationReports& r = Reports();
    ++r.total;
    const uint64_t seen = ++r.counts[data->messageIdNumber];
    if (data->pMessageIdName) r.names[data->messageIdNumber] = data->pMessageIdName;
    if (seen <= 3)
        LogWarn("Vulkan validation (%s): %s", severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "error" : "warning",
                data->pMessage ? data->pMessage : "");
    return VK_FALSE;
}
}  // namespace

namespace {

constexpr VkDeviceSize kChunkBytes = 1u << 20;   // vertex and uniform memory per chunk (more chunks when a frame needs them)
constexpr uint32_t kSetsPerPool = 1024;

void ImageBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                  VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage,
                  VkAccessFlags2 dstAccess, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT) {
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {aspect, 0, 1, 0, 1};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

std::string VersionText(uint32_t v) {
    return std::to_string(VK_API_VERSION_MAJOR(v)) + "." + std::to_string(VK_API_VERSION_MINOR(v)) + "." +
           std::to_string(VK_API_VERSION_PATCH(v));
}

}  // namespace

Device& GetDevice() {
    static Device device;
    return device;
}

// ------------------------------------------------------------------------------------------ setup

bool Device::Init(SDL_Window* window) {
    mWindow = window;
    mLost = false;
    // milestone S.4: through NVIDIA's Streamline when it is there (DLSS)
    if (!LoadGlobal(upscale::LoaderEntry(SDL_Vulkan_GetVkGetInstanceProcAddr()))) {
        LogWarn("Vulkan: no loader (%s)", SDL_GetError());
        return false;
    }
    if (!CreateInstance(window) || !PickPhysicalDevice() || !CreateDevice()) {
        Shutdown();
        return false;
    }
    vkGetDeviceQueue(mDevice, mQueueFamily, 0, &mQueue);
    upscale::DeviceMade(mInstance, mPhysical, mDevice);

    for (Slot& slot : mSlots) {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.queueFamilyIndex = mQueueFamily;
        vkCreateCommandPool(mDevice, &poolInfo, nullptr, &slot.pool);
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = slot.pool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 2;
        VkCommandBuffer buffers[2];
        vkAllocateCommandBuffers(mDevice, &allocate, buffers);
        slot.commands = buffers[0];
        slot.uploads = buffers[1];
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateFence(mDevice, &fence, nullptr, &slot.done);
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkCreateSemaphore(mDevice, &semaphore, nullptr, &slot.acquired);
    }
    // REBORN_VK_PROFILE=1: what the GPU spends per pass, in the log when the game ends
    if (const char* profile = std::getenv("REBORN_VK_PROFILE"); profile && *profile == '1') {
        mProfile = true;
        for (Slot& slot : mSlots) {
            VkQueryPoolCreateInfo query{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            query.queryType = VK_QUERY_TYPE_TIMESTAMP;
            query.queryCount = kMaxMarks;
            if (vkCreateQueryPool(mDevice, &query, nullptr, &slot.queries) != VK_SUCCESS) mProfile = false;
        }
        LogInfo("Vulkan: GPU profile %s", mProfile ? "on" : "not possible");
    }
    PrepareSlot(mSlots[0]);

    {   // the programs' set layouts besides their own: an empty set 1, the material texture as set 2
        VkDescriptorSetLayoutCreateInfo empty{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        vkCreateDescriptorSetLayout(mDevice, &empty, nullptr, &mEmptySetLayout);
        VkDescriptorSetLayoutBinding binding{};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_ALL_GRAPHICS;
        VkDescriptorSetLayoutCreateInfo material{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        material.bindingCount = 1;
        material.pBindings = &binding;
        vkCreateDescriptorSetLayout(mDevice, &material, nullptr, &mMaterialSetLayout);
    }

    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = 0.f;
    vkCreateSampler(mDevice, &sampler, nullptr, &mSampler);

    const uint8_t black[4] = {0, 0, 0, 255};
    mBlack = MakeTexture(TextureFormat::Rgba8, 1, 1, black);

    if (!CreateSwapchain(window)) {
        Shutdown();
        return false;
    }
    mDescription = "Vulkan " + VersionText(mProperties.apiVersion) + " / " + mProperties.deviceName;
    if (mHasRayQuery && !GetRayScene().Init()) mHasRayQuery = false;   // milestone S.5
    if (mHasRayQuery) mDescription += " (ray queries)";
    return true;
}

bool Device::CreateInstance(SDL_Window* window) {
    uint32_t version = VK_API_VERSION_1_0;
    vkEnumerateInstanceVersion(&version);
    if (version < VK_API_VERSION_1_3) {
        LogWarn("Vulkan: the loader offers %s, 1.3 is needed", VersionText(version).c_str());
        return false;
    }
    unsigned count = 0;
    SDL_Vulkan_GetInstanceExtensions(window, &count, nullptr);
    std::vector<const char*> extensions(count);
    if (!SDL_Vulkan_GetInstanceExtensions(window, &count, extensions.data())) {
        LogWarn("Vulkan: %s", SDL_GetError());
        return false;
    }
    // REBORN_VK_VALIDATION=1: Khronos' validation layer, when installed (Vulkan SDK), reports misuse on the console
    std::vector<const char*> layers;
    if (const char* validate = std::getenv("REBORN_VK_VALIDATION"); validate && *validate == '1') {
        uint32_t layerCount = 0;
        vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
        std::vector<VkLayerProperties> available(layerCount);
        vkEnumerateInstanceLayerProperties(&layerCount, available.data());
        for (const VkLayerProperties& layer : available)
            if (std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0) layers.push_back("VK_LAYER_KHRONOS_validation");
        LogInfo("Vulkan: validation %s", layers.empty() ? "requested but not installed" : "on");
        if (!layers.empty()) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);   // its reports into the log
    }
    VkDebugUtilsMessengerCreateInfoEXT messenger{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    messenger.pfnUserCallback = OnValidation;
    // milestone S.4: what an upscaler whose library is there needs of the instance (XeSS)
    uint32_t apiVersion = VK_API_VERSION_1_3;
    upscale::AddInstanceRequirements(extensions, apiVersion);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Gangland Reborn";
    app.pEngineName = "Gangland Reborn";
    app.apiVersion = apiVersion;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = (uint32_t)extensions.size();
    info.ppEnabledExtensionNames = extensions.data();
    info.enabledLayerCount = (uint32_t)layers.size();
    info.ppEnabledLayerNames = layers.data();
    if (!layers.empty()) info.pNext = &messenger;   // what the instance's making itself reports
    if (vkCreateInstance(&info, nullptr, &mInstance) != VK_SUCCESS) {
        LogWarn("Vulkan: vkCreateInstance failed");
        return false;
    }
    if (!LoadInstance(mInstance)) return false;
    if (!layers.empty())
        if (auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(InstanceProc(mInstance, "vkCreateDebugUtilsMessengerEXT")))
            create(mInstance, &messenger, nullptr, &mMessenger);
    if (!SDL_Vulkan_CreateSurface(window, mInstance, &mSurface)) {
        LogWarn("Vulkan: no surface (%s)", SDL_GetError());
        return false;
    }
    return true;
}

bool Device::PickPhysicalDevice() {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(mInstance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(mInstance, &count, devices.data());
    int best = -1;
    for (VkPhysicalDevice candidate : devices) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(candidate, &props);
        if (props.apiVersion < VK_API_VERSION_1_3) continue;
        VkPhysicalDeviceVulkan13Features features13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        features.pNext = &features13;
        vkGetPhysicalDeviceFeatures2(candidate, &features);
        if (!features13.dynamicRendering || !features13.synchronization2) continue;
        VkPhysicalDeviceVulkan12Features features12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        VkPhysicalDeviceFeatures2 features2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        features2.pNext = &features12;
        vkGetPhysicalDeviceFeatures2(candidate, &features2);
        if (!features12.descriptorBindingPartiallyBound) continue;
        uint32_t extensionCount = 0;
        vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, nullptr);
        std::vector<VkExtensionProperties> extensions(extensionCount);
        vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, extensions.data());
        const bool swapchain = std::any_of(extensions.begin(), extensions.end(), [](const VkExtensionProperties& e) {
            return std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
        });
        if (!swapchain) continue;
        uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());
        for (uint32_t f = 0; f < familyCount; ++f) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(candidate, f, mSurface, &present);
            if (!(families[f].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !present) continue;
            const int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 1;
            if (score > best) {
                best = score;
                mPhysical = candidate;
                mQueueFamily = f;
                mProperties = props;
            }
            break;
        }
    }
    if (!mPhysical) {
        LogWarn("Vulkan: no card with Vulkan 1.3, dynamic rendering and a queue that can show the window");
        return false;
    }
    vkGetPhysicalDeviceMemoryProperties(mPhysical, &mMemory);
    return true;
}

namespace {
bool HasExtension(const std::vector<VkExtensionProperties>& list, const char* name) {
    return std::any_of(list.begin(), list.end(),
                       [name](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; });
}
}  // namespace

bool Device::CreateDevice() {
    // what the upscalers ask for is given up before ray tracing, then each alone, then both
    bool rayTracingThere = true;
    const std::pair<bool, bool> tries[] = {{true, true}, {false, true}, {true, false}, {false, false}};
    for (const auto& [upscalers, rayTracing] : tries) {
        if (rayTracing && !rayTracingThere) continue;
        if (TryCreateDevice(upscalers, rayTracing)) {
            if (!upscalers) upscale::DeviceRequirementsRefused();
            return LoadDeviceFunctions();
        }
        if (rayTracing && !mHasRayQuery) rayTracingThere = false;   // the card has none: no use asking again
        LogWarn("Vulkan: the device could not be made%s%s", upscalers ? " with what the upscalers asked for" : "",
                rayTracing ? (upscalers ? " and ray tracing" : " with ray tracing") : "");
    }
    LogWarn("Vulkan: vkCreateDevice failed");
    return false;
}

bool Device::LoadDeviceFunctions() {
    if (!LoadDevice(mDevice)) return false;
    if (mHasRayQuery && !LoadRayTracing(mDevice)) {
        LogWarn("Vulkan: ray tracing functions missing; no ray tracing");
        mHasRayQuery = false;
    }
    return true;
}

bool Device::TryCreateDevice(bool withUpscalers, bool withRayTracing) {
    const float priority = 1.f;
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = mQueueFamily;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    VkPhysicalDeviceVulkan13Features features13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    features13.dynamicRendering = VK_TRUE;
    features13.synchronization2 = VK_TRUE;
    // a program's textures that a draw does not use need not be bound (as an unused unit on OpenGL)
    VkPhysicalDeviceVulkan12Features features12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    features12.descriptorBindingPartiallyBound = VK_TRUE;
    VkPhysicalDeviceVulkan11Features features11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    features12.pNext = &features11;
    features13.pNext = &features12;
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    features.pNext = &features13;
    // the world's textures: block-compressed (DXT) and read with anisotropic filtering, as on OpenGL
    VkPhysicalDeviceFeatures2 available{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    vkGetPhysicalDeviceFeatures2(mPhysical, &available);
    features.features.textureCompressionBC = available.features.textureCompressionBC;
    features.features.samplerAnisotropy = available.features.samplerAnisotropy;
    features.features.imageCubeArray = available.features.imageCubeArray;   // the lamps' shadows (Modern)
    // a pass with a second colour target (the velocity) that a draw leaves unwritten blends the two differently
    features.features.independentBlend = available.features.independentBlend;
    mHasCubeArrays = available.features.imageCubeArray == VK_TRUE;
    mHasBc = available.features.textureCompressionBC == VK_TRUE;
    // milestone S.4: what the upscalers' compute shaders use where the card has it (FSR 3 picks 16-bit and wave64
    // variants by what the card offers, and expects them switched on)
    {
        VkPhysicalDeviceVulkan13Features has13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceVulkan12Features has12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        VkPhysicalDeviceVulkan11Features has11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
        has13.pNext = &has12;
        has12.pNext = &has11;
        VkPhysicalDeviceFeatures2 has{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        has.pNext = &has13;
        vkGetPhysicalDeviceFeatures2(mPhysical, &has);
        features.features.shaderInt16 = available.features.shaderInt16;
        features.features.shaderStorageImageWriteWithoutFormat = available.features.shaderStorageImageWriteWithoutFormat;
        features.features.shaderStorageImageReadWithoutFormat = available.features.shaderStorageImageReadWithoutFormat;
        features11.storageBuffer16BitAccess = has11.storageBuffer16BitAccess;
        features12.shaderFloat16 = has12.shaderFloat16;
        features12.shaderSubgroupExtendedTypes = has12.shaderSubgroupExtendedTypes;
        features13.subgroupSizeControl = has13.subgroupSizeControl;
        features13.computeFullSubgroups = has13.computeFullSubgroups;
        features13.privateData = has13.privateData;   // NVIDIA's Streamline keeps its own data on the device's objects
    }
    std::vector<const char*> extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    // milestone S.5: ray queries from the fragment shaders (shadows), on cards that have them: acceleration
    // structures, buffer addresses (their inputs; the shaders' look-ups of a hit's texture), the world's textures as
    // one array indexed per hit
    VkPhysicalDeviceAccelerationStructureFeaturesKHR accelerationFeatures{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    VkPhysicalDeviceRayQueryFeaturesKHR rayQueryFeatures{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    mHasRayQuery = false;
    if (withRayTracing) {
        uint32_t count = 0;
        vkEnumerateDeviceExtensionProperties(mPhysical, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> offered(count);
        vkEnumerateDeviceExtensionProperties(mPhysical, nullptr, &count, offered.data());
        VkPhysicalDeviceAccelerationStructureFeaturesKHR hasAcceleration{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
        VkPhysicalDeviceRayQueryFeaturesKHR hasRayQuery{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
        VkPhysicalDeviceVulkan12Features has12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        hasAcceleration.pNext = &hasRayQuery;
        hasRayQuery.pNext = &has12;
        VkPhysicalDeviceFeatures2 has{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        has.pNext = &hasAcceleration;
        vkGetPhysicalDeviceFeatures2(mPhysical, &has);
        const bool extensionsThere = HasExtension(offered, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
                                     HasExtension(offered, VK_KHR_RAY_QUERY_EXTENSION_NAME) &&
                                     HasExtension(offered, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
        if (extensionsThere && hasAcceleration.accelerationStructure && hasRayQuery.rayQuery && has12.bufferDeviceAddress &&
            has12.runtimeDescriptorArray && has12.shaderSampledImageArrayNonUniformIndexing) {
            mHasRayQuery = true;
            for (const char* name : {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
                                     VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME})
                extensions.push_back(name);
            accelerationFeatures.accelerationStructure = VK_TRUE;
            rayQueryFeatures.rayQuery = VK_TRUE;
            features12.bufferDeviceAddress = VK_TRUE;
            features12.runtimeDescriptorArray = VK_TRUE;
            features12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
            accelerationFeatures.pNext = &rayQueryFeatures;
            rayQueryFeatures.pNext = features.pNext;
            features.pNext = &accelerationFeatures;
        }
    }
    void* chain = &features;
    // milestone S.4: what an upscaler whose library is there needs of the device (XeSS: extensions, features)
    if (withUpscalers) upscale::AddDeviceRequirements(mInstance, mPhysical, extensions, chain);
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    info.pNext = chain;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = (uint32_t)extensions.size();
    info.ppEnabledExtensionNames = extensions.data();
    if (vkCreateDevice(mPhysical, &info, nullptr, &mDevice) != VK_SUCCESS) {
        mDevice = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

bool Device::CreateSwapchain(SDL_Window* window) {
    VkSurfaceCapabilitiesKHR caps;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysical, mSurface, &caps);
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        LogWarn("Vulkan: the window's images cannot be copied into");
        return false;
    }
    int drawW = 0, drawH = 0;
    SDL_Vulkan_GetDrawableSize(window, &drawW, &drawH);
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu) {
        extent.width = std::clamp((uint32_t)std::max(drawW, 1), caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp((uint32_t)std::max(drawH, 1), caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    mSwapchainExtent = extent;
    mSwapchainStale = false;
    if (extent.width == 0 || extent.height == 0) return true;   // minimised: made again when it has a size

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysical, mSurface, &formatCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysical, mSurface, &formatCount, formats.data());
    if (formats.empty()) return false;
    VkSurfaceFormatKHR chosen = formats[0];
    for (VkFormat wanted : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM}) {
        auto it = std::find_if(formats.begin(), formats.end(), [&](const VkSurfaceFormatKHR& f) {
            return f.format == wanted && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        });
        if (it != formats.end()) {
            chosen = *it;
            break;
        }
    }
    mSwapchainFormat = chosen.format;

    uint32_t modeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysical, mSurface, &modeCount, nullptr);
    mPresentModes.resize(modeCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysical, mSurface, &modeCount, mPresentModes.data());
    auto has = [&](VkPresentModeKHR m) { return std::find(mPresentModes.begin(), mPresentModes.end(), m) != mPresentModes.end(); };
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;   // always there
    if (mSwapInterval == 0) mode = has(VK_PRESENT_MODE_IMMEDIATE_KHR) ? VK_PRESENT_MODE_IMMEDIATE_KHR
                                   : has(VK_PRESENT_MODE_MAILBOX_KHR) ? VK_PRESENT_MODE_MAILBOX_KHR
                                                                      : VK_PRESENT_MODE_FIFO_KHR;
    else if (mSwapInterval < 0 && has(VK_PRESENT_MODE_FIFO_RELAXED_KHR)) mode = VK_PRESENT_MODE_FIFO_RELAXED_KHR;

    uint32_t images = caps.minImageCount + 1;
    if (caps.maxImageCount > 0) images = std::min(images, caps.maxImageCount);
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & alpha))
        for (VkCompositeAlphaFlagBitsKHR a : {VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                              VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
            if (caps.supportedCompositeAlpha & a) {
                alpha = a;
                break;
            }

    VkSwapchainKHR old = mSwapchain;
    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = mSurface;
    info.minImageCount = images;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = alpha;
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = old;
    if (vkCreateSwapchainKHR(mDevice, &info, nullptr, &mSwapchain) != VK_SUCCESS) {
        LogWarn("Vulkan: vkCreateSwapchainKHR failed");
        mSwapchain = VK_NULL_HANDLE;
        if (old) vkDestroySwapchainKHR(mDevice, old, nullptr);
        return false;
    }
    if (old) vkDestroySwapchainKHR(mDevice, old, nullptr);
    uint32_t imageCount = 0;
    vkGetSwapchainImagesKHR(mDevice, mSwapchain, &imageCount, nullptr);
    mSwapchainImages.resize(imageCount);
    vkGetSwapchainImagesKHR(mDevice, mSwapchain, &imageCount, mSwapchainImages.data());
    for (VkSemaphore s : mRendered) vkDestroySemaphore(mDevice, s, nullptr);
    mRendered.assign(imageCount, VK_NULL_HANDLE);
    VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (VkSemaphore& s : mRendered) vkCreateSemaphore(mDevice, &semaphore, nullptr, &s);
    return true;
}

void Device::DestroySwapchain() {
    for (VkSemaphore s : mRendered) vkDestroySemaphore(mDevice, s, nullptr);
    mRendered.clear();
    if (mSwapchain) vkDestroySwapchainKHR(mDevice, mSwapchain, nullptr);
    mSwapchain = VK_NULL_HANDLE;
    mSwapchainImages.clear();
}

void Device::Shutdown() {
    if (mDevice) {
        vkDeviceWaitIdle(mDevice);
        if (mProfile) {
            for (Slot& slot : mSlots) ReadMarks(slot);
            ReportMarks();
        }
        GetRayScene().Release();   // milestone S.5: its structures before the buffers under them
        for (Slot& slot : mSlots) {
            ReleaseSlot(slot);
            for (HostBuffer& b : slot.vertexChunks) DestroyHostBuffer(b);
            for (HostBuffer& b : slot.uniformChunks) DestroyHostBuffer(b);
            slot.vertexChunks.clear();
            slot.uniformChunks.clear();
            for (VkDescriptorPool p : slot.descriptorPools) vkDestroyDescriptorPool(mDevice, p, nullptr);
            slot.descriptorPools.clear();
            for (VkDescriptorPool p : slot.deadPools) vkDestroyDescriptorPool(mDevice, p, nullptr);
            slot.deadPools.clear();
            if (slot.pool) vkDestroyCommandPool(mDevice, slot.pool, nullptr);
            if (slot.done) vkDestroyFence(mDevice, slot.done, nullptr);
            if (slot.acquired) vkDestroySemaphore(mDevice, slot.acquired, nullptr);
            if (slot.queries) vkDestroyQueryPool(mDevice, slot.queries, nullptr);
            slot = Slot{};
        }
        for (VkDescriptorPool p : mMaterialPools) vkDestroyDescriptorPool(mDevice, p, nullptr);
        mMaterialPools.clear();
        mMaterialSets.clear();
        mMaterialViews.clear();
        if (mEmptySetLayout) vkDestroyDescriptorSetLayout(mDevice, mEmptySetLayout, nullptr);
        if (mMaterialSetLayout) vkDestroyDescriptorSetLayout(mDevice, mMaterialSetLayout, nullptr);
        mEmptySetLayout = mMaterialSetLayout = VK_NULL_HANDLE;
        for (auto& entry : mTextures) DestroyImage(entry.second);
        mTextures.clear();
        mSamplingOf.clear();
        for (auto& entry : mBuffers) DestroyBuffer(entry.second);
        mBuffers.clear();
        for (HostBuffer& b : mSpareStaging) DestroyHostBuffer(b);
        mSpareStaging.clear();
        for (DeviceBuffer& b : mSpareLists) DestroyBuffer(b);
        mSpareLists.clear();
        for (auto& entry : mSamplers) vkDestroySampler(mDevice, entry.second, nullptr);
        mSamplers.clear();
        DestroyImage(mBlack);
        DestroyImage(mTarget);
        DestroyImage(mDepth);
        DestroyImage(mMsaaColor);
        DestroyImage(mMsaaDepth);
        DestroyImage(mShadowDummy);
        if (mShadowSampler) vkDestroySampler(mDevice, mShadowSampler, nullptr);
        mShadowSampler = VK_NULL_HANDLE;
        if (mSampler) vkDestroySampler(mDevice, mSampler, nullptr);
        mSampler = VK_NULL_HANDLE;
        DestroySwapchain();
        upscale::DeviceClosing();
        vkDestroyDevice(mDevice, nullptr);
        mDevice = VK_NULL_HANDLE;
    }
    if (mSurface) vkDestroySurfaceKHR(mInstance, mSurface, nullptr);
    if (mMessenger) {
        if (auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(InstanceProc(mInstance, "vkDestroyDebugUtilsMessengerEXT")))
            destroy(mInstance, mMessenger, nullptr);
        mMessenger = VK_NULL_HANDLE;
        const ValidationReports& r = Reports();
        LogInfo("Vulkan validation: %llu reports, %zu kinds", (unsigned long long)r.total, r.counts.size());
        for (const auto& [id, n] : r.counts) {
            auto name = r.names.find(id);
            LogInfo("  %6llu x %s", (unsigned long long)n, name != r.names.end() ? name->second.c_str() : "(no name)");
        }
    }
    if (mInstance) vkDestroyInstance(mInstance, nullptr);
    mSurface = VK_NULL_HANDLE;
    mInstance = VK_NULL_HANDLE;
    mRendering = false;
}

// ------------------------------------------------------------------------------------------ memory

uint32_t Device::MemoryType(uint32_t bits, VkMemoryPropertyFlags flags) const {
    for (uint32_t i = 0; i < mMemory.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mMemory.memoryTypes[i].propertyFlags & flags) == flags) return i;
    return UINT32_MAX;
}

bool Device::CreateHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage, HostBuffer& out, bool inVideoMemory) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(mDevice, &info, nullptr, &out.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(mDevice, out.buffer, &req);
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocate.allocationSize = req.size;
    constexpr VkMemoryPropertyFlags kMapped = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    bool made = false;
    if (inVideoMemory) {   // (the BAR may be small or full: then the PC's)
        allocate.memoryTypeIndex = MemoryType(req.memoryTypeBits, kMapped | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        made = allocate.memoryTypeIndex != UINT32_MAX &&
               vkAllocateMemory(mDevice, &allocate, nullptr, &out.memory) == VK_SUCCESS;
    }
    if (!made) {
        allocate.memoryTypeIndex = MemoryType(req.memoryTypeBits, kMapped);
        made = allocate.memoryTypeIndex != UINT32_MAX &&
               vkAllocateMemory(mDevice, &allocate, nullptr, &out.memory) == VK_SUCCESS;
    }
    if (!made) {
        vkDestroyBuffer(mDevice, out.buffer, nullptr);
        out = HostBuffer{};
        return false;
    }
    vkBindBufferMemory(mDevice, out.buffer, out.memory, 0);
    void* mapped = nullptr;
    vkMapMemory(mDevice, out.memory, 0, VK_WHOLE_SIZE, 0, &mapped);
    out.mapped = static_cast<uint8_t*>(mapped);
    out.size = size;
    out.used = 0;
    return true;
}

void Device::DestroyHostBuffer(HostBuffer& buffer) {
    if (buffer.buffer) vkDestroyBuffer(mDevice, buffer.buffer, nullptr);
    if (buffer.memory) vkFreeMemory(mDevice, buffer.memory, nullptr);   // unmaps too
    buffer = HostBuffer{};
}

namespace {

constexpr VkDeviceSize kSpareLargest = 8ull << 20;   // a staging buffer worth keeping (loading's big textures go)
constexpr size_t kSpareStaging = 32, kSpareLists = 16;

VkDeviceSize RoundedUp(VkDeviceSize bytes, VkDeviceSize least) {   // to a power of two, so that the spare ones fit again
    while (least < bytes) least *= 2;
    return least;
}

}  // namespace

bool Device::TakeStaging(VkDeviceSize size, HostBuffer& out) {
    auto best = mSpareStaging.end();
    for (auto it = mSpareStaging.begin(); it != mSpareStaging.end(); ++it)
        if (it->size >= size && (best == mSpareStaging.end() || it->size < best->size)) best = it;
    if (best != mSpareStaging.end()) {
        out = *best;
        mSpareStaging.erase(best);
        return true;
    }
    return CreateHostBuffer(size > kSpareLargest ? size : RoundedUp(size, 64 << 10), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, out);
}

void Device::KeepStaging(HostBuffer& buffer) {
    if (buffer.size <= kSpareLargest && mSpareStaging.size() < kSpareStaging) mSpareStaging.push_back(buffer);
    else DestroyHostBuffer(buffer);
    buffer = HostBuffer{};
}

void* Device::AllocateFrom(std::vector<HostBuffer>& chunks, VkBufferUsageFlags usage, size_t bytes, VkDeviceSize align,
                           VkBuffer& buffer, VkDeviceSize& offset) {
    for (HostBuffer& chunk : chunks) {
        const VkDeviceSize at = (chunk.used + align - 1) / align * align;
        if (at + bytes <= chunk.size) {
            chunk.used = at + bytes;
            buffer = chunk.buffer;
            offset = at;
            return chunk.mapped + at;
        }
    }
    HostBuffer chunk;
    if (!CreateHostBuffer(std::max<VkDeviceSize>(kChunkBytes, bytes), usage, chunk, true)) return nullptr;
    chunk.used = bytes;
    chunks.push_back(chunk);
    buffer = chunk.buffer;
    offset = 0;
    return chunk.mapped;
}

void* Device::AllocateVertices(size_t bytes, VkBuffer& buffer, VkDeviceSize& offset) {
    return AllocateFrom(mSlots[mSlot].vertexChunks, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, bytes, 16, buffer, offset);
}

void* Device::AllocateUniforms(size_t bytes, VkBuffer& buffer, VkDeviceSize& offset) {
    const VkDeviceSize align = std::max<VkDeviceSize>(16, mProperties.limits.minUniformBufferOffsetAlignment);
    return AllocateFrom(mSlots[mSlot].uniformChunks, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, bytes, align, buffer, offset);
}

VkDescriptorSet Device::AllocateDescriptorSet(VkDescriptorSetLayout layout) {
    Slot& slot = mSlots[mSlot];
    for (;;) {
        if (slot.descriptorPool == slot.descriptorPools.size()) {
            // every kind the programs' sets hold (the lit programs: a dozen textures, the lights' texel buffers)
            const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kSetsPerPool},
                                                  {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, kSetsPerPool},
                                                  {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kSetsPerPool * 12},
                                                  {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, kSetsPerPool * 2}};
            VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = kSetsPerPool;
            info.poolSizeCount = 4;
            info.pPoolSizes = sizes;
            VkDescriptorPool pool = VK_NULL_HANDLE;
            if (vkCreateDescriptorPool(mDevice, &info, nullptr, &pool) != VK_SUCCESS) return VK_NULL_HANDLE;
            slot.descriptorPools.push_back(pool);
        }
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = slot.descriptorPools[slot.descriptorPool];
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &layout;
        VkDescriptorSet set = VK_NULL_HANDLE;
        if (vkAllocateDescriptorSets(mDevice, &allocate, &set) == VK_SUCCESS) return set;
        ++slot.descriptorPool;   // full: the next pool
    }
}

VkDescriptorSet Device::MaterialSet(VkImageView view, VkSampler sampler) {
    const ViewSampler key{view, sampler};
    if (auto it = mMaterialSets.find(key); it != mMaterialSets.end()) return it->second;
    constexpr uint32_t kMaterialsPerPool = 1024;
    if (mMaterialPools.empty() || mMaterialPoolUsed == kMaterialsPerPool) {
        const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaterialsPerPool};
        VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        info.maxSets = kMaterialsPerPool;
        info.poolSizeCount = 1;
        info.pPoolSizes = &size;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        if (vkCreateDescriptorPool(mDevice, &info, nullptr, &pool) != VK_SUCCESS) return VK_NULL_HANDLE;
        mMaterialPools.push_back(pool);
        mMaterialPoolUsed = 0;
    }
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = mMaterialPools.back();
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &mMaterialSetLayout;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(mDevice, &allocate, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
    ++mMaterialPoolUsed;
    const VkDescriptorImageInfo image{sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(mDevice, 1, &write, 0, nullptr);
    mMaterialSets.emplace(key, set);
    ++mMaterialViews[view];
    return set;
}

// A texture deleted or replaced whose view a material set reads: all of them are made anew from here on; their
// pools go when this frame slot comes round again (with the image itself, when no frame in flight reads them).
void Device::RetireMaterialSets(VkImageView view) {
    if (!view || !mMaterialViews.count(view)) return;
    Slot& slot = mSlots[mSlot];
    slot.deadPools.insert(slot.deadPools.end(), mMaterialPools.begin(), mMaterialPools.end());
    mMaterialPools.clear();
    mMaterialPoolUsed = 0;
    mMaterialSets.clear();
    mMaterialViews.clear();
    ++mMaterialRetired;
}

// ------------------------------------------------------------------------------------------ textures

void Device::DestroyImage(Image& image) {
    for (VkImageView v : image.layerViews) vkDestroyImageView(mDevice, v, nullptr);
    if (image.view) vkDestroyImageView(mDevice, image.view, nullptr);
    if (image.image) vkDestroyImage(mDevice, image.image, nullptr);
    if (image.memory) vkFreeMemory(mDevice, image.memory, nullptr);
    image = Image{};
}

VkCommandBuffer Device::UploadCommands() {
    Slot& slot = mSlots[mSlot];
    if (!slot.recordingUploads) {
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(slot.uploads, &begin);
        slot.recordingUploads = true;
    }
    return slot.uploads;
}

namespace {

VkFormat ToVkFormat(TextureFormat format) {
    switch (format) {
    case TextureFormat::R8: return VK_FORMAT_R8_UNORM;
    case TextureFormat::Bc1: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case TextureFormat::Bc2: return VK_FORMAT_BC2_UNORM_BLOCK;
    case TextureFormat::Bc3: return VK_FORMAT_BC3_UNORM_BLOCK;
    default: return VK_FORMAT_R8G8B8A8_UNORM;
    }
}

}  // namespace

Device::Image Device::MakeTexture(TextureFormat format, int width, int height, const void* pixels) {
    TextureLevel level;
    level.width = std::max(1, width);
    level.height = std::max(1, height);
    level.data = pixels;
    level.bytes = (size_t)level.width * level.height * (format == TextureFormat::R8 ? 1 : 4);
    return MakeImage(format, {level});
}

Device::Image Device::MakeImage(TextureFormat format, const std::vector<TextureLevel>& levels) {
    Image out;
    if (levels.empty()) return out;
    out.width = std::max(1, levels[0].width);
    out.height = std::max(1, levels[0].height);
    const VkFormat vkFormat = ToVkFormat(format);
    out.format = vkFormat;
    out.levels = (uint32_t)levels.size();
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = vkFormat;
    info.extent = {(uint32_t)out.width, (uint32_t)out.height, 1};
    info.mipLevels = (uint32_t)levels.size();
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(mDevice, &info, nullptr, &out.image) != VK_SUCCESS) return Image{};
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(mDevice, out.image, &req);
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocate.allocationSize = req.size;
    allocate.memoryTypeIndex = MemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (allocate.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(mDevice, &allocate, nullptr, &out.memory) != VK_SUCCESS) {
        DestroyImage(out);
        return Image{};
    }
    vkBindImageMemory(mDevice, out.image, out.memory, 0);
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = out.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = vkFormat;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)levels.size(), 0, 1};
    vkCreateImageView(mDevice, &view, nullptr, &out.view);

    const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)levels.size(), 0, 1};
    auto barrier = [&](VkCommandBuffer cmd, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 srcStage,
                       VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = srcStage;
        b.srcAccessMask = srcAccess;
        b.dstStageMask = dstStage;
        b.dstAccessMask = dstAccess;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = out.image;
        b.subresourceRange = all;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &dependency);
    };

    VkCommandBuffer cmd = UploadCommands();
    size_t total = 0;
    bool hasData = true;
    for (const TextureLevel& level : levels) {
        total += (level.bytes + 15) / 16 * 16;
        hasData &= level.data != nullptr;
    }
    HostBuffer staging;
    if (hasData && total > 0 && TakeStaging(total, staging)) {
        mSlots[mSlot].staging.push_back(staging);
        std::vector<VkBufferImageCopy> regions;
        size_t at = 0;
        for (size_t i = 0; i < levels.size(); ++i) {
            std::memcpy(staging.mapped + at, levels[i].data, levels[i].bytes);
            VkBufferImageCopy region{};
            region.bufferOffset = at;
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)i, 0, 1};
            region.imageExtent = {(uint32_t)std::max(1, levels[i].width), (uint32_t)std::max(1, levels[i].height), 1};
            regions.push_back(region);
            at += (levels[i].bytes + 15) / 16 * 16;
        }
        barrier(cmd, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        vkCmdCopyBufferToImage(cmd, staging.buffer, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)regions.size(),
                               regions.data());
        barrier(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        return out;
    }
    barrier(cmd, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
            VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    return out;
}

uint32_t Device::CreateTextureLevels(TextureFormat format, const std::vector<TextureLevel>& levels, const Sampling& sampling) {
    if (!mDevice) return 0;
    Image image = MakeImage(format, levels);
    if (!image.image) return 0;
    const uint32_t id = mNextTexture++;
    mTextures[id] = image;
    mSamplingOf[id] = sampling;
    return id;
}

void Device::SetSampling(uint32_t id, const Sampling& sampling) {
    if (mTextures.count(id)) mSamplingOf[id] = sampling;   // read so from the next draw on
}

VkSampler Device::TextureSampler(uint32_t id) {
    if (auto target = mTextures.find(id); target != mTextures.end() && target->second.compare) return CompareSampler();
    auto it = mSamplingOf.find(id);
    if (it == mSamplingOf.end()) return mSampler;   // the 2D layer's pictures: linear, clamped
    const Sampling& s = it->second;
    for (const auto& entry : mSamplers)
        if (entry.first == s) return entry.second;
    VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    info.magFilter = info.minFilter = s.nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.addressModeU = info.addressModeV = info.addressModeW =
        s.repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.minLod = 0.f;
    info.maxLod = (float)std::max(0, s.maxLevel);
    info.anisotropyEnable = s.anisotropy > 1.f && s.maxLevel > 0 ? VK_TRUE : VK_FALSE;
    info.maxAnisotropy = std::min(s.anisotropy, mProperties.limits.maxSamplerAnisotropy);
    VkSampler sampler = VK_NULL_HANDLE;
    if (vkCreateSampler(mDevice, &info, nullptr, &sampler) != VK_SUCCESS) return mSampler;
    mSamplers.emplace_back(s, sampler);
    return sampler;
}

// ------------------------------------------------------------------------------------------ buffers

bool Device::AllocateBuffer(DeviceBuffer& out, VkBufferUsageFlags usage, size_t bytes, VkMemoryPropertyFlags flags) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = bytes;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(mDevice, &info, nullptr, &out.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(mDevice, out.buffer, &req);
    VkMemoryAllocateFlagsInfo addressed{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    addressed.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) allocate.pNext = &addressed;
    allocate.allocationSize = req.size;
    allocate.memoryTypeIndex = MemoryType(req.memoryTypeBits, flags);
    if (allocate.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(mDevice, &allocate, nullptr, &out.memory) != VK_SUCCESS) {
        DestroyBuffer(out);
        return false;
    }
    vkBindBufferMemory(mDevice, out.buffer, out.memory, 0);
    out.size = bytes;
    if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) {
        VkBufferDeviceAddressInfo where{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
        where.buffer = out.buffer;
        out.address = vkGetBufferDeviceAddress(mDevice, &where);
    }
    return true;
}

uint32_t Device::CreateBuffer(VkBufferUsageFlags usage, const void* data, size_t bytes, VkFormat texelFormat) {
    if (!mDevice || bytes == 0) return 0;
    DeviceBuffer out;
    usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    // milestone S.5: the models' and the men's vertices and indices go into acceleration structures, and the ray
    // queries read a hit's texture coordinates through their addresses
    if (mHasRayQuery && (usage & (VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT)))
        usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    // a list made anew every frame (the lights'): a spare one, or one with room for the next frames' too
    const bool list = usage == (VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    size_t room = bytes;
    if (list) {
        for (auto it = mSpareLists.begin(); it != mSpareLists.end(); ++it) {
            if (it->texelFormat != texelFormat || it->size < bytes) continue;
            out = *it;
            mSpareLists.erase(it);
            break;
        }
        room = (size_t)RoundedUp(bytes, 64 << 10);
        if (room / 4 > MaxTexelBufferElements()) room = bytes;   // (4 bytes: the smallest element used)
    }
    if (!out.buffer && !AllocateBuffer(out, usage, room, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) return 0;
    out.texelFormat = texelFormat;
    out.spare = list;
    if (texelFormat != VK_FORMAT_UNDEFINED && !out.view) {
        VkBufferViewCreateInfo view{VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO};
        view.buffer = out.buffer;
        view.format = texelFormat;
        view.range = VK_WHOLE_SIZE;
        if (vkCreateBufferView(mDevice, &view, nullptr, &out.view) != VK_SUCCESS) {
            DestroyBuffer(out);
            return 0;
        }
    }
    if (data) {
        HostBuffer staging;
        if (TakeStaging(bytes, staging)) {
            std::memcpy(staging.mapped, data, bytes);
            mSlots[mSlot].staging.push_back(staging);
            VkBufferCopy region{0, 0, bytes};
            VkCommandBuffer cmd = UploadCommands();
            vkCmdCopyBuffer(cmd, staging.buffer, out.buffer, 1, &region);
            VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
            barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            // (milestone S.5: also the acceleration structure builds and the compute shaders)
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT;
            VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dependency.memoryBarrierCount = 1;
            dependency.pMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(cmd, &dependency);
        }
    }
    const uint32_t id = mNextBuffer++;
    mBuffers[id] = out;
    return id;
}

uint32_t Device::CreateMappedBuffer(VkBufferUsageFlags usage, size_t bytes, void** mapped) {
    if (!mDevice || bytes == 0) return 0;
    DeviceBuffer out;
    if (!AllocateBuffer(out, usage, bytes, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
        return 0;
    if (vkMapMemory(mDevice, out.memory, 0, VK_WHOLE_SIZE, 0, mapped) != VK_SUCCESS) {
        DestroyBuffer(out);
        return 0;
    }
    const uint32_t id = mNextBuffer++;
    mBuffers[id] = out;
    return id;
}

VkDeviceAddress Device::BufferAddress(uint32_t id) const {
    auto it = mBuffers.find(id);
    return it == mBuffers.end() ? 0 : it->second.address;
}

VkDeviceSize Device::BufferSize(uint32_t id) const {
    auto it = mBuffers.find(id);
    return it == mBuffers.end() ? 0 : it->second.size;
}

void Device::DeleteBuffer(uint32_t id) {
    auto it = mBuffers.find(id);
    if (it == mBuffers.end()) return;
    mSlots[mSlot].deadBuffers.push_back(it->second);
    mBuffers.erase(it);
}

VkBuffer Device::BufferHandle(uint32_t id) const {
    auto it = mBuffers.find(id);
    return it == mBuffers.end() ? VK_NULL_HANDLE : it->second.buffer;
}

VkBufferView Device::BufferView(uint32_t id) const {
    auto it = mBuffers.find(id);
    return it == mBuffers.end() ? VK_NULL_HANDLE : it->second.view;
}

void Device::DestroyBuffer(DeviceBuffer& buffer) {
    if (buffer.view) vkDestroyBufferView(mDevice, buffer.view, nullptr);
    if (buffer.buffer) vkDestroyBuffer(mDevice, buffer.buffer, nullptr);
    if (buffer.memory) vkFreeMemory(mDevice, buffer.memory, nullptr);
    buffer = DeviceBuffer{};
}

uint32_t Device::CreateTexture(TextureFormat format, int width, int height, const void* pixels) {
    if (!mDevice) return 0;
    Image image = MakeTexture(format, width, height, pixels);
    if (!image.image) return 0;
    const uint32_t id = mNextTexture++;
    mTextures[id] = image;
    return id;
}

void Device::UpdateTexture(uint32_t id, TextureFormat format, int width, int height, const void* pixels) {
    auto it = mTextures.find(id);
    if (it == mTextures.end()) return;
    const Image& old = it->second;
    if (pixels && old.width == width && old.height == height && old.levels == 1 && old.format == ToVkFormat(format) &&
        (format == TextureFormat::R8 || format == TextureFormat::Rgba8)) {
        UpdateTextureRegion(id, format, 0, 0, width, height, pixels, width);   // the minimap, many times a second
        return;
    }
    // a new image: the old one may still be read by a frame in flight (it goes when this slot comes round again)
    Image image = MakeTexture(format, width, height, pixels);
    if (!image.image) return;
    RetireMaterialSets(it->second.view);
    mSlots[mSlot].deadImages.push_back(it->second);
    it->second = image;
}

void Device::UpdateTextureRegion(uint32_t id, TextureFormat format, int x, int y, int w, int h, const void* pixels,
                                 int rowPixels) {
    auto it = mTextures.find(id);
    if (!mDevice || it == mTextures.end() || w <= 0 || h <= 0 || !pixels) return;
    const size_t pixel = format == TextureFormat::R8 ? 1 : 4;
    const size_t row = (size_t)w * pixel, bytes = row * h;
    HostBuffer staging;
    if (!TakeStaging(bytes, staging)) return;
    for (int r = 0; r < h; ++r)
        std::memcpy(staging.mapped + r * row, (const uint8_t*)pixels + (size_t)r * rowPixels * pixel, row);
    mSlots[mSlot].staging.push_back(staging);
    VkCommandBuffer cmd = UploadCommands();
    // the frames before may still read it: their reads come before in the queue, which the barrier waits for
    ImageBarrier(cmd, it->second.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageOffset = {x, y, 0};
    region.imageExtent = {(uint32_t)w, (uint32_t)h, 1};
    vkCmdCopyBufferToImage(cmd, staging.buffer, it->second.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    ImageBarrier(cmd, it->second.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

void Device::DeleteTexture(uint32_t id) {
    auto it = mTextures.find(id);
    if (it == mTextures.end()) return;
    mSamplingOf.erase(id);
    RetireMaterialSets(it->second.view);
    mSlots[mSlot].deadImages.push_back(it->second);
    mTextures.erase(it);
}

VkImageView Device::TextureView(uint32_t id) const {
    auto it = mTextures.find(id);
    return it == mTextures.end() ? mBlack.view : it->second.view;
}

// ------------------------------------------------------------------------------------------ frames

void Device::CreateTarget(int width, int height) {
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = FrameFormat();
    info.extent = {(uint32_t)width, (uint32_t)height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    // (transfer dst: BlitToFrame copies the scene onto it)
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                 VK_IMAGE_USAGE_SAMPLED_BIT;
    vkCreateImage(mDevice, &info, nullptr, &mTarget.image);
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(mDevice, mTarget.image, &req);
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocate.allocationSize = req.size;
    allocate.memoryTypeIndex = MemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    vkAllocateMemory(mDevice, &allocate, nullptr, &mTarget.memory);
    vkBindImageMemory(mDevice, mTarget.image, mTarget.memory, 0);
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = mTarget.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = FrameFormat();
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCreateImageView(mDevice, &view, nullptr, &mTarget.view);
    mTarget.width = mTargetWidth = width;
    mTarget.height = mTargetHeight = height;
    mDepth = MakeTargetImage(width, height, DepthFormat(), true, 1, 1, false, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
}

void Device::ShadowDummy(VkImageView& view, VkSampler& sampler) {
    if (!mShadowDummy.image) {
        mShadowDummy = MakeTargetImage(1, 1, DepthFormat(), true, 1, 1, false,
                                       VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        VkCommandBuffer cmd = UploadCommands();
        ImageBarrier(cmd, mShadowDummy.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_IMAGE_ASPECT_DEPTH_BIT);
        const VkClearDepthStencilValue far{1.f, 0};
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        vkCmdClearDepthStencilImage(cmd, mShadowDummy.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &far, 1, &range);
        ImageBarrier(cmd, mShadowDummy.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                     VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    view = mShadowDummy.view;
    sampler = CompareSampler();
}

VkSampler Device::CompareSampler() {
    if (!mShadowSampler) {   // as OpenGL's GL_COMPARE_REF_TO_TEXTURE / GL_LEQUAL, linear: four taps compared
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = VK_FILTER_LINEAR;
        info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.compareEnable = VK_TRUE;
        info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        vkCreateSampler(mDevice, &info, nullptr, &mShadowSampler);
    }
    return mShadowSampler;
}

void Device::BeginCommands() {
    Slot& slot = mSlots[mSlot];
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(slot.commands, &begin);
    slot.recordingCommands = true;
    if (mProfile) {
        if (slot.marks.empty()) vkCmdResetQueryPool(slot.commands, slot.queries, 0, kMaxMarks);
        Mark("(start)");
    }
}

void Device::Mark(const char* label) {
    Slot& slot = mSlots[mSlot];
    if (!mProfile || !slot.recordingCommands || slot.marks.size() >= kMaxMarks) return;
    vkCmdWriteTimestamp2(slot.commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.queries, (uint32_t)slot.marks.size());
    slot.marks.emplace_back(label);
}

void Device::ReadMarks(Slot& slot) {
    if (slot.marks.size() < 2) {
        slot.marks.clear();
        return;
    }
    std::vector<uint64_t> stamps(slot.marks.size());
    if (vkGetQueryPoolResults(mDevice, slot.queries, 0, (uint32_t)stamps.size(), stamps.size() * sizeof(uint64_t),
                              stamps.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
        const double toMs = mProperties.limits.timestampPeriod / 1e6;
        for (size_t i = 0; i + 1 < stamps.size(); ++i)
            if (slot.marks[i] != "(end)")   // from a submit to the next commands: the CPU's time, not the GPU's
                mMarkTotals[slot.marks[i]] += (double)(stamps[i + 1] - stamps[i]) * toMs;
        ++mMarkedFrames;
    }
    slot.marks.clear();
}

void Device::ReportMarks() {
    if (!mMarkedFrames) return;
    std::vector<std::pair<std::string, double>> rows(mMarkTotals.begin(), mMarkTotals.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    double sum = 0;
    for (const auto& r : rows) sum += r.second;
    LogInfo("Vulkan GPU profile: %.2f ms per frame over %llu frames", sum / (double)mMarkedFrames,
            (unsigned long long)mMarkedFrames);
    for (const auto& r : rows) LogInfo("  %8.3f ms  %s", r.second / (double)mMarkedFrames, r.first.c_str());
    LogInfo("Vulkan CPU: %.3f ms per frame in vkQueueSubmit, %.3f ms waiting for the GPU (test runs' measuring), "
            "%.3f ms acquiring, %.3f ms presenting, %.3f ms waiting for a frame slot",
            mSubmitMs / (double)mMarkedFrames, mWaitMs / (double)mMarkedFrames, mAcquireMs / (double)mMarkedFrames,
            mPresentMs / (double)mMarkedFrames, mSlotWaitMs / (double)mMarkedFrames);
    const Draws::Counts& n = GetDraws().Counted();
    const double frames = (double)mMarkedFrames;
    LogInfo("Vulkan draws per frame: %.0f draws, %.0f descriptor sets written, %.0f KB of uniforms, %.1f pipeline look-ups",
            n.draws / frames, n.sets / frames, n.blockBytes / frames / 1024.0, n.pipelineMisses / frames);
    LogInfo("Vulkan material sets: %zu kept, made anew %llu times", mMaterialSets.size(),
            (unsigned long long)mMaterialRetired);
}

void Device::BeginRendering(bool clear) {
    const bool msaa = mScenePass && mSceneSamples > 1;
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = msaa ? mMsaaColor.view : mTarget.view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if (msaa) {   // resolved into the frame at the end of each part of the pass
        color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        color.resolveImageView = mTarget.view;
        color.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    const bool clearToColor = !clear && mColorClearPending;
    mColorClearPending = false;
    color.loadOp = clear || clearToColor ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (clearToColor) color.clearValue.color = {{mClearColor[0], mClearColor[1], mClearColor[2], mClearColor[3]}};
    else color.clearValue.color = {{0.f, 0.f, 0.f, 1.f}};
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = {{0, 0}, {(uint32_t)mTargetWidth, (uint32_t)mTargetHeight}};
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (mScenePass) {
        depth.imageView = msaa ? mMsaaDepth.view : mDepth.view;
        depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depth.loadOp = mDepthCleared ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth.clearValue.depthStencil = {1.f, 0};
        info.pDepthAttachment = &depth;
        mDepthCleared = true;
    }
    VkCommandBuffer cmd = Commands();
    if (mProfile) Mark(mScenePass ? (mSceneSamples > 1 ? "scene (multisampled)" : "scene") : "frame");
    vkCmdBeginRendering(cmd, &info);
    ++mPassSerial;
    mPassFormats = PassFormats{};
    mPassFormats.color[0] = FrameFormat();
    mPassFormats.depth = mScenePass ? DepthFormat() : VK_FORMAT_UNDEFINED;
    mPassFormats.samples = msaa ? (VkSampleCountFlagBits)mSceneSamples : VK_SAMPLE_COUNT_1_BIT;
    mPassWidth = mTargetWidth;
    mPassHeight = mTargetHeight;
    // y up, as OpenGL: the viewport starts at the bottom and has a negative height (Vulkan 1.1)
    VkViewport viewport{0.f, (float)mTargetHeight, (float)mTargetWidth, -(float)mTargetHeight, 0.f, 1.f};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, {(uint32_t)mTargetWidth, (uint32_t)mTargetHeight}};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    mRendering = true;
}

void Device::EndRendering() {
    if (!mRendering) return;
    vkCmdEndRendering(Commands());
    mRendering = false;
}

void Device::Submit(VkSemaphore wait, VkSemaphore signal) {
    Slot& slot = mSlots[mSlot];
    VkCommandBuffer buffers[2];
    uint32_t count = 0;
    if (slot.recordingUploads) {
        vkEndCommandBuffer(slot.uploads);
        buffers[count++] = slot.uploads;
        slot.recordingUploads = false;
    }
    if (slot.recordingCommands) {
        Mark("(end)");
        vkEndCommandBuffer(slot.commands);
        buffers[count++] = slot.commands;
        slot.recordingCommands = false;
    }
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    info.waitSemaphoreCount = wait ? 1 : 0;
    info.pWaitSemaphores = &wait;
    info.pWaitDstStageMask = &waitStage;
    info.commandBufferCount = count;
    info.pCommandBuffers = buffers;
    info.signalSemaphoreCount = signal ? 1 : 0;
    info.pSignalSemaphores = &signal;
    if (mLost) return;
    const Uint64 before = mProfile ? SDL_GetPerformanceCounter() : 0;
    Check(vkQueueSubmit(mQueue, 1, &info, slot.done), "vkQueueSubmit");   // failed: the fence never comes, so lost
    if (mProfile) mSubmitMs += 1000.0 * (double)(SDL_GetPerformanceCounter() - before) / (double)SDL_GetPerformanceFrequency();
}

bool Device::Check(VkResult result, const char* what) {
    if (result == VK_SUCCESS) return true;
    if (mLost) return false;
    mLost = true;
    LogError("Vulkan: %s failed (%d): the graphics card stopped; the game quits", what, (int)result);
    if (mWindow && (SDL_GetWindowFlags(mWindow) & SDL_WINDOW_SHOWN) && !(SDL_GetWindowFlags(mWindow) & SDL_WINDOW_HIDDEN))
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Gangland Reborn",
                                 "The graphics card stopped responding (Vulkan device lost).\n\n"
                                 "The game has to quit. Updating the graphics driver may help, or choosing "
                                 "OpenGL under Settings, Graphics, Renderer.\n\n"
                                 "Die Grafikkarte reagiert nicht mehr (Vulkan-Ger\xC3\xA4t verloren).\n\n"
                                 "Das Spiel muss beendet werden. Ein neuer Grafiktreiber kann helfen, oder "
                                 "OpenGL unter Einstellungen, Grafik, Renderer.",
                                 mWindow);
    SDL_Event quit{};
    quit.type = SDL_QUIT;
    SDL_PushEvent(&quit);
    return false;
}

bool Device::WaitFence(VkFence fence, double& ms) {
    if (mLost) return false;
    const Uint64 from = mProfile ? SDL_GetPerformanceCounter() : 0;
    const bool waited = Check(vkWaitForFences(mDevice, 1, &fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    if (mProfile) ms += 1000.0 * (double)(SDL_GetPerformanceCounter() - from) / (double)SDL_GetPerformanceFrequency();
    return waited;
}

void Device::ReleaseSlot(Slot& slot) {
    for (Image& image : slot.deadImages) DestroyImage(image);
    slot.deadImages.clear();
    for (DeviceBuffer& buffer : slot.deadBuffers) {
        if (buffer.spare && mSpareLists.size() < kSpareLists) mSpareLists.push_back(buffer);
        else DestroyBuffer(buffer);
    }
    slot.deadBuffers.clear();
    for (HostBuffer& b : slot.staging) KeepStaging(b);
    slot.staging.clear();
    for (HostBuffer& b : slot.vertexChunks) b.used = 0;
    for (HostBuffer& b : slot.uniformChunks) b.used = 0;
    for (VkDescriptorPool p : slot.descriptorPools) vkResetDescriptorPool(mDevice, p, 0);
    slot.descriptorPool = 0;
    for (VkDescriptorPool p : slot.deadPools) vkDestroyDescriptorPool(mDevice, p, nullptr);
    slot.deadPools.clear();
}

void Device::PrepareSlot(Slot& slot) {
    if (!WaitFence(slot.done, mSlotWaitMs)) return;   // lost: the slot's things stay until Shutdown
    if (mProfile) ReadMarks(slot);
    vkResetFences(mDevice, 1, &slot.done);
    ReleaseSlot(slot);
    vkResetCommandPool(mDevice, slot.pool, 0);
}

void Device::FinishUndrawnFrame() {
    if (!mDevice || mLost) return;
    const Slot& slot = mSlots[mSlot];
    if (!slot.recordingCommands && !slot.recordingUploads && slot.staging.empty() && slot.deadImages.empty() && slot.deadBuffers.empty() &&
        slot.deadPools.empty())
        return;
    EndRendering();   // a drawn frame that was not shown (tests): finished here, as BeginFrame would
    Submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
    Advance();
}

void Device::Advance() {
    mSlot = (mSlot + 1) % kSlots;
    PrepareSlot(mSlots[mSlot]);
}

void Device::BeginFrame(int width, int height) {
    if (!mDevice || mLost) return;
    if (mRendering || mSlots[mSlot].recordingCommands) {   // the last frame was not shown (tests): just finish it
        EndRendering();
        Submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
        Advance();
    }
    width = std::max(1, width);
    height = std::max(1, height);
    if (width != mTargetWidth || height != mTargetHeight) {
        vkDeviceWaitIdle(mDevice);
        DestroyImage(mTarget);
        DestroyImage(mDepth);
        DestroyImage(mMsaaColor);
        DestroyImage(mMsaaDepth);
        CreateTarget(width, height);
    }
    BeginCommands();
    ++mFrameSerial;
    mScenePass = mInTargetPass = false;
    ImageBarrier(Commands(), mTarget.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
    BeginRendering(true);
}

void Device::ReadFrame(int width, int height, std::vector<uint8_t>& rgba) {
    rgba.assign((size_t)std::max(0, width) * std::max(0, height) * 4, 0);
    if (!mDevice || mLost || !mSlots[mSlot].recordingCommands || width <= 0 || height <= 0) return;
    const int rowPixels = width;
    width = std::min(width, mTargetWidth);
    height = std::min(height, mTargetHeight);
    HostBuffer readback;
    if (!CreateHostBuffer((VkDeviceSize)width * height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, readback)) return;
    const bool wasRendering = mRendering;
    EndRendering();
    VkCommandBuffer cmd = Commands();
    ImageBarrier(cmd, mTarget.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {(uint32_t)width, (uint32_t)height, 1};
    vkCmdCopyImageToBuffer(cmd, mTarget.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &region);
    ImageBarrier(cmd, mTarget.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COPY_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
    SubmitAndWait();
    // rows from the top, as the image's are; the full width when the frame is narrower than asked
    for (int y = 0; y < height; ++y)
        std::memcpy(&rgba[(size_t)y * rowPixels * 4], readback.mapped + (size_t)y * width * 4, (size_t)width * 4);
    DestroyHostBuffer(readback);
    // the frame goes on: what is drawn next lands on top
    BeginCommands();
    if (wasRendering) BeginRendering(false);
}

void Device::Present(SDL_Window* window) {
    if (!mDevice || mLost || !mSlots[mSlot].recordingCommands) return;
    EndRendering();
    int drawW = 0, drawH = 0;
    SDL_Vulkan_GetDrawableSize(window, &drawW, &drawH);
    if (mSwapchainStale || !mSwapchain || (uint32_t)drawW != mSwapchainExtent.width ||
        (uint32_t)drawH != mSwapchainExtent.height) {
        vkDeviceWaitIdle(mDevice);
        CreateSwapchain(window);
    }
    Slot& slot = mSlots[mSlot];
    uint32_t index = 0;
    VkResult acquired = VK_ERROR_OUT_OF_DATE_KHR;
    const Uint64 acquireFrom = mProfile ? SDL_GetPerformanceCounter() : 0;
    if (mSwapchain && mSwapchainExtent.width > 0)
        acquired = vkAcquireNextImageKHR(mDevice, mSwapchain, UINT64_MAX, slot.acquired, VK_NULL_HANDLE, &index);
    if (mProfile) mAcquireMs += 1000.0 * (double)(SDL_GetPerformanceCounter() - acquireFrom) / (double)SDL_GetPerformanceFrequency();
    if (acquired == VK_ERROR_DEVICE_LOST) Check(acquired, "vkAcquireNextImageKHR");
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {   // not shown this time (minimised, resized)
        mSwapchainStale = true;
        Submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
        Advance();
        return;
    }
    Mark("present (copy to the window)");
    VkCommandBuffer cmd = Commands();
    const VkImage image = mSwapchainImages[index];
    ImageBarrier(cmd, mTarget.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    ImageBarrier(cmd, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_PIPELINE_STAGE_2_BLIT_BIT, 0, VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkImageBlit blit{};
    blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {mTargetWidth, mTargetHeight, 1};
    blit.dstOffsets[1] = {(int32_t)mSwapchainExtent.width, (int32_t)mSwapchainExtent.height, 1};
    vkCmdBlitImage(cmd, mTarget.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                   &blit, VK_FILTER_LINEAR);
    ImageBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                 VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, 0);
    Submit(slot.acquired, mRendered[index]);
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &mRendered[index];
    present.swapchainCount = 1;
    present.pSwapchains = &mSwapchain;
    present.pImageIndices = &index;
    const Uint64 presentFrom = mProfile ? SDL_GetPerformanceCounter() : 0;
    const VkResult shown = vkQueuePresentKHR(mQueue, &present);
    if (mProfile) mPresentMs += 1000.0 * (double)(SDL_GetPerformanceCounter() - presentFrom) / (double)SDL_GetPerformanceFrequency();
    if (shown == VK_ERROR_DEVICE_LOST) Check(shown, "vkQueuePresentKHR");
    if (shown != VK_SUCCESS) mSwapchainStale = true;   // out of date or suboptimal: made again next frame
    Advance();
}

void Device::WaitIdle() {
    if (mDevice) vkDeviceWaitIdle(mDevice);
}

void Device::SubmitAndWait() {
    Submit(VK_NULL_HANDLE, VK_NULL_HANDLE);
    Slot& slot = mSlots[mSlot];
    if (!WaitFence(slot.done, mWaitMs)) return;
    vkResetFences(mDevice, 1, &slot.done);
    vkResetCommandPool(mDevice, slot.pool, 0);
}

void Device::Finish() {
    if (!mDevice || mLost) return;
    if (!mSlots[mSlot].recordingCommands) {
        vkDeviceWaitIdle(mDevice);
        return;
    }
    const bool wasRendering = mRendering;
    EndRendering();
    SubmitAndWait();
    BeginCommands();
    if (wasRendering) BeginRendering(false);
}

bool Device::SetSwapInterval(int interval) {
    auto has = [&](VkPresentModeKHR m) { return std::find(mPresentModes.begin(), mPresentModes.end(), m) != mPresentModes.end(); };
    if (interval < 0 && !has(VK_PRESENT_MODE_FIFO_RELAXED_KHR)) return false;
    if (interval == 0 && !has(VK_PRESENT_MODE_IMMEDIATE_KHR) && !has(VK_PRESENT_MODE_MAILBOX_KHR)) return false;
    if (interval != mSwapInterval) {
        mSwapInterval = interval;
        mSwapchainStale = true;
    }
    return true;
}

}  // namespace reborn::vk

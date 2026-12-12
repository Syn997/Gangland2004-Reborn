// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/vk/vk_api.h - Vulkan's functions, loaded at run time (milestone S.3)
// =====================================================================================================
//  Reborn does not link vulkan-1.lib: SDL loads the driver's loader (vulkan-1.dll) when a window is made with
//  SDL_WINDOW_VULKAN, and these pointers are filled from it (vk::LoadGlobal / LoadInstance / LoadDevice). A PC
//  without Vulkan simply keeps OpenGL. The declarations come from the Khronos headers that SDL2 ships.
// =====================================================================================================
#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

// the functions before an instance exists
#define REBORN_VK_GLOBAL(X) \
    X(vkCreateInstance) X(vkEnumerateInstanceExtensionProperties) X(vkEnumerateInstanceLayerProperties) \
    X(vkEnumerateInstanceVersion)

#define REBORN_VK_INSTANCE(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceFormatProperties) X(vkCreateDevice) \
    X(vkGetDeviceProcAddr) X(vkEnumerateDeviceExtensionProperties) X(vkDestroySurfaceKHR) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR)

#define REBORN_VK_DEVICE(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkQueueSubmit) X(vkQueueWaitIdle) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) \
    X(vkQueuePresentKHR) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkResetCommandPool) X(vkAllocateCommandBuffers) \
    X(vkBeginCommandBuffer) X(vkEndCommandBuffer) \
    X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) \
    X(vkCreateSemaphore) X(vkDestroySemaphore) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkUnmapMemory) \
    X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateSampler) X(vkDestroySampler) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) \
    X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
    X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
    X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkAllocateDescriptorSets) X(vkResetDescriptorPool) \
    X(vkUpdateDescriptorSets) \
    X(vkCmdPipelineBarrier2) X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdCopyBufferToImage) \
    X(vkCmdCopyImageToBuffer) X(vkCmdCopyBuffer) X(vkCmdBlitImage) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) \
    X(vkCmdBindVertexBuffers) X(vkCmdDraw) X(vkCmdSetViewport) X(vkCmdSetScissor) \
    X(vkCmdBindIndexBuffer) X(vkCmdDrawIndexed) X(vkCmdClearDepthStencilImage) \
    X(vkCreateBufferView) X(vkDestroyBufferView) X(vkCmdCopyImage) X(vkCmdClearAttachments) \
    X(vkGetBufferDeviceAddress) X(vkCreateComputePipelines) X(vkCmdDispatch) X(vkCmdPushConstants) \
    X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp2) X(vkGetQueryPoolResults)

// milestone S.5: ray tracing (VK_KHR_acceleration_structure, VK_KHR_ray_query); loaded only where the device has them
#define REBORN_VK_RAYTRACING(X) \
    X(vkCreateAccelerationStructureKHR) X(vkDestroyAccelerationStructureKHR) \
    X(vkGetAccelerationStructureBuildSizesKHR) X(vkCmdBuildAccelerationStructuresKHR) \
    X(vkGetAccelerationStructureDeviceAddressKHR)

namespace reborn::vk {

#define REBORN_VK_DECLARE(name) extern PFN_##name name;
REBORN_VK_GLOBAL(REBORN_VK_DECLARE)
REBORN_VK_INSTANCE(REBORN_VK_DECLARE)
REBORN_VK_DEVICE(REBORN_VK_DECLARE)
REBORN_VK_RAYTRACING(REBORN_VK_DECLARE)
#undef REBORN_VK_DECLARE

/// From the loader SDL opened (SDL_Vulkan_GetVkGetInstanceProcAddr). False: no Vulkan on this PC.
bool LoadGlobal(void* getInstanceProcAddr);
bool LoadInstance(VkInstance instance);
/// An instance function outside the lists above (an extension's, e.g. VK_EXT_debug_utils); null when missing.
PFN_vkVoidFunction InstanceProc(VkInstance instance, const char* name);
bool LoadDevice(VkDevice device);
/// Milestone S.5: the ray tracing functions (false: one is missing; they stay null).
bool LoadRayTracing(VkDevice device);

}  // namespace reborn::vk

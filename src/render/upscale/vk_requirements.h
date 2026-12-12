// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/upscale/vk_requirements.h - What the upscalers need of the Vulkan instance and device (milestone S.4)
// =====================================================================================================
//  Some upscalers (XeSS) need extensions and features that only the instance and device being made can switch on.
//  vk::Device asks here while it makes them; an upscaler whose library is not there adds nothing. If the device
//  cannot be made with the additions, it is made without them and those upscalers are not offered.
//
//  DLSS goes through NVIDIA's Streamline, which must see Vulkan from the start: when its interposer is there (and
//  signed by NVIDIA), Vulkan's functions are taken through it (LoaderEntry), so that it adds what it needs to the
//  instance and the device, its queues, and follows the swap chain.
// =====================================================================================================
#pragma once

#include "render/backend/vk/vk_api.h"

#include <vector>

namespace reborn::upscale {

/// Before anything of Vulkan: the vkGetInstanceProcAddr to load Vulkan through (Streamline's when it started, else
/// `loader`, the loader's own).
void* LoaderEntry(void* loader);
/// The device is made (Streamline: is DLSS supported on it).
void DeviceMade(VkInstance instance, VkPhysicalDevice physical, VkDevice device);
/// Before the device is destroyed (Streamline shuts down).
void DeviceClosing();
/// Before vkCreateInstance: instance extensions to add (only ones the loader offers) and the lowest API version.
void AddInstanceRequirements(std::vector<const char*>& extensions, uint32_t& apiVersion);
/// Before vkCreateDevice: device extensions to add and the features, patched into the chain that `features` points
/// to (VkPhysicalDeviceFeatures2 and its pNext structures; may come back pointing to a longer chain).
void AddDeviceRequirements(VkInstance instance, VkPhysicalDevice physical, std::vector<const char*>& extensions,
                           void*& features);
/// The device could not be made with the additions (it is made without them): the upscalers that need them are off.
void DeviceRequirementsRefused();

}  // namespace reborn::upscale

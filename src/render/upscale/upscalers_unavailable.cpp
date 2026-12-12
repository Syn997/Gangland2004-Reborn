// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/upscale/upscalers_unavailable.cpp - FSR 3, DLSS and XeSS where their libraries do not exist
// =====================================================================================================
//  The vendors' upscalers come as Windows DLLs (fsr3_upscaler.cpp, dlss_upscaler.cpp, xess_upscaler.cpp are
//  built on Windows only). Elsewhere none of them is offered and Vulkan is made without their requirements:
//  Reborn's own TAA and FSR 1 remain.
// =====================================================================================================
#ifndef _WIN32

#include "render/upscale/upscaler.h"
#include "render/upscale/vk_requirements.h"

namespace reborn::upscale {

std::unique_ptr<Upscaler> CreateFsr3() { return nullptr; }
bool Fsr3Available() { return false; }
std::unique_ptr<Upscaler> CreateXess() { return nullptr; }
bool XessAvailable() { return false; }
std::unique_ptr<Upscaler> CreateDlss() { return nullptr; }
bool DlssAvailable() { return false; }

void* LoaderEntry(void* loader) { return loader; }
void DeviceMade(VkInstance, VkPhysicalDevice, VkDevice) {}
void DeviceClosing() {}
void AddInstanceRequirements(std::vector<const char*>&, uint32_t&) {}
void AddDeviceRequirements(VkInstance, VkPhysicalDevice, std::vector<const char*>&, void*&) {}
void DeviceRequirementsRefused() {}

}  // namespace reborn::upscale

#endif  // _WIN32

// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/vk_api.cpp - see vk_api.h
#include "render/backend/vk/vk_api.h"

#include "core/log.h"

namespace reborn::vk {

#define REBORN_VK_DEFINE(name) PFN_##name name = nullptr;
REBORN_VK_GLOBAL(REBORN_VK_DEFINE)
REBORN_VK_INSTANCE(REBORN_VK_DEFINE)
REBORN_VK_DEVICE(REBORN_VK_DEFINE)
REBORN_VK_RAYTRACING(REBORN_VK_DEFINE)
#undef REBORN_VK_DEFINE

namespace {
PFN_vkGetInstanceProcAddr gGetInstanceProcAddr = nullptr;
}

bool LoadGlobal(void* getInstanceProcAddr) {
    gGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(getInstanceProcAddr);
    if (!gGetInstanceProcAddr) return false;
    bool ok = true;
#define REBORN_VK_LOAD(name)                                                                     \
    name = reinterpret_cast<PFN_##name>(gGetInstanceProcAddr(VK_NULL_HANDLE, #name));          \
    if (!name) {                                                                                 \
        LogWarn("Vulkan: %s missing", #name);                                                    \
        ok = false;                                                                              \
    }
    REBORN_VK_GLOBAL(REBORN_VK_LOAD)
#undef REBORN_VK_LOAD
    return ok;
}

bool LoadInstance(VkInstance instance) {
    bool ok = true;
#define REBORN_VK_LOAD(name)                                                                     \
    name = reinterpret_cast<PFN_##name>(gGetInstanceProcAddr(instance, #name));                \
    if (!name) {                                                                                 \
        LogWarn("Vulkan: %s missing", #name);                                                    \
        ok = false;                                                                              \
    }
    REBORN_VK_INSTANCE(REBORN_VK_LOAD)
#undef REBORN_VK_LOAD
    return ok;
}

PFN_vkVoidFunction InstanceProc(VkInstance instance, const char* name) {
    return gGetInstanceProcAddr ? gGetInstanceProcAddr(instance, name) : nullptr;
}

bool LoadDevice(VkDevice device) {
    bool ok = true;
#define REBORN_VK_LOAD(name)                                                                     \
    name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));                   \
    if (!name) {                                                                                 \
        LogWarn("Vulkan: %s missing", #name);                                                    \
        ok = false;                                                                              \
    }
    REBORN_VK_DEVICE(REBORN_VK_LOAD)
#undef REBORN_VK_LOAD
    return ok;
}

bool LoadRayTracing(VkDevice device) {
    bool ok = true;
#define REBORN_VK_LOAD(name)                                                                     \
    name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));                   \
    ok = ok && name != nullptr;
    REBORN_VK_RAYTRACING(REBORN_VK_LOAD)
#undef REBORN_VK_LOAD
    return ok;
}

}  // namespace reborn::vk

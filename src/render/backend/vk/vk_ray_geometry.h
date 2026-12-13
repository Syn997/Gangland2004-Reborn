// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/vk_ray_geometry.h - one batch of the ray scene (milestone S.5, see vk_raytracing.h); apart
// so the renderer's header can keep lists of them without Vulkan's headers
#pragma once

#include <cstdint>

namespace reborn::vk {

/// One batch of a model or a man: its triangles and its texture.
struct RayGeometry {
    uint32_t firstIndex = 0, indexCount = 0;
    uint32_t texture = 0;   // device texture id
    bool cutOut = false;    // tested against the texture's alpha
    uint8_t glass = 0;      // milestone X.A: 1 a solid item's glass (a batch with opacity), 2 a see-through item's
    float opacity = 1.f;    // ... the batch's opacity
};

}  // namespace reborn::vk

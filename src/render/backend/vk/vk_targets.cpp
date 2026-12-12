// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/vk_targets.cpp - the device's render targets and the passes that draw into them (see vk_device.h)
#include "render/backend/vk/vk_device.h"

#include "core/log.h"

#include <algorithm>
#include <cstdio>

namespace reborn::vk {

namespace {

// Targets change between being drawn into, read and copied a few times a frame: the barriers wait for everything
// before and hold everything after (simple, and far from what a frame costs).
void Barrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, uint32_t layers, VkImageLayout from,
             VkImageLayout to) {
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {aspect, 0, 1, 0, layers};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}

}  // namespace

Device::Image Device::MakeTargetImage(int width, int height, VkFormat format, bool depth, int samples, int layers,
                                      bool cube, VkImageUsageFlags usage) {
    Image out;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {(uint32_t)std::max(1, width), (uint32_t)std::max(1, height), 1};
    info.mipLevels = 1;
    info.arrayLayers = (uint32_t)std::max(1, layers);
    info.samples = (VkSampleCountFlagBits)std::max(1, samples);
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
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
    const VkImageAspectFlags aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = out.image;
    view.viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {aspect, 0, 1, 0, info.arrayLayers};
    vkCreateImageView(mDevice, &view, nullptr, &out.view);
    if (info.arrayLayers > 1) {
        for (uint32_t layer = 0; layer < info.arrayLayers; ++layer) {
            VkImageViewCreateInfo one = view;
            one.viewType = VK_IMAGE_VIEW_TYPE_2D;
            one.subresourceRange = {aspect, 0, 1, layer, 1};
            VkImageView v = VK_NULL_HANDLE;
            vkCreateImageView(mDevice, &one, nullptr, &v);
            out.layerViews.push_back(v);
        }
    }
    out.width = info.extent.width;
    out.height = info.extent.height;
    out.depth = depth;
    out.format = format;
    out.samples = info.samples;
    out.layers = info.arrayLayers;
    out.usage = usage;
    return out;
}

void Device::Transition(Image& image, VkImageLayout to) {
    if (image.layout == to || !image.image) return;
    Barrier(Commands(), image.image, image.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, image.layers,
            image.layout, to);
    image.layout = to;
}

// A target drawn on again in the layout it was left in (the multisampled scene after the lamps' shadows): the
// earlier pass's writes finish first (a change of layout waits by itself).
void Device::Hold(Image& image) {
    const VkImageLayout attachment =
        image.depth ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if (image.image && image.layout == attachment)
        Barrier(Commands(), image.image, image.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
                image.layers, attachment, attachment);
}

uint32_t Device::CreateColorTarget(int width, int height, VkFormat format, int samples, bool nearest, bool storage) {
    if (!mDevice) return 0;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (samples <= 1) usage |= VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (storage && samples <= 1) usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    Image image = MakeTargetImage(width, height, format, false, samples, 1, false, usage);
    if (!image.image) return 0;
    const uint32_t id = mNextTexture++;
    mTextures[id] = image;
    if (nearest) {
        Sampling s;
        s.nearest = true;
        mSamplingOf[id] = s;
    }
    return id;
}

uint32_t Device::CreateDepthTarget(int width, int height, bool compare, int samples) {
    if (!mDevice) return 0;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (samples <= 1) usage |= VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    Image image = MakeTargetImage(width, height, DepthFormat(), true, samples, 1, false, usage);
    if (!image.image) return 0;
    image.compare = compare;
    const uint32_t id = mNextTexture++;
    mTextures[id] = image;
    if (!compare) {   // the depth as it is: nearest, clamped
        Sampling nearest;
        nearest.nearest = true;
        mSamplingOf[id] = nearest;
    }
    return id;
}

uint32_t Device::CreateDepthCubeArray(int size, int cubes) {
    if (!mDevice) return 0;
    Image image = MakeTargetImage(size, size, DepthFormat(), true, 1, cubes * 6, true,
                                  VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    if (!image.image) return 0;
    image.compare = true;
    const uint32_t id = mNextTexture++;
    mTextures[id] = image;
    return id;
}

// ------------------------------------------------------------------------------------------ the frame's scene

void Device::BeginScenePass(const float clearColor[4], int samples) {
    if (!mDevice || !mRendering || mScenePass || mInTargetPass) return;
    EndRendering();
    for (int i = 0; i < 4; ++i) mClearColor[i] = clearColor[i];
    mColorClearPending = true;
    mSceneSamples = std::clamp(samples, 1, 8);
    if (mSceneSamples > 1 && (mMsaaColor.samples != (VkSampleCountFlagBits)mSceneSamples ||
                              mMsaaColor.width != mTargetWidth || mMsaaColor.height != mTargetHeight)) {
        vkDeviceWaitIdle(mDevice);
        DestroyImage(mMsaaColor);
        DestroyImage(mMsaaDepth);
        mMsaaColor = MakeTargetImage(mTargetWidth, mTargetHeight, FrameFormat(), false, mSceneSamples, 1, false,
                                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        mMsaaDepth = MakeTargetImage(mTargetWidth, mTargetHeight, DepthFormat(), true, mSceneSamples, 1, false,
                                     VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        if (!mMsaaColor.image || !mMsaaDepth.image) {
            LogWarn("Vulkan: no %dx multisampled scene; drawn without", mSceneSamples);
            DestroyImage(mMsaaColor);
            DestroyImage(mMsaaDepth);
        }
    }
    if (!mMsaaColor.image) mSceneSamples = 1;
    // what was there is not kept (cleared when the pass begins)
    if (mSceneSamples > 1) {
        mMsaaColor.layout = mMsaaDepth.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        Transition(mMsaaColor, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        Transition(mMsaaDepth, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
    } else {
        mDepth.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        Transition(mDepth, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
    }
    mScenePass = true;
    mDepthCleared = false;
    BeginRendering(false);
}

void Device::EndScenePass() {
    if (!mScenePass) return;
    if (mInTargetPass) FinishTargetPass();
    EndRendering();
    mScenePass = false;
    BeginRendering(false);
}

// ------------------------------------------------------------------------------------------ target passes

void Device::BeginTargetPass(const TargetPass& pass) {
    if (!mDevice || !mSlots[mSlot].recordingCommands) return;
    if (mInTargetPass) FinishTargetPass();
    else EndRendering();
    VkRenderingAttachmentInfo colors[2]{};
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    PassFormats formats;
    formats.flipped = false;
    formats.colorCount = 0;
    formats.color[0] = VK_FORMAT_UNDEFINED;
    int width = 0, height = 0;
    auto find = [this](uint32_t id) -> Image* {
        auto it = mTextures.find(id);
        return id && it != mTextures.end() ? &it->second : nullptr;
    };
    for (int i = 0; i < 2; ++i) {
        Image* image = find(pass.color[i]);
        if (!image) break;
        if (pass.clearColor) image->layout = VK_IMAGE_LAYOUT_UNDEFINED;   // all of it is cleared
        else Hold(*image);
        Transition(*image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo& a = colors[i];
        a.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        a.imageView = image->view;
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.loadOp = pass.clearColor ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        if (i == 0) a.clearValue.color = {{pass.clear[0], pass.clear[1], pass.clear[2], pass.clear[3]}};
        if (Image* resolve = find(pass.resolve[i])) {
            resolve->layout = VK_IMAGE_LAYOUT_UNDEFINED;   // overwritten by the resolve
            Transition(*resolve, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            a.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            a.resolveImageView = resolve->view;
            a.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        formats.color[i] = image->format;
        formats.samples = image->samples;
        formats.colorCount = (uint32_t)i + 1;
        width = image->width;
        height = image->height;
    }
    if (Image* image = find(pass.depth)) {
        const bool layer = pass.depthLayer >= 0 && pass.depthLayer < (int)image->layerViews.size();
        // a whole image cleared need not keep what it held; one layer of many must keep the others
        if (pass.clearDepth && image->layers == 1) image->layout = VK_IMAGE_LAYOUT_UNDEFINED;
        else Hold(*image);
        Transition(*image, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
        depth.imageView = layer ? image->layerViews[pass.depthLayer] : image->view;
        depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depth.loadOp = pass.clearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth.clearValue.depthStencil = {1.f, 0};
        if (Image* resolve = find(pass.depthResolve)) {
            resolve->layout = VK_IMAGE_LAYOUT_UNDEFINED;
            Transition(*resolve, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
            depth.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
            depth.resolveImageView = resolve->view;
            depth.resolveImageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        }
        info.pDepthAttachment = &depth;
        formats.depth = image->format;
        formats.samples = image->samples;
        if (!width) width = image->width, height = image->height;
    }
    if (!width) {
        BeginRendering(false);
        return;
    }
    info.renderArea = {{0, 0}, {(uint32_t)width, (uint32_t)height}};
    info.layerCount = 1;
    info.colorAttachmentCount = formats.colorCount;
    info.pColorAttachments = colors;
    VkCommandBuffer cmd = Commands();
    if (mProfile) {
        char label[96];
        std::snprintf(label, sizeof(label), "target %dx%d, %u colour%s%s%s, %dx", width, height, formats.colorCount,
                      info.pDepthAttachment ? ", depth" : "", pass.depthLayer >= 0 ? " (cube face)" : "",
                      pass.resolve[0] || pass.depthResolve ? ", resolved" : "", (int)formats.samples);
        Mark(label);
    }
    vkCmdBeginRendering(cmd, &info);
    ++mPassSerial;
    // not flipped: NDC y -1 lands in row 0, which a texture read finds at v = 0 - as OpenGL's render to texture
    VkViewport viewport{0.f, 0.f, (float)width, (float)height, 0.f, 1.f};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    VkRect2D scissor{{0, 0}, {(uint32_t)width, (uint32_t)height}};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    mRendering = true;
    mInTargetPass = true;
    mTargetPass = pass;
    mPassFormats = formats;
    mPassWidth = width;
    mPassHeight = height;
}

void Device::FinishTargetPass() {
    if (!mInTargetPass) return;
    EndRendering();
    mInTargetPass = false;
    // what can be read is now readable (the multisampled images are only ever drawn into)
    auto readable = [this](uint32_t id) {
        auto it = mTextures.find(id);
        if (id && it != mTextures.end() && it->second.samples == VK_SAMPLE_COUNT_1_BIT)
            Transition(it->second, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    };
    for (int i = 0; i < 2; ++i) {
        readable(mTargetPass.color[i]);
        readable(mTargetPass.resolve[i]);
    }
    readable(mTargetPass.depth);
    readable(mTargetPass.depthResolve);
}

void Device::EndTargetPass() {
    if (!mInTargetPass) return;
    FinishTargetPass();
    BeginRendering(false);   // the frame (or its scene) again, drawn on where it was
}

void Device::ClearAttachments(const float color[4], bool clearColor, bool clearDepth) {
    if (!mRendering) return;
    VkClearAttachment clears[3]{};
    uint32_t count = 0;
    if (clearColor)
        for (uint32_t i = 0; i < mPassFormats.colorCount; ++i) {
            clears[count].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            clears[count].colorAttachment = i;
            if (i == 0) clears[count].clearValue.color = {{color[0], color[1], color[2], color[3]}};
            ++count;
        }
    if (clearDepth && mPassFormats.depth != VK_FORMAT_UNDEFINED) {
        clears[count].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        clears[count].clearValue.depthStencil = {1.f, 0};
        ++count;
    }
    if (count == 0) return;
    VkClearRect rect{};
    rect.rect = {{0, 0}, {(uint32_t)mPassWidth, (uint32_t)mPassHeight}};
    rect.layerCount = 1;
    vkCmdClearAttachments(Commands(), count, clears, 1, &rect);
}

void Device::BlitToFrame(uint32_t color) {
    auto it = mTextures.find(color);
    if (!mDevice || !mSlots[mSlot].recordingCommands || it == mTextures.end()) return;
    if (mInTargetPass) FinishTargetPass();
    else EndRendering();
    Image& source = it->second;
    Mark("blit to the frame");
    VkCommandBuffer cmd = Commands();
    Transition(source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    Barrier(cmd, mTarget.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit region{};
    region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.srcOffsets[1] = {source.width, source.height, 1};
    // row 0 of the target is the bottom of the picture; the frame's row 0 is its top
    region.dstOffsets[0] = {0, mTargetHeight, 0};
    region.dstOffsets[1] = {mTargetWidth, 0, 1};
    const bool same = source.width == mTargetWidth && source.height == mTargetHeight;
    vkCmdBlitImage(cmd, source.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, mTarget.image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, same ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    Barrier(cmd, mTarget.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    Transition(source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    BeginRendering(false);
}

// ------------------------------------------------------------------------------------------ work of others

bool Device::GetImage(uint32_t id, ImageInfo& out) const {
    auto it = mTextures.find(id);
    if (!id || it == mTextures.end()) return false;
    const Image& image = it->second;
    out.image = image.image;
    out.view = image.view;
    out.format = image.format;
    out.width = image.width;
    out.height = image.height;
    out.usage = image.usage;
    out.layout = image.layout;
    return true;
}

VkCommandBuffer Device::BeginExternal() {
    if (!mDevice || !mSlots[mSlot].recordingCommands) return VK_NULL_HANDLE;
    if (mInTargetPass) FinishTargetPass();
    else EndRendering();
    ++mPassSerial;   // what was bound is not assumed afterwards
    Mark("external (upscaler, ray scene, compute)");
    return Commands();
}

void Device::TransitionTexture(uint32_t id, VkImageLayout layout) {
    auto it = mTextures.find(id);
    if (id && it != mTextures.end()) Transition(it->second, layout);
}

void Device::SetLayout(uint32_t id, VkImageLayout layout) {
    auto it = mTextures.find(id);
    if (id && it != mTextures.end()) it->second.layout = layout;
}

void Device::BeginDepthPass(uint32_t target, uint32_t copyFrom) {
    auto it = mTextures.find(target);
    if (!mDevice || !mSlots[mSlot].recordingCommands || it == mTextures.end() || !it->second.depth) return;
    if (mInTargetPass) FinishTargetPass();
    else EndRendering();
    Image& image = it->second;
    auto from = mTextures.find(copyFrom);
    // copyFrom == target: go on drawing into what it holds
    const bool keep = copyFrom == target && image.layout != VK_IMAGE_LAYOUT_UNDEFINED;
    const bool copy = !keep && copyFrom && from != mTextures.end() && from->second.depth &&
                      from->second.layout != VK_IMAGE_LAYOUT_UNDEFINED;
    if (copy) {
        Transition(from->second, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        image.layout = VK_IMAGE_LAYOUT_UNDEFINED;   // all of it is overwritten
        Transition(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageCopy region{};
        region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
        region.extent = {(uint32_t)std::min(image.width, from->second.width),
                         (uint32_t)std::min(image.height, from->second.height), 1};
        vkCmdCopyImage(Commands(), from->second.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        Transition(from->second, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    TargetPass pass;
    pass.depth = target;
    pass.clearDepth = !copy && !keep;
    BeginTargetPass(pass);
}

}  // namespace reborn::vk

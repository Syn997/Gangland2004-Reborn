// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/vk/vk_draw.h - OpenGL's way of drawing, recorded on Vulkan (milestone S.3b)
// =====================================================================================================
//  What render/gfx.h does on Vulkan. The bindings and the state are remembered as OpenGL would hold them
//  (texture units, the model's buffers, blending, depth); DrawIndexed then:
//    * takes the program in use (vk::Program::Current) and copies its uniform block into the frame's memory when
//      it changed since its last draw;
//    * fills a descriptor set: the block and, per sampler, the texture on the unit it reads (nothing bound: a
//      black texture, or a 1 x 1 depth image read with a compare sampler for shadow samplers, as OpenGL's
//      unbound units give);
//    * makes the pipeline for the program, the state, the vertex layout and the pass's formats once and keeps it.
//  Draws go into the device's current pass (Device::BeginScenePass); outside one they are dropped.
// =====================================================================================================
#pragma once

#include "render/backend/vk/vk_api.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn::vk {

class Program;

class Draws {
public:
    void ActiveTexture(int unit) { mUnit = unit; }
    void BindTexture(uint32_t texture);
    void BindModel(uint32_t vertexBuffer, uint32_t indexBuffer);
    void SetBlendFunc(bool additive, bool keepAlpha);
    void EnableBlend(bool on) { mState.blend = on; }
    void EnableDepthTest(bool on) { mState.depthTest = on; }
    void DepthMask(bool write) { mState.depthWrite = write; }
    void DrawIndexed(uint32_t indexCount, uint32_t firstIndex);

    /// A new frame or pass: nothing of the last one's command buffer is assumed bound.
    void Reset();
    /// Frees the pipelines (before the device goes).
    void Release();

    size_t Pipelines() const { return mPipelines.size(); }

private:
    struct State {
        bool blend = false, additive = false, keepAlpha = false;
        bool depthTest = false, depthWrite = true;
    };
    VkPipeline Pipeline(Program& program);

    static constexpr int kUnits = 16;
    int mUnit = 0;
    uint32_t mUnits[kUnits] = {};
    uint32_t mVertexBuffer = 0, mIndexBuffer = 0;
    State mState;
    std::unordered_map<std::string, VkPipeline> mPipelines;

    // what the command buffer has bound (skipped when the next draw needs the same)
    uint64_t mPassSerial = 0;
    VkPipeline mBoundPipeline = VK_NULL_HANDLE;
    VkBuffer mBoundVertices = VK_NULL_HANDLE, mBoundIndices = VK_NULL_HANDLE;
    // the uniform block's copy per program (valid in this frame slot)
    struct BlockCopy {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize offset = 0;
        uint64_t frame = 0;
    };
    std::unordered_map<const Program*, BlockCopy> mBlocks;
};

Draws& GetDraws();

}  // namespace reborn::vk

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/vk/vk_draw.h - OpenGL's way of drawing, recorded on Vulkan (milestone S.3b)
// =====================================================================================================
//  What render/gfx.h does on Vulkan. The bindings and the state are remembered as OpenGL would hold them
//  (texture units, the model's buffers, blending, depth); DrawIndexed then:
//    * takes the program in use (vk::Program::Current) and copies its uniform block into the frame's memory when
//      it changed since its last draw (bound with a dynamic offset: the block's place needs no new descriptor set);
//    * fills a descriptor set: the block and, per sampler, the texture on the unit it reads (nothing bound: a
//      black texture, or a 1 x 1 depth image read with a compare sampler for shadow samplers, as OpenGL's
//      unbound units give) - only when that changed since the program's last draw in this frame; the material
//      texture (uTexture) has a set of its own, made once per texture (Device::MaterialSet), bound as set 2;
//    * makes the pipeline for the program, the state, the vertex layout and the pass's formats once and keeps it.
//  Draws go into the device's current pass (Device::BeginScenePass); outside one they are dropped.
// =====================================================================================================
#pragma once

#include "render/backend/vk/vk_api.h"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn::vk {

class Program;

/// How the vertices come in (the attribute locations as the shaders declare them).
enum class VertexLayout {
    Model,   // MmoVertex: position 0, normal 1, uv 2 in one buffer
    Morph,   // a man on his own (character.vert): key frame A's position / normal 0 / 1, uv 2, key frame B's 3 / 4
    Crowd,   // men in a batch (crowd_common.glsl): uv 2, per instance 5 ... 10 (vec4 each)
    Sprite,  // smoke and sparks, the 2D-in-3D quads (sprite.vert): position 0, uv 1, colour 2 - 9 floats
    None,    // made in the shader from gl_VertexID (rain, full-screen passes)
};

class Draws {
public:
    void ActiveTexture(int unit) { mUnit = unit; }
    void BindTexture(uint32_t texture);
    /// A buffer read as a samplerBuffer (a device buffer id made with a texel format).
    void BindTexelBuffer(uint32_t buffer);
    void BindModel(uint32_t vertexBuffer, uint32_t indexBuffer);
    /// Key frame A at byte offsetA of bufferA, key frame B at offsetB of bufferB (device buffer ids).
    void BindMorph(uint32_t uvBuffer, uint32_t indexBuffer, uint32_t bufferA, size_t offsetA, uint32_t bufferB,
                   size_t offsetB);
    /// The instances for the next draws: copied into the frame's memory.
    void UploadInstances(const void* data, size_t bytes);
    /// The crowd's mesh, its instances from byte firstByte of the last upload.
    void BindCrowd(uint32_t uvBuffer, uint32_t indexBuffer, size_t firstByte);
    void SetBlendFunc(bool additive, bool keepAlpha);
    void EnableBlend(bool on) { mState.blend = on; }
    void EnableDepthTest(bool on) { mState.depthTest = on; }
    void DepthMask(bool write) { mState.depthWrite = write; }
    /// GL_SAMPLE_ALPHA_TO_COVERAGE (multisampled cut-outs).
    void AlphaToCoverage(bool on) { mState.alphaToCoverage = on; }
    /// glColorMaski(1, ...): whether the second colour target (the velocity) is written.
    void ColorMask1(bool write) { mState.colorMask1 = write; }
    /// glPolygonOffset(factor, units) while on (the shadow maps).
    void PolygonOffset(bool on, float factor, float units) {
        mState.depthBias = on;
        mState.biasSlope = factor;
        mState.biasConstant = units;
    }
    void DrawIndexed(uint32_t indexCount, uint32_t firstIndex, uint32_t instances = 1);
    /// Vertices from memory (copied into the frame's): glBufferData + glDrawArrays.
    void DrawVertices(VertexLayout layout, const void* data, size_t bytes, uint32_t vertexCount);
    /// glDrawArrays without vertex attributes: the shader makes the vertices from gl_VertexID.
    void DrawGenerated(uint32_t vertexCount);

    /// A new frame or pass: nothing of the last one's command buffer is assumed bound.
    void Reset();
    /// Frees the pipelines (before the device goes).
    void Release();

    size_t Pipelines() const { return mPipelines.size(); }
    /// Counted for REBORN_VK_PROFILE: draws, descriptor sets written, uniform bytes copied.
    struct Counts {
        uint64_t draws = 0, sets = 0, blockBytes = 0, pipelineMisses = 0;
    };
    const Counts& Counted() const { return mCounts; }

private:
    struct State {
        bool blend = false, additive = false, keepAlpha = false;
        bool depthTest = false, depthWrite = true;
        bool depthBias = false;
        bool alphaToCoverage = false, colorMask1 = true;
        float biasSlope = 0.f, biasConstant = 0.f;
    };
    /// What picks a pipeline: the program, the state, the vertex layout and the pass's formats.
    struct PipelineKey {
        const Program* program = nullptr;
        uint32_t bits = 0;   // the state's switches, the vertex layout, the pass's colour count and orientation
        VkFormat color0 = VK_FORMAT_UNDEFINED, color1 = VK_FORMAT_UNDEFINED, depth = VK_FORMAT_UNDEFINED;
        uint32_t samples = 0;
        float biasSlope = 0.f, biasConstant = 0.f;
        bool operator==(const PipelineKey& o) const {
            return program == o.program && bits == o.bits && color0 == o.color0 && color1 == o.color1 &&
                   depth == o.depth && samples == o.samples && biasSlope == o.biasSlope && biasConstant == o.biasConstant;
        }
    };
    struct PipelineKeyHash {
        size_t operator()(const PipelineKey& k) const {
            size_t h = std::hash<const void*>()(k.program);
            for (uint32_t v : {k.bits, (uint32_t)k.color0, (uint32_t)k.color1, (uint32_t)k.depth, k.samples})
                h = h * 1000003u ^ v;
            return h;
        }
    };
    VkPipeline Pipeline(Program& program);
    VkPipeline MakePipeline(Program& program, const PipelineKey& key);
    /// The pipeline, the uniforms, the descriptor set and the vertex streams for a draw; false: nothing to draw.
    bool Prepare();

    static constexpr int kUnits = 16;
    int mUnit = 0;
    uint32_t mUnits[kUnits] = {};
    uint32_t mTexelUnits[kUnits] = {};
    // the vertex input: up to three streams (buffer, offset) per layout
    VertexLayout mLayout = VertexLayout::Model;
    VkBuffer mStreams[3] = {};
    VkDeviceSize mOffsets[3] = {};
    uint32_t mStreamCount = 0;
    VkBuffer mIndices = VK_NULL_HANDLE;
    VkBuffer mInstanceBuffer = VK_NULL_HANDLE;
    VkDeviceSize mInstanceOffset = 0;
    State mState;
    std::unordered_map<PipelineKey, VkPipeline, PipelineKeyHash> mPipelines;
    PipelineKey mLastKey;   // the last draw's (most draws repeat it)
    VkPipeline mLastPipeline = VK_NULL_HANDLE;

    // what the command buffer has bound (skipped when the next draw needs the same)
    uint64_t mPassSerial = 0;
    VkPipeline mBoundPipeline = VK_NULL_HANDLE;
    VkBuffer mBoundStreams[3] = {};
    VkDeviceSize mBoundOffsets[3] = {};
    VkBuffer mBoundIndices = VK_NULL_HANDLE;
    VkDescriptorSet mBoundSet = VK_NULL_HANDLE, mBoundMaterial = VK_NULL_HANDLE;
    uint32_t mBoundBlockOffset = 0;
    // per program, in this frame: its uniform block's copy, its descriptor set and what that holds
    struct ProgramFrame {
        VkBuffer block = VK_NULL_HANDLE;
        VkDeviceSize blockOffset = 0;
        uint64_t blockFrame = 0;
        VkDescriptorSet set = VK_NULL_HANDLE;
        uint64_t setFrame = 0;
        VkBuffer setBlock = VK_NULL_HANDLE;    // the block's buffer the set was written with
        std::vector<uint64_t> contents;        // per texture slot: view (or texel view), sampler
    };
    std::unordered_map<const Program*, ProgramFrame> mPrograms;
    const Program* mLastProgram = nullptr;
    ProgramFrame* mLastFrame = nullptr;
    Counts mCounts;
    // scratch, kept to spare allocations per draw
    std::vector<uint64_t> mContents;
    std::vector<VkWriteDescriptorSet> mWrites;
    std::vector<VkDescriptorImageInfo> mImageInfos;
    std::vector<VkBufferView> mTexelViews;
};

Draws& GetDraws();

}  // namespace reborn::vk

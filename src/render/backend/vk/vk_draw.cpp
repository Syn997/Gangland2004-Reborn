// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/vk_draw.cpp - see vk_draw.h
#include "render/backend/vk/vk_draw.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"
#include "render/backend/vk/vk_program.h"
#include "render/backend/vk/vk_raytracing.h"

#include <cstring>

namespace reborn::vk {

namespace {

constexpr int kGlSampler2D = 0x8B5E;
constexpr int kGlSampler2DShadow = 0x8B62;

// The models' vertices (MmoVertex): position, normal, texture coordinates.
constexpr uint32_t kModelStride = 32;
// A key frame's vertex: position, normal; the texture coordinates on their own.
constexpr uint32_t kMorphStride = 24, kUvStride = 8;
// The crowd's instance: six vec4 (renderer_internal.h kInstanceFloats).
constexpr uint32_t kInstanceVec4s = 6;

}  // namespace

Draws& GetDraws() {
    static Draws draws;
    return draws;
}

void Draws::BindTexture(uint32_t texture) {
    if (mUnit >= 0 && mUnit < kUnits) mUnits[mUnit] = texture;
}

void Draws::BindTexelBuffer(uint32_t buffer) {
    if (mUnit >= 0 && mUnit < kUnits) mTexelUnits[mUnit] = buffer;
}

void Draws::BindModel(uint32_t vertexBuffer, uint32_t indexBuffer) {
    const Device& device = GetDevice();
    mLayout = VertexLayout::Model;
    mStreams[0] = device.BufferHandle(vertexBuffer);
    mOffsets[0] = 0;
    mStreamCount = 1;
    mIndices = device.BufferHandle(indexBuffer);
}

void Draws::BindMorph(uint32_t uvBuffer, uint32_t indexBuffer, uint32_t bufferA, size_t offsetA, uint32_t bufferB,
                      size_t offsetB) {
    const Device& device = GetDevice();
    mLayout = VertexLayout::Morph;
    mStreams[0] = device.BufferHandle(bufferA);
    mOffsets[0] = offsetA;
    mStreams[1] = device.BufferHandle(uvBuffer);
    mOffsets[1] = 0;
    mStreams[2] = device.BufferHandle(bufferB);
    mOffsets[2] = offsetB;
    mStreamCount = 3;
    mIndices = device.BufferHandle(indexBuffer);
}

void Draws::UploadInstances(const void* data, size_t bytes) {
    mInstanceBuffer = VK_NULL_HANDLE;
    if (bytes == 0) return;
    void* memory = GetDevice().AllocateVertices(bytes, mInstanceBuffer, mInstanceOffset);
    if (memory) std::memcpy(memory, data, bytes);
    else mInstanceBuffer = VK_NULL_HANDLE;
}

void Draws::BindCrowd(uint32_t uvBuffer, uint32_t indexBuffer, size_t firstByte) {
    const Device& device = GetDevice();
    mLayout = VertexLayout::Crowd;
    mStreams[0] = device.BufferHandle(uvBuffer);
    mOffsets[0] = 0;
    mStreams[1] = mInstanceBuffer;
    mOffsets[1] = mInstanceOffset + firstByte;
    mStreamCount = 2;
    mIndices = device.BufferHandle(indexBuffer);
}

void Draws::SetBlendFunc(bool additive, bool keepAlpha) {
    mState.additive = additive;
    mState.keepAlpha = keepAlpha;
}

void Draws::Reset() {
    mBoundPipeline = VK_NULL_HANDLE;
    for (int i = 0; i < 3; ++i) {
        mBoundStreams[i] = VK_NULL_HANDLE;
        mBoundOffsets[i] = 0;
    }
    mBoundIndices = VK_NULL_HANDLE;
}

void Draws::Release() {
    Device& device = GetDevice();
    if (device.Ready())
        for (auto& entry : mPipelines)
            if (entry.second) vkDestroyPipeline(device.Handle(), entry.second, nullptr);
    mPipelines.clear();
    mBlocks.clear();
    Reset();
}

VkPipeline Draws::Pipeline(Program& program) {
    Device& device = GetDevice();
    const Device::PassFormats& pass = device.Pass();
    const VkFormat depthFormat = pass.depth;
    const bool depth = depthFormat != VK_FORMAT_UNDEFINED;
    // the key: the program, the state, the vertex layout and the pass's formats
    std::string key = program.Name();
    key += '|';
    key += char('0' + mState.blend);
    key += char('0' + (mState.blend && mState.additive));
    key += char('0' + (mState.blend && mState.keepAlpha));
    key += char('0' + (depth && mState.depthTest));
    key += char('0' + (depth && mState.depthTest && mState.depthWrite));
    key += char('0' + depth);
    key += char('0' + (int)mLayout);
    key += char('0' + pass.colorCount);
    for (uint32_t i = 0; i < pass.colorCount; ++i) key += "c" + std::to_string((int)pass.color[i]);
    key += "d" + std::to_string((int)depthFormat) + "s" + std::to_string((int)pass.samples);
    key += char('0' + mState.alphaToCoverage);
    key += char('0' + mState.colorMask1);
    key += char('0' + pass.flipped);
    if (mState.depthBias) key += "b" + std::to_string(mState.biasSlope) + "," + std::to_string(mState.biasConstant);
    key += '|';
    key += std::to_string((uintptr_t)&program);
    auto found = mPipelines.find(key);
    if (found != mPipelines.end()) return found->second;

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = program.VertexModule();
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = program.FragmentModule();
    stages[1].pName = "main";

    std::vector<VkVertexInputBindingDescription> bindings;
    std::vector<VkVertexInputAttributeDescription> attributes;
    switch (mLayout) {
    case VertexLayout::Model:
        bindings = {{0, kModelStride, VK_VERTEX_INPUT_RATE_VERTEX}};
        attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
                      {2, 0, VK_FORMAT_R32G32_SFLOAT, 24}};
        break;
    case VertexLayout::Morph:
        bindings = {{0, kMorphStride, VK_VERTEX_INPUT_RATE_VERTEX}, {1, kUvStride, VK_VERTEX_INPUT_RATE_VERTEX},
                    {2, kMorphStride, VK_VERTEX_INPUT_RATE_VERTEX}};
        attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
                      {2, 1, VK_FORMAT_R32G32_SFLOAT, 0},    {3, 2, VK_FORMAT_R32G32B32_SFLOAT, 0},
                      {4, 2, VK_FORMAT_R32G32B32_SFLOAT, 12}};
        break;
    case VertexLayout::Sprite:
        bindings = {{0, 36, VK_VERTEX_INPUT_RATE_VERTEX}};
        attributes = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 12},
                      {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 20}};
        break;
    case VertexLayout::None:
        break;
    case VertexLayout::Crowd:
        bindings = {{0, kUvStride, VK_VERTEX_INPUT_RATE_VERTEX},
                    {1, kInstanceVec4s * 16, VK_VERTEX_INPUT_RATE_INSTANCE}};
        attributes = {{2, 0, VK_FORMAT_R32G32_SFLOAT, 0}};
        for (uint32_t k = 0; k < kInstanceVec4s; ++k)
            attributes.push_back({5 + k, 1, VK_FORMAT_R32G32B32A32_SFLOAT, k * 16});
        break;
    }
    // (extra attributes are allowed; a shader input without one is not: each layout covers its shaders' inputs)
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount = (uint32_t)bindings.size();
    input.pVertexBindingDescriptions = bindings.data();
    input.vertexAttributeDescriptionCount = (uint32_t)attributes.size();
    input.pVertexAttributeDescriptions = attributes.data();
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;   // as the renderer's OpenGL state: the original data mixes winding orders
    // gl_FrontFacing as on OpenGL (the lit shader turns the normal of a back face round)
    raster.frontFace = pass.flipped ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.f;
    raster.depthBiasEnable = mState.depthBias;
    raster.depthBiasSlopeFactor = mState.biasSlope;
    raster.depthBiasConstantFactor = mState.biasConstant;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = pass.samples;
    multisample.alphaToCoverageEnable = mState.alphaToCoverage && pass.samples > VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthState{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depthState.depthTestEnable = depth && mState.depthTest;
    depthState.depthWriteEnable = depth && mState.depthTest && mState.depthWrite;   // OpenGL writes only when testing
    depthState.depthCompareOp = VK_COMPARE_OP_LESS;
    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = mState.blend;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend.dstColorBlendFactor = mState.additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = mState.keepAlpha ? VK_BLEND_FACTOR_ZERO : blend.srcColorBlendFactor;
    blend.dstAlphaBlendFactor = mState.keepAlpha ? VK_BLEND_FACTOR_ONE : blend.dstColorBlendFactor;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendAttachmentState blends[2] = {blend, blend};   // OpenGL's blending is the same for both
    if (!mState.colorMask1) blends[1].colorWriteMask = 0;
    VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blending.attachmentCount = pass.colorCount;
    blending.pAttachments = blends;
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = pass.colorCount;
    rendering.pColorAttachmentFormats = pass.color;
    rendering.depthAttachmentFormat = depthFormat;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthState;
    info.pColorBlendState = &blending;
    info.pDynamicState = &dynamic;
    info.layout = program.Layout();
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(device.Handle(), VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) != VK_SUCCESS) {
        LogWarn("Vulkan: no pipeline for %s", program.Name().c_str());
        pipeline = VK_NULL_HANDLE;
    }
    mPipelines.emplace(key, pipeline);
    return pipeline;
}

void Draws::DrawIndexed(uint32_t indexCount, uint32_t firstIndex, uint32_t instances) {
    if (indexCount == 0 || instances == 0 || !mIndices || !Prepare()) return;
    VkCommandBuffer cmd = GetDevice().Commands();
    if (mIndices != mBoundIndices) {
        vkCmdBindIndexBuffer(cmd, mIndices, 0, VK_INDEX_TYPE_UINT32);
        mBoundIndices = mIndices;
    }
    vkCmdDrawIndexed(cmd, indexCount, instances, firstIndex, 0, 0);
}

void Draws::DrawVertices(VertexLayout layout, const void* data, size_t bytes, uint32_t vertexCount) {
    if (vertexCount == 0 || bytes == 0) return;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    void* memory = GetDevice().AllocateVertices(bytes, buffer, offset);
    if (!memory) return;
    std::memcpy(memory, data, bytes);
    mLayout = layout;
    mStreams[0] = buffer;
    mOffsets[0] = offset;
    mStreamCount = 1;
    mIndices = VK_NULL_HANDLE;
    if (Prepare()) vkCmdDraw(GetDevice().Commands(), vertexCount, 1, 0, 0);
}

void Draws::DrawGenerated(uint32_t vertexCount) {
    if (vertexCount == 0) return;
    mLayout = VertexLayout::None;
    mStreamCount = 0;
    mIndices = VK_NULL_HANDLE;
    if (Prepare()) vkCmdDraw(GetDevice().Commands(), vertexCount, 1, 0, 0);
}

bool Draws::Prepare() {
    Device& device = GetDevice();
    Program* program = Program::Current();
    if (!device.Ready() || !device.InFrame() || !program) return false;
    for (uint32_t i = 0; i < mStreamCount; ++i)
        if (!mStreams[i]) return false;
    // milestone S.5: a program that traces rays draws only once the frame's ray scene is built
    if (program->Spirv().usesRayScene && !GetRayScene().FrameSet()) return false;
    VkPipeline pipeline = Pipeline(*program);
    if (!pipeline) return false;

    // the uniform block: copied when it changed (or into this frame's memory the first time in a frame)
    BlockCopy& copy = mBlocks[program];
    const std::vector<uint8_t>& block = program->Block();
    if (!block.empty() && (program->Changed() || copy.frame != device.FrameSerial() || !copy.buffer)) {
        void* memory = device.AllocateUniforms(block.size(), copy.buffer, copy.offset);
        if (!memory) return false;
        std::memcpy(memory, block.data(), block.size());
        copy.frame = device.FrameSerial();
        program->Copied();
    }

    VkDescriptorSet set = device.AllocateDescriptorSet(program->SetLayout());
    if (!set) return false;
    const auto& slots = program->Textures();
    std::vector<VkWriteDescriptorSet> writes;
    std::vector<VkDescriptorImageInfo> images(slots.size());
    std::vector<VkBufferView> texelViews(slots.size(), VK_NULL_HANDLE);
    writes.reserve(slots.size() + 1);
    VkDescriptorBufferInfo blockInfo{copy.buffer, copy.offset, block.size()};
    if (!block.empty()) {
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = set;
        w.dstBinding = (uint32_t)program->Spirv().uniformBlockBinding;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        w.pBufferInfo = &blockInfo;
        writes.push_back(w);
    }
    for (size_t i = 0; i < slots.size(); ++i) {
        const Program::TextureSlot& slot = slots[i];
        VkDescriptorImageInfo& image = images[i];
        image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        if (slot.glType == kGlSampler2D) {
            const uint32_t texture = slot.unit >= 0 && slot.unit < kUnits ? mUnits[slot.unit] : 0;
            image.imageView = device.TextureView(texture);   // none: black, as OpenGL's texture 0
            image.sampler = device.TextureSampler(texture);
        } else if (slot.glType == kGlSampler2DShadow) {
            const uint32_t texture = slot.unit >= 0 && slot.unit < kUnits ? mUnits[slot.unit] : 0;
            if (device.IsDepthTarget(texture)) {   // the sun's map
                image.imageView = device.TextureView(texture);
                image.sampler = device.TextureSampler(texture);
            } else {   // none bound: everything lit, as an empty map
                device.ShadowDummy(image.imageView, image.sampler);
            }
        } else if (slot.type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER) {
            const uint32_t buffer = slot.unit >= 0 && slot.unit < kUnits ? mTexelUnits[slot.unit] : 0;
            texelViews[i] = device.BufferView(buffer);
            if (!texelViews[i]) continue;   // nothing bound: left out (partially bound)
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.dstBinding = slot.binding;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
            w.pTexelBufferView = &texelViews[i];
            writes.push_back(w);
            continue;
        } else {   // samplerCubeArrayShadow: the lamps' shadow cubes, when bound
            const uint32_t texture = slot.unit >= 0 && slot.unit < kUnits ? mUnits[slot.unit] : 0;
            if (!device.IsDepthTarget(texture)) continue;   // nothing bound: left out (partially bound)
            image.imageView = device.TextureView(texture);
            image.sampler = device.TextureSampler(texture);
        }
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = set;
        w.dstBinding = slot.binding;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w.pImageInfo = &image;
        writes.push_back(w);
    }
    vkUpdateDescriptorSets(device.Handle(), (uint32_t)writes.size(), writes.data(), 0, nullptr);

    VkCommandBuffer cmd = device.Commands();
    if (mPassSerial != device.PassSerial()) {
        Reset();
        mPassSerial = device.PassSerial();
    }
    if (pipeline != mBoundPipeline) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        mBoundPipeline = pipeline;
    }
    if (program->Spirv().usesRayScene) {   // milestone S.5: and the frame's ray scene as set 1
        const VkDescriptorSet sets[2] = {set, GetRayScene().FrameSet()};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, program->Layout(), 0, 2, sets, 0, nullptr);
    } else {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, program->Layout(), 0, 1, &set, 0, nullptr);
    }
    bool same = true;
    for (uint32_t i = 0; i < mStreamCount; ++i)
        same &= mStreams[i] == mBoundStreams[i] && mOffsets[i] == mBoundOffsets[i];
    if (!same && mStreamCount > 0) {
        vkCmdBindVertexBuffers(cmd, 0, mStreamCount, mStreams, mOffsets);
        for (uint32_t i = 0; i < 3; ++i) {
            mBoundStreams[i] = i < mStreamCount ? mStreams[i] : VK_NULL_HANDLE;
            mBoundOffsets[i] = i < mStreamCount ? mOffsets[i] : 0;
        }
    }
    return true;
}

}  // namespace reborn::vk

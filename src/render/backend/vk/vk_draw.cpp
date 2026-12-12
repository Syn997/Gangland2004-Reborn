// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/vk_draw.cpp - see vk_draw.h
#include "render/backend/vk/vk_draw.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"
#include "render/backend/vk/vk_program.h"

#include <cstring>

namespace reborn::vk {

namespace {

constexpr int kGlSampler2D = 0x8B5E;
constexpr int kGlSampler2DShadow = 0x8B62;

// The models' vertices (MmoVertex): position, normal, texture coordinates.
constexpr uint32_t kModelStride = 32;

}  // namespace

Draws& GetDraws() {
    static Draws draws;
    return draws;
}

void Draws::BindTexture(uint32_t texture) {
    if (mUnit >= 0 && mUnit < kUnits) mUnits[mUnit] = texture;
}

void Draws::BindModel(uint32_t vertexBuffer, uint32_t indexBuffer) {
    mVertexBuffer = vertexBuffer;
    mIndexBuffer = indexBuffer;
}

void Draws::SetBlendFunc(bool additive, bool keepAlpha) {
    mState.additive = additive;
    mState.keepAlpha = keepAlpha;
}

void Draws::Reset() {
    mBoundPipeline = VK_NULL_HANDLE;
    mBoundVertices = mBoundIndices = VK_NULL_HANDLE;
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
    const VkFormat depthFormat = device.PassDepthFormat();
    const bool depth = depthFormat != VK_FORMAT_UNDEFINED;
    // the key: the program, the state and the pass's formats (one vertex layout so far: the models')
    std::string key = program.Name();
    key += '|';
    key += char('0' + mState.blend);
    key += char('0' + (mState.blend && mState.additive));
    key += char('0' + (mState.blend && mState.keepAlpha));
    key += char('0' + (depth && mState.depthTest));
    key += char('0' + (depth && mState.depthTest && mState.depthWrite));
    key += char('0' + depth);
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

    VkVertexInputBindingDescription binding{0, kModelStride, VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attributes[3] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, 24},
    };
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount = 1;
    input.pVertexBindingDescriptions = &binding;
    input.vertexAttributeDescriptionCount = 3;
    input.pVertexAttributeDescriptions = attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;   // as the renderer's OpenGL state: the original data mixes winding orders
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.f;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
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
    VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blending.attachmentCount = 1;
    blending.pAttachments = &blend;
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;
    const VkFormat colorFormat = device.FrameFormat();
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat;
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

void Draws::DrawIndexed(uint32_t indexCount, uint32_t firstIndex) {
    Device& device = GetDevice();
    Program* program = Program::Current();
    if (!device.Ready() || !device.InFrame() || !program || indexCount == 0) return;
    const VkBuffer vertices = device.BufferHandle(mVertexBuffer), indices = device.BufferHandle(mIndexBuffer);
    if (!vertices || !indices) return;
    VkPipeline pipeline = Pipeline(*program);
    if (!pipeline) return;

    // the uniform block: copied when it changed (or into this frame's memory the first time in a frame)
    BlockCopy& copy = mBlocks[program];
    const std::vector<uint8_t>& block = program->Block();
    if (!block.empty() && (program->Changed() || copy.frame != device.FrameSerial() || !copy.buffer)) {
        void* memory = device.AllocateUniforms(block.size(), copy.buffer, copy.offset);
        if (!memory) return;
        std::memcpy(memory, block.data(), block.size());
        copy.frame = device.FrameSerial();
        program->Copied();
    }

    VkDescriptorSet set = device.AllocateDescriptorSet(program->SetLayout());
    if (!set) return;
    const auto& slots = program->Textures();
    std::vector<VkWriteDescriptorSet> writes;
    std::vector<VkDescriptorImageInfo> images(slots.size());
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
            device.ShadowDummy(image.imageView, image.sampler);   // shadows come in step b6
        } else {
            continue;   // light lists and point shadows: left unbound until their steps (partially bound)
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
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, program->Layout(), 0, 1, &set, 0, nullptr);
    if (vertices != mBoundVertices) {
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &vertices, &offset);
        mBoundVertices = vertices;
    }
    if (indices != mBoundIndices) {
        vkCmdBindIndexBuffer(cmd, indices, 0, VK_INDEX_TYPE_UINT32);
        mBoundIndices = indices;
    }
    vkCmdDrawIndexed(cmd, indexCount, 1, firstIndex, 0, 0);
}

}  // namespace reborn::vk

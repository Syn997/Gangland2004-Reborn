// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/ui_batch_vk.cpp - render/ui_batch.h on Vulkan (milestone S.3)
//
// The same shaders as OpenGL (render/shaders/ui/), compiled to SPIR-V; one pipeline for normal blending, one
// for additive. Every batch gets its vertices, and a descriptor set (the uniform block + its texture), from the
// frame's own memory (vk_device.h), so nothing is shared with a frame still in flight.
#include "render/backend/gpu_backends.h"

#include "core/log.h"
#include "render/backend/vk/spirv_compiler.h"
#include "render/backend/vk/vk_device.h"
#include "render/shaders/shader_sources.h"

#include <cstring>

namespace reborn {

namespace {

constexpr uint32_t kStride = 9 * sizeof(float);

class UiBatchVk final : public UiBatchBackend {
public:
    ~UiBatchVk() override {
        vk::Device& device = vk::GetDevice();
        if (!device.Ready()) return;
        device.WaitIdle();
        const VkDevice d = device.Handle();
        for (VkPipeline p : {mAlpha, mAdditive})
            if (p) vk::vkDestroyPipeline(d, p, nullptr);
        if (mLayout) vk::vkDestroyPipelineLayout(d, mLayout, nullptr);
        if (mSetLayout) vk::vkDestroyDescriptorSetLayout(d, mSetLayout, nullptr);
    }

    bool Init() override {
        vk::Device& device = vk::GetDevice();
        if (!device.Ready()) return false;
        vk::SpirvProgram program;
        if (!vk::CompileSpirv("ui", shaders::kUiVertex, shaders::kUiFragment, program)) {
            LogError("Vulkan ui shaders: %s", program.log.c_str());
            return false;
        }
        const vk::SpirvUniform* screen = program.Find("uScreen");
        const vk::SpirvUniform* texture = program.Find("uTexture");
        if (!screen || !texture || program.uniformBlockSize <= 0) {
            LogError("Vulkan ui shaders: uScreen / uTexture not found");
            return false;
        }
        mBlockSize = program.uniformBlockSize;
        mBlockBinding = (uint32_t)program.uniformBlockBinding;
        mScreenOffset = screen->offset;
        mTextureBinding = (uint32_t)texture->binding;
        const VkDevice d = device.Handle();

        VkDescriptorSetLayoutBinding bindings[2]{};
        bindings[0].binding = mBlockBinding;
        bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        bindings[0].descriptorCount = 1;
        bindings[0].stageFlags = VK_SHADER_STAGE_ALL_GRAPHICS;
        bindings[1].binding = mTextureBinding;
        bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[1].descriptorCount = 1;
        bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 2;
        setInfo.pBindings = bindings;
        if (vk::vkCreateDescriptorSetLayout(d, &setInfo, nullptr, &mSetLayout) != VK_SUCCESS) return false;
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &mSetLayout;
        if (vk::vkCreatePipelineLayout(d, &layoutInfo, nullptr, &mLayout) != VK_SUCCESS) return false;

        VkShaderModule modules[2]{};
        const std::vector<uint32_t>* code[2] = {&program.vertex, &program.fragment};
        for (int i = 0; i < 2; ++i) {
            VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            info.codeSize = code[i]->size() * sizeof(uint32_t);
            info.pCode = code[i]->data();
            if (vk::vkCreateShaderModule(d, &info, nullptr, &modules[i]) != VK_SUCCESS) return false;
        }
        mAlpha = MakePipeline(d, modules, device.FrameFormat(), false);
        mAdditive = MakePipeline(d, modules, device.FrameFormat(), true);
        for (VkShaderModule m : modules) vk::vkDestroyShaderModule(d, m, nullptr);
        return mAlpha && mAdditive;
    }

    void Begin(int drawableWidth, int drawableHeight) override {
        vk::Device& device = vk::GetDevice();
        mActive = device.InFrame();
        if (!mActive) return;
        uint8_t* block = static_cast<uint8_t*>(device.AllocateUniforms((size_t)mBlockSize, mUniformBuffer, mUniformOffset));
        if (!block) {
            mActive = false;
            return;
        }
        std::memset(block, 0, (size_t)mBlockSize);
        const float screen[2] = {(float)drawableWidth, (float)drawableHeight};
        std::memcpy(block + mScreenOffset, screen, sizeof(screen));
        vk::vkCmdBindPipeline(device.Commands(), VK_PIPELINE_BIND_POINT_GRAPHICS, mAlpha);
    }

    void SetAdditive(bool additive) override {
        if (!mActive) return;
        vk::vkCmdBindPipeline(vk::GetDevice().Commands(), VK_PIPELINE_BIND_POINT_GRAPHICS, additive ? mAdditive : mAlpha);
    }

    void Draw(gpu::Texture texture, const std::vector<float>& vertices) override {
        if (!mActive || vertices.empty()) return;
        vk::Device& device = vk::GetDevice();
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceSize vertexOffset = 0;
        const size_t bytes = vertices.size() * sizeof(float);
        void* target = device.AllocateVertices(bytes, vertexBuffer, vertexOffset);
        const VkDescriptorSet set = device.AllocateDescriptorSet(mSetLayout);
        if (!target || !set) return;
        std::memcpy(target, vertices.data(), bytes);

        VkDescriptorBufferInfo block{mUniformBuffer, mUniformOffset, (VkDeviceSize)mBlockSize};
        VkDescriptorImageInfo image{device.LinearClampSampler(), device.TextureView(texture),
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet writes[2]{};
        writes[0].sType = writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = writes[1].dstSet = set;
        writes[0].dstBinding = mBlockBinding;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[0].pBufferInfo = &block;
        writes[1].dstBinding = mTextureBinding;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo = &image;
        vk::vkUpdateDescriptorSets(device.Handle(), 2, writes, 0, nullptr);

        const VkCommandBuffer cmd = device.Commands();
        vk::vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, mLayout, 0, 1, &set, 0, nullptr);
        vk::vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &vertexOffset);
        vk::vkCmdDraw(cmd, (uint32_t)(vertices.size() / 9), 1, 0, 0);
    }

    void End() override { mActive = false; }

private:
    VkPipeline MakePipeline(VkDevice d, const VkShaderModule modules[2], VkFormat format, bool additive) const {
        VkPipelineShaderStageCreateInfo stages[2]{};
        for (int i = 0; i < 2; ++i) {
            stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[i].stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
            stages[i].module = modules[i];
            stages[i].pName = "main";
        }
        const VkVertexInputBindingDescription binding{0, kStride, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[4] = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT, 0},                     // position (pixels)
            {1, 0, VK_FORMAT_R32G32_SFLOAT, 2 * sizeof(float)},     // uv
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 4 * sizeof(float)},   // colour
            {3, 0, VK_FORMAT_R32_SFLOAT, 8 * sizeof(float)},        // coverage
        };
        VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        input.vertexBindingDescriptionCount = 1;
        input.pVertexBindingDescriptions = &binding;
        input.vertexAttributeDescriptionCount = 4;
        input.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        raster.lineWidth = 1.f;
        VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = VK_TRUE;   // glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA), alpha too
        blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor = blend.dstAlphaBlendFactor =
            additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.colorBlendOp = blend.alphaBlendOp = VK_BLEND_OP_ADD;
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                               VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blending.attachmentCount = 1;
        blending.pAttachments = &blend;
        const VkDynamicState dynamics[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamics;
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &format;

        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.pNext = &rendering;
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &input;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pDepthStencilState = &depth;
        info.pColorBlendState = &blending;
        info.pDynamicState = &dynamic;
        info.layout = mLayout;
        VkPipeline pipeline = VK_NULL_HANDLE;
        if (vk::vkCreateGraphicsPipelines(d, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) != VK_SUCCESS) return VK_NULL_HANDLE;
        return pipeline;
    }

    VkDescriptorSetLayout mSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout mLayout = VK_NULL_HANDLE;
    VkPipeline mAlpha = VK_NULL_HANDLE, mAdditive = VK_NULL_HANDLE;
    int mBlockSize = 0, mScreenOffset = 0;
    uint32_t mBlockBinding = 0, mTextureBinding = 1;
    bool mActive = false;
    VkBuffer mUniformBuffer = VK_NULL_HANDLE;
    VkDeviceSize mUniformOffset = 0;
};

}  // namespace

std::unique_ptr<UiBatchBackend> MakeUiBatchVk() {
    return std::make_unique<UiBatchVk>();
}

}  // namespace reborn

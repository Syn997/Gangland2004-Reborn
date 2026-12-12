// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/vk_program.cpp - see vk_program.h
#include "render/backend/vk/vk_program.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"
#include "render/backend/vk/vk_raytracing.h"

#include <algorithm>
#include <cstring>

namespace reborn::vk {

namespace {

// OpenGL's type numbers, as glslang's reflection reports them
constexpr int kGlInt = 0x1404, kGlFloat = 0x1406, kGlBool = 0x8B56;
constexpr int kGlSamplerBuffer = 0x8DC2, kGlIntSamplerBuffer = 0x8DD0, kGlUnsignedSamplerBuffer = 0x8DD8;

Program* gCurrent = nullptr;

/// Bytes of one element of a block member (std140), 0 for types the renderer never sets.
size_t TypeBytes(int glType) {
    switch (glType) {
    case kGlInt: case kGlFloat: case kGlBool: return 4;
    case 0x8B50: return 8;    // vec2
    case 0x8B51: return 12;   // vec3
    case 0x8B52: return 16;   // vec4
    case 0x8B5C: return 64;   // mat4
    default: return 0;
    }
}

}  // namespace

Program* Program::Current() { return gCurrent; }

Program::~Program() {
    if (gCurrent == this) gCurrent = nullptr;
    Device& device = GetDevice();
    if (!device.Ready()) return;
    device.WaitIdle();
    const VkDevice d = device.Handle();
    for (VkShaderModule m : mModules)
        if (m) vkDestroyShaderModule(d, m, nullptr);
    if (mLayout) vkDestroyPipelineLayout(d, mLayout, nullptr);
    if (mSetLayout) vkDestroyDescriptorSetLayout(d, mSetLayout, nullptr);
}

bool Program::Build(const std::string& name, const char* vertexSource, const char* fragmentSource) {
    mName = name;
    Device& device = GetDevice();
    if (!device.Ready()) return false;
    if (!CompileSpirv(name, vertexSource, fragmentSource, mSpirv, true)) {
        LogError("Vulkan program %s: %s", name.c_str(), mSpirv.log.c_str());
        return false;
    }
    mBlock.assign((size_t)std::max(0, mSpirv.uniformBlockSize), 0);
    mChanged = true;
    for (size_t i = 0; i < mSpirv.uniforms.size(); ++i) mIndex[mSpirv.uniforms[i].name] = (int)i;

    std::vector<VkDescriptorSetLayoutBinding> bindings;
    if (mSpirv.uniformBlockSize > 0) {
        VkDescriptorSetLayoutBinding b{};
        b.binding = (uint32_t)mSpirv.uniformBlockBinding;
        b.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;   // its place in the frame's memory: at binding
        b.descriptorCount = 1;
        b.stageFlags = VK_SHADER_STAGE_ALL_GRAPHICS;
        bindings.push_back(b);
    }
    for (const SpirvUniform& u : mSpirv.uniforms) {
        if (u.offset >= 0 || u.material) continue;
        TextureSlot slot;
        slot.binding = (uint32_t)u.binding;
        slot.glType = u.glType;
        const bool texelBuffer = u.glType == kGlSamplerBuffer || u.glType == kGlIntSamplerBuffer ||
                                 u.glType == kGlUnsignedSamplerBuffer;
        slot.type = texelBuffer ? VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        mTextures.push_back(slot);
        VkDescriptorSetLayoutBinding b{};
        b.binding = slot.binding;
        b.descriptorType = slot.type;
        b.descriptorCount = 1;
        b.stageFlags = VK_SHADER_STAGE_ALL_GRAPHICS;
        bindings.push_back(b);
    }
    std::sort(mTextures.begin(), mTextures.end(), [](const TextureSlot& a, const TextureSlot& b) { return a.binding < b.binding; });

    const VkDevice d = device.Handle();
    // textures a draw leaves unbound (lights, point shadows when off) are allowed, as unused units on OpenGL
    std::vector<VkDescriptorBindingFlags> flags(bindings.size(), 0);
    for (size_t i = 0; i < bindings.size(); ++i)
        if (bindings[i].descriptorType != VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC) flags[i] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    VkDescriptorSetLayoutBindingFlagsCreateInfo flagInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    flagInfo.bindingCount = (uint32_t)flags.size();
    flagInfo.pBindingFlags = flags.data();
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.pNext = &flagInfo;
    setInfo.bindingCount = (uint32_t)bindings.size();
    setInfo.pBindings = bindings.data();
    if (vkCreateDescriptorSetLayout(d, &setInfo, nullptr, &mSetLayout) != VK_SUCCESS) return false;
    // milestone S.5: a program that traces rays reads the ray scene's set as its second (others: an empty one);
    // the material texture is the third
    const VkDescriptorSetLayout setLayouts[3] = {
        mSetLayout, mSpirv.usesRayScene ? GetRayScene().SetLayout() : device.EmptySetLayout(), device.MaterialSetLayout()};
    if (mSpirv.usesRayScene && !setLayouts[1]) {
        LogError("Vulkan program %s: traces rays, but the device has no ray scene", name.c_str());
        return false;
    }
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = mSpirv.usesMaterial ? 3 : mSpirv.usesRayScene ? 2 : 1;
    layoutInfo.pSetLayouts = setLayouts;
    if (vkCreatePipelineLayout(d, &layoutInfo, nullptr, &mLayout) != VK_SUCCESS) return false;
    const std::vector<uint32_t>* code[2] = {&mSpirv.vertex, &mSpirv.fragment};
    for (int i = 0; i < 2; ++i) {
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = code[i]->size() * sizeof(uint32_t);
        info.pCode = code[i]->data();
        if (vkCreateShaderModule(d, &info, nullptr, &mModules[i]) != VK_SUCCESS) return false;
    }
    return true;
}

void Program::Use() { gCurrent = this; }

const SpirvUniform* Program::Find(const char* uniform) {
    auto it = mIndex.find(uniform);
    return it == mIndex.end() ? nullptr : &mSpirv.uniforms[(size_t)it->second];
}

void Program::Write(const SpirvUniform& u, const void* data, size_t bytes) {
    // never past the member: a vec4 set on a vec2 writes its first two values, an array at most its own length
    const size_t element = TypeBytes(u.glType);
    if (element == 0) return;
    const size_t limit = u.arraySize > 1 ? 16 * (size_t)(u.arraySize - 1) + element : element;
    bytes = std::min(bytes, limit);
    if (u.offset < 0 || (size_t)u.offset + bytes > mBlock.size()) return;
    if (std::memcmp(&mBlock[(size_t)u.offset], data, bytes) == 0) return;
    std::memcpy(&mBlock[(size_t)u.offset], data, bytes);
    mChanged = true;
}

void Program::Set(const char* uniform, int value) {
    const SpirvUniform* u = Find(uniform);
    if (!u) return;
    if (u->offset < 0) {   // a sampler: the texture unit it reads
        if (u->material) mMaterialUnit = value;
        for (TextureSlot& slot : mTextures)
            if ((int)slot.binding == u->binding) slot.unit = value;
        return;
    }
    // only int / bool uniforms take it (OpenGL refuses glUniform1i on a float as well)
    if (u->glType == kGlInt || u->glType == kGlBool) Write(*u, &value, sizeof(value));
}

void Program::Set(const char* uniform, float value) {
    if (const SpirvUniform* u = Find(uniform); u && u->glType == kGlFloat) Write(*u, &value, sizeof(value));
}

void Program::Set(const char* uniform, const Vec3& v) {
    const float values[3] = {v.x, v.y, v.z};
    if (const SpirvUniform* u = Find(uniform)) Write(*u, values, sizeof(values));
}

void Program::Set(const char* uniform, float x, float y, float z, float w) {
    const float values[4] = {x, y, z, w};
    if (const SpirvUniform* u = Find(uniform)) Write(*u, values, sizeof(values));
}

void Program::Set(const char* uniform, const Mat4& m) {
    if (const SpirvUniform* u = Find(uniform)) Write(*u, m.m, sizeof(m.m));   // column-major, as std140
}

void Program::SetArray4(const char* uniform, const float* values, int count) {
    const SpirvUniform* u = Find(uniform);
    if (!u || count <= 0) return;
    Write(*u, values, sizeof(float) * 4 * (size_t)std::min(count, u->arraySize));   // vec4[]: 16-byte stride
}

}  // namespace reborn::vk

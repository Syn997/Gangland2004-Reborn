// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/vk/vk_program.h - A shader program on Vulkan (milestone S.3b)
// =====================================================================================================
//  What render/shader_program.h is on Vulkan: the GLSL as SPIR-V (spirv_compiler.h), its two shader modules,
//  the descriptor set layout (the uniform block and one binding per texture, from the reflection) and the
//  pipeline layout. The uniforms live in a copy of the block (Block(), std140 offsets), set by name as on
//  OpenGL; a draw copies it into the frame's memory when it changed. A sampler set to an int names the texture
//  unit it reads (as glUniform1i does), so the passes bind textures to units the way they always have.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/backend/vk/spirv_compiler.h"
#include "render/backend/vk/vk_api.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace reborn::vk {

class Program {
public:
    Program() = default;
    ~Program();
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    bool Build(const std::string& name, const char* vertexSource, const char* fragmentSource);
    void Use();

    void Set(const char* uniform, int value);
    void Set(const char* uniform, float value);
    void Set(const char* uniform, const Vec3& v);
    void Set(const char* uniform, float x, float y, float z, float w);
    void Set(const char* uniform, const Mat4& m);
    void SetArray4(const char* uniform, const float* values, int count);

    const std::string& Name() const { return mName; }
    const SpirvProgram& Spirv() const { return mSpirv; }
    VkShaderModule VertexModule() const { return mModules[0]; }
    VkShaderModule FragmentModule() const { return mModules[1]; }
    VkDescriptorSetLayout SetLayout() const { return mSetLayout; }
    VkPipelineLayout Layout() const { return mLayout; }

    /// The uniform block as the shaders read it; Changed() until the draw that copied it calls Copied().
    const std::vector<uint8_t>& Block() const { return mBlock; }
    bool Changed() const { return mChanged; }
    void Copied() { mChanged = false; }

    /// One entry per texture binding of the program, in binding order.
    struct TextureSlot {
        uint32_t binding = 0;
        VkDescriptorType type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        int unit = 0;   // the texture unit it reads (Set(name, int); 0 until set, as OpenGL)
        int glType = 0;   // sampler2D, sampler2DShadow ... (OpenGL's number)
    };
    const std::vector<TextureSlot>& Textures() const { return mTextures; }   // set 0's (not the material)
    /// The material texture (uTexture) in set 2: whether the program has it, and the unit it reads.
    bool UsesMaterial() const { return mSpirv.usesMaterial; }
    int MaterialUnit() const { return mMaterialUnit; }

    /// The program Use() made current (null: none).
    static Program* Current();

private:
    const SpirvUniform* Find(const char* uniform);
    void Write(const SpirvUniform& u, const void* data, size_t bytes);

    std::string mName;
    SpirvProgram mSpirv;
    std::unordered_map<std::string, int> mIndex;   // uniform name -> mSpirv.uniforms
    std::vector<uint8_t> mBlock;
    bool mChanged = true;
    std::vector<TextureSlot> mTextures;
    int mMaterialUnit = 0;
    VkShaderModule mModules[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkDescriptorSetLayout mSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout mLayout = VK_NULL_HANDLE;
};

}  // namespace reborn::vk

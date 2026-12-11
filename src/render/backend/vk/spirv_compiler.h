// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/vk/spirv_compiler.h - The GLSL shaders as SPIR-V for the Vulkan backend (milestone S.3)
// =====================================================================================================
//  The OpenGL shaders are compiled once more, at run time, with glslang (src/third_party/glslang):
//
//      SpirvProgram world;
//      if (CompileSpirv("world", shaders::kWorldVertex, shaders::kLitFragment, world)) ...
//      world.vertex / world.fragment     the SPIR-V words of the two stages
//      world.Find("uViewProj")           where the uniform lives in the program's uniform block
//
//  Same sources as OpenGL, with Vulkan's relaxed rules: the loose uniforms (uniform mat4 uViewProj;) become one
//  uniform block, set 0 binding 31 ("Uniforms", std140 offsets taken from glslang's reflection); the textures get
//  bindings from 0; inputs and outputs without a layout get locations in order. So a renderer keeps setting
//  uniforms by name, as ShaderProgram::Set does, and the Vulkan side copies them into the block.
//
//  --vk-shader-test compiles every program of the renderer (both looks) and reports each one's size and uniforms.
// =====================================================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace reborn::vk {

/// A uniform of the program's uniform block, or a texture (sampler: offset -1, binding >= 0).
struct SpirvUniform {
    std::string name;
    int offset = -1;     // bytes into the uniform block (-1: not in it)
    int arraySize = 1;
    int glType = 0;      // GL_FLOAT_MAT4 etc. (the type the OpenGL reflection would give)
    int binding = -1;    // textures: their binding in set 0
};

struct SpirvProgram {
    std::vector<uint32_t> vertex, fragment;
    std::vector<SpirvUniform> uniforms;   // the block's members and the textures
    int uniformBlockSize = 0;             // bytes; 0 = no uniform block
    int uniformBlockBinding = 0;          // its binding in set 0
    std::string log;                      // compiler messages (warnings, or why it failed)

    const SpirvUniform* Find(const char* name) const;
};

/// Compiles a program's two stages (GLSL as the OpenGL renderer uses it). False with the reason in out.log.
bool CompileSpirv(const std::string& name, const char* vertexSource, const char* fragmentSource, SpirvProgram& out);

/// --vk-shader-test: every program of the renderer, both looks. Returns 0 when all compile.
int SpirvSelfTest();

}  // namespace reborn::vk

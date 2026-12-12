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
//  Milestone S.5: resources a shader declares in set 1 (the ray scene: layout(set = 1, binding = n)) keep their
//  bindings and are not the program's; the program's layout then has the ray scene's set as its second.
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
    int binding = -1;    // textures: their binding in set 0 (the material: in set 2)
    bool material = false;   // the material texture (uTexture) in a set of its own (CompileSpirv's materialSet)
};

struct SpirvProgram {
    std::vector<uint32_t> vertex, fragment;
    std::vector<SpirvUniform> uniforms;   // the block's members and the textures
    int uniformBlockSize = 0;             // bytes; 0 = no uniform block
    int uniformBlockBinding = 0;          // its binding in set 0
    std::string log;                      // compiler messages (warnings, or why it failed)
    bool usesRayScene = false;            // milestone S.5: reads set 1, the ray scene (vk_raytracing.h)
    bool usesMaterial = false;            // reads its material texture from set 2, binding 0

    const SpirvUniform* Find(const char* name) const;
};

/// Compiles a program's two stages (GLSL as the OpenGL renderer uses it). False with the reason in out.log.
/// materialSet: its sampler2D uTexture (the draw's material, which changes from draw to draw) goes into set 2 alone,
/// so a draw binds a set made once per texture instead of writing its whole set 0 again.
bool CompileSpirv(const std::string& name, const char* vertexSource, const char* fragmentSource, SpirvProgram& out,
                  bool materialSet = false);

/// Milestone S.5: a compute shader (GLSL 460, explicit bindings and push constants). False with the reason in log.
bool CompileCompute(const std::string& name, const char* source, std::vector<uint32_t>& out, std::string& log);

/// --vk-shader-test: every program of the renderer, both looks. Returns 0 when all compile.
int SpirvSelfTest();

}  // namespace reborn::vk

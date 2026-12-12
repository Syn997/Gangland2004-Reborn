// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/shader_program.h - A shader program of the renderer, on OpenGL or Vulkan (milestone S.3b)
// =====================================================================================================
//      ShaderProgram program;
//      program.Build("world", vertexSource, fragmentSource);
//      program.Use();
//      program.Set("uFogDensity", 0.002f);
//
//  The same GLSL on both. OpenGL: render/backend/gl/shader.h (GlProgram), exactly the calls as before. Vulkan:
//  render/backend/vk/vk_program.h - the source becomes SPIR-V, the uniforms are kept in a copy of the program's
//  uniform block (set by name, as on OpenGL) that goes with each draw. Setting a uniform the shader does not have
//  is ignored on both, so one set of "frame uniforms" can be applied to several programs.
// =====================================================================================================
#pragma once

#include "core/math_types.h"

#include <memory>
#include <string>

namespace reborn {

class GlProgram;
namespace vk {
class Program;
}

class ShaderProgram {
public:
    ShaderProgram();
    ~ShaderProgram();
    ShaderProgram(const ShaderProgram&) = delete;
    ShaderProgram& operator=(const ShaderProgram&) = delete;

    /// Compiles and links (on the API that runs). Errors are logged with `name`.
    bool Build(const std::string& name, const char* vertexSource, const char* fragmentSource);

    /// OpenGL only: shader files and the program cache (see render/backend/gl/shader.h).
    static void Configure(const std::string& shaderDirectory, const std::string& cacheDirectory, bool dump);
    static int CachedPrograms();
    static int CompiledPrograms();

    void Use() const;

    void Set(const char* uniform, int value);
    void Set(const char* uniform, float value);
    void Set(const char* uniform, const Vec3& v);
    void Set(const char* uniform, float x, float y, float z, float w);
    void Set(const char* uniform, const Mat4& m);
    void SetArray4(const char* uniform, const float* values, int count);

    /// The Vulkan side (null on OpenGL).
    vk::Program* Vulkan() const { return mVk.get(); }

private:
    std::unique_ptr<GlProgram> mGl;
    std::unique_ptr<vk::Program> mVk;
};

}  // namespace reborn

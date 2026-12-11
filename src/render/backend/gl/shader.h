// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/gl/shader.h - A linked GLSL program with cached uniform locations
// =====================================================================================================
//      ShaderProgram program;
//      program.Build("world", vertexSource, fragmentSource);
//      program.Use();
//      program.Set("uFogDensity", 0.002f);
//      program.Set("uViewProj", viewProj);
//
//  Setting a uniform the shader does not have is silently ignored (like OpenGL does), so one set of
//  "frame uniforms" can be applied to several programs.
//
//  Milestone G.6 - shaders in files and a program cache (ShaderProgram::Configure, once, before the first Build):
//    * shaders/<name>.vert and shaders/<name>.frag next to the executable replace the built-in source of the
//      program <name> (spaces become '_', e.g. shaders/character_shadow.frag); --dump-shaders writes the built-in
//      ones there to start from. A file that does not compile falls back to the built-in source (logged).
//    * with OpenGL 4.1+ the linked programs are kept in cache/shaders/ (glGetProgramBinary) and loaded from there
//      next time, keyed by the sources and the driver; a stale or rejected file is simply rebuilt.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/backend/gl/gl_api.h"

#include <string>
#include <unordered_map>

namespace reborn {

class ShaderProgram {
public:
    ShaderProgram() = default;
    ~ShaderProgram();
    ShaderProgram(const ShaderProgram&) = delete;
    ShaderProgram& operator=(const ShaderProgram&) = delete;

    /// Compiles and links. Errors are logged with `name` so they can be traced back.
    bool Build(const std::string& name, const char* vertexSource, const char* fragmentSource);

    /// Where shader files and the program cache live (empty = none); `dump` writes the built-in sources out.
    static void Configure(const std::string& shaderDirectory, const std::string& cacheDirectory, bool dump);
    /// Programs loaded from the cache / compiled this run.
    static int CachedPrograms();
    static int CompiledPrograms();

    void Use() const { glUseProgram(mProgram); }
    GLuint Handle() const { return mProgram; }

    /// Location of a uniform (-1 if the shader has none of that name). Cached.
    GLint Location(const char* uniform);

    void Set(const char* uniform, int value) { glUniform1i(Location(uniform), value); }
    void Set(const char* uniform, float value) { glUniform1f(Location(uniform), value); }
    void Set(const char* uniform, const Vec3& v) { glUniform3f(Location(uniform), v.x, v.y, v.z); }
    void Set(const char* uniform, float x, float y, float z, float w) { glUniform4f(Location(uniform), x, y, z, w); }
    void Set(const char* uniform, const Mat4& m) { glUniformMatrix4fv(Location(uniform), 1, GL_FALSE, m.m); }
    void SetArray4(const char* uniform, const float* values, int count) { glUniform4fv(Location(uniform), count, values); }

private:
    bool Compile(const std::string& vertexSource, const std::string& fragmentSource, bool retrievable);
    GLuint mProgram = 0;
    std::string mName;
    std::unordered_map<std::string, GLint> mLocations;
};

}  // namespace reborn

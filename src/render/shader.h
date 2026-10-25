// =====================================================================================================
//  render/shader.h - A linked GLSL program with cached uniform locations
// =====================================================================================================
//      ShaderProgram program;
//      program.Build("world", vertexSource, fragmentSource);
//      program.Use();
//      program.Set("uFogDensity", 0.002f);
//      program.Set("uViewProj", viewProj);
//
//  Setting a uniform the shader does not have is silently ignored (like OpenGL does), so one set of
//  "frame uniforms" can be applied to several programs.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "render/gl_api.h"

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

    void Use() const { glUseProgram(mProgram); }
    GLuint Handle() const { return mProgram; }

    /// Location of a uniform (-1 if the shader has none of that name). Cached.
    GLint Location(const char* uniform);

    void Set(const char* uniform, int value) { glUniform1i(Location(uniform), value); }
    void Set(const char* uniform, float value) { glUniform1f(Location(uniform), value); }
    void Set(const char* uniform, const Vec3& v) { glUniform3f(Location(uniform), v.x, v.y, v.z); }
    void Set(const char* uniform, float x, float y, float z, float w) { glUniform4f(Location(uniform), x, y, z, w); }
    void Set(const char* uniform, const Mat4& m) { glUniformMatrix4fv(Location(uniform), 1, GL_FALSE, m.m); }

private:
    GLuint mProgram = 0;
    std::string mName;
    std::unordered_map<std::string, GLint> mLocations;
};

}  // namespace reborn

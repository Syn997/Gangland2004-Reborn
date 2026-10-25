// render/shader.cpp - see shader.h
#include "render/shader.h"

#include "core/log.h"

namespace reborn {

namespace {

GLuint CompileStage(const std::string& programName, GLenum stage, const char* source) {
    GLuint shader = glCreateShader(stage);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        LogError("shader '%s' (%s) failed to compile:\n%s", programName.c_str(),
                 stage == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

}  // namespace

ShaderProgram::~ShaderProgram() {
    if (mProgram) glDeleteProgram(mProgram);
}

bool ShaderProgram::Build(const std::string& name, const char* vertexSource, const char* fragmentSource) {
    mName = name;
    GLuint vs = CompileStage(name, GL_VERTEX_SHADER, vertexSource);
    GLuint fs = CompileStage(name, GL_FRAGMENT_SHADER, fragmentSource);
    if (!vs || !fs) return false;

    mProgram = glCreateProgram();
    glAttachShader(mProgram, vs);
    glAttachShader(mProgram, fs);
    glLinkProgram(mProgram);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(mProgram, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(mProgram, sizeof(log), nullptr, log);
        LogError("shader '%s' failed to link:\n%s", name.c_str(), log);
        glDeleteProgram(mProgram);
        mProgram = 0;
        return false;
    }
    return true;
}

GLint ShaderProgram::Location(const char* uniform) {
    auto it = mLocations.find(uniform);
    if (it != mLocations.end()) return it->second;
    GLint location = glGetUniformLocation(mProgram, uniform);
    mLocations.emplace(uniform, location);
    return location;
}

}  // namespace reborn

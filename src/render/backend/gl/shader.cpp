// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/gl/shader.cpp - see shader.h
#include "render/backend/gl/shader.h"

#include "core/log.h"

#include <cstdint>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace reborn {

namespace {

namespace fs = std::filesystem;

std::string gShaderDirectory, gCacheDirectory;
bool gDump = false;
int gCached = 0, gCompiled = 0;

std::string FileName(std::string name) {
    for (char& c : name)
        if (c == ' ' || c == '/' || c == '\\') c = '_';
    return name;
}

bool ReadText(const fs::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream text;
    text << in.rdbuf();
    out = text.str();
    return true;
}

void WriteText(const fs::path& path, const std::string& text) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary);
    out << text;
}

uint64_t Fnv1a(const std::string& text, uint64_t hash = 1469598103934665603ull) {
    for (unsigned char c : text) hash = (hash ^ c) * 1099511628211ull;
    return hash;
}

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

void ShaderProgram::Configure(const std::string& shaderDirectory, const std::string& cacheDirectory, bool dump) {
    gShaderDirectory = shaderDirectory;
    gCacheDirectory = cacheDirectory;
    gDump = dump;
}

int ShaderProgram::CachedPrograms() { return gCached; }
int ShaderProgram::CompiledPrograms() { return gCompiled; }

bool ShaderProgram::Compile(const std::string& vertexSource, const std::string& fragmentSource, bool retrievable) {
    GLuint vs = CompileStage(mName, GL_VERTEX_SHADER, vertexSource.c_str());
    GLuint fs = CompileStage(mName, GL_FRAGMENT_SHADER, fragmentSource.c_str());
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }
    mProgram = glCreateProgram();
    if (retrievable) glProgramParameteri(mProgram, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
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
        LogError("shader '%s' failed to link:\n%s", mName.c_str(), log);
        glDeleteProgram(mProgram);
        mProgram = 0;
        return false;
    }
    return true;
}

bool ShaderProgram::Build(const std::string& name, const char* vertexSource, const char* fragmentSource) {
    mName = name;
    mLocations.clear();
    if (mProgram) glDeleteProgram(mProgram), mProgram = 0;
    std::string vertex = vertexSource, fragment = fragmentSource;
    // shaders/<name>.vert / .frag replace the built-in source; --dump-shaders writes the built-in ones out
    if (!gShaderDirectory.empty()) {
        const fs::path base = fs::u8path(gShaderDirectory) / FileName(name);
        const fs::path vertexFile = base.string() + ".vert", fragmentFile = base.string() + ".frag";
        if (gDump) {
            std::error_code error;
            if (!fs::exists(vertexFile, error)) WriteText(vertexFile, vertex);
            if (!fs::exists(fragmentFile, error)) WriteText(fragmentFile, fragment);
        }
        std::string fileVertex, fileFragment;
        const bool hasVertex = ReadText(vertexFile, fileVertex), hasFragment = ReadText(fragmentFile, fileFragment);
        if ((hasVertex && fileVertex != vertex) || (hasFragment && fileFragment != fragment)) {
            const std::string v = hasVertex ? fileVertex : vertex, f = hasFragment ? fileFragment : fragment;
            if (Compile(v, f, false)) {
                LogInfo("shader '%s' from %s", name.c_str(), base.parent_path().u8string().c_str());
                ++gCompiled;
                return true;
            }
            LogWarn("shader '%s': the file does not build, the built-in source is used", name.c_str());
        }
    }
    // the program cache (OpenGL 4.1+: glGetProgramBinary)
    const bool canCache = !gCacheDirectory.empty() && glProgramBinary && glGetProgramBinary && glProgramParameteri;
    fs::path cacheFile;
    if (canCache) {
        uint64_t key = Fnv1a(vertex);
        key = Fnv1a(fragment, key);
        key = Fnv1a((const char*)glGetString(GL_VERSION), key);
        key = Fnv1a((const char*)glGetString(GL_RENDERER), key);
        char hex[24];
        std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)key);
        cacheFile = fs::u8path(gCacheDirectory) / "shaders" / (FileName(name) + "_" + hex + ".bin");
        std::string bytes;
        if (ReadText(cacheFile, bytes) && bytes.size() > 4) {
            uint32_t format = 0;
            std::memcpy(&format, bytes.data(), 4);
            mProgram = glCreateProgram();
            glProgramBinary(mProgram, format, bytes.data() + 4, (GLsizei)(bytes.size() - 4));
            GLint ok = 0;
            glGetProgramiv(mProgram, GL_LINK_STATUS, &ok);
            if (ok) {
                ++gCached;
                return true;
            }
            glDeleteProgram(mProgram);   // another driver version: rebuilt below
            mProgram = 0;
        }
    }
    if (!Compile(vertex, fragment, canCache)) return false;
    ++gCompiled;
    if (canCache) {
        GLint length = 0;
        glGetProgramiv(mProgram, GL_PROGRAM_BINARY_LENGTH, &length);
        if (length > 0) {
            std::string bytes(4 + (size_t)length, '\0');
            GLenum format = 0;
            GLsizei written = 0;
            glGetProgramBinary(mProgram, length, &written, &format, &bytes[4]);
            if (written > 0) {
                const uint32_t f = format;
                std::memcpy(&bytes[0], &f, 4);
                bytes.resize(4 + (size_t)written);
                WriteText(cacheFile, bytes);
            }
        }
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

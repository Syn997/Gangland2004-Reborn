// SPDX-License-Identifier: GPL-3.0-or-later
// render/shader_program.cpp - see shader_program.h
#include "render/shader_program.h"

#include "render/backend/gl/shader.h"
#include "render/backend/vk/vk_program.h"
#include "render/gpu.h"

namespace reborn {

ShaderProgram::ShaderProgram() = default;
ShaderProgram::~ShaderProgram() = default;

bool ShaderProgram::Build(const std::string& name, const char* vertexSource, const char* fragmentSource) {
    if (gpu::ActiveApi() == gpu::Api::Vulkan) {
        mVk = std::make_unique<vk::Program>();
        return mVk->Build(name, vertexSource, fragmentSource);
    }
    mGl = std::make_unique<GlProgram>();
    return mGl->Build(name, vertexSource, fragmentSource);
}

void ShaderProgram::Configure(const std::string& shaderDirectory, const std::string& cacheDirectory, bool dump) {
    GlProgram::Configure(shaderDirectory, cacheDirectory, dump);
}
int ShaderProgram::CachedPrograms() { return GlProgram::CachedPrograms(); }
int ShaderProgram::CompiledPrograms() { return GlProgram::CompiledPrograms(); }

void ShaderProgram::Use() const {
    if (mGl) mGl->Use();
    else if (mVk) mVk->Use();
}

#define REBORN_PROGRAM_SET(call) \
    if (mGl) mGl->call;          \
    else if (mVk) mVk->call

void ShaderProgram::Set(const char* uniform, int value) { REBORN_PROGRAM_SET(Set(uniform, value)); }
void ShaderProgram::Set(const char* uniform, float value) { REBORN_PROGRAM_SET(Set(uniform, value)); }
void ShaderProgram::Set(const char* uniform, const Vec3& v) { REBORN_PROGRAM_SET(Set(uniform, v)); }
void ShaderProgram::Set(const char* uniform, float x, float y, float z, float w) { REBORN_PROGRAM_SET(Set(uniform, x, y, z, w)); }
void ShaderProgram::Set(const char* uniform, const Mat4& m) { REBORN_PROGRAM_SET(Set(uniform, m)); }
void ShaderProgram::SetArray4(const char* uniform, const float* values, int count) {
    REBORN_PROGRAM_SET(SetArray4(uniform, values, count));
}

#undef REBORN_PROGRAM_SET

}  // namespace reborn

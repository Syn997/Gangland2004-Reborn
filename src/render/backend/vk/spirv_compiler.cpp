// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/spirv_compiler.cpp - see spirv_compiler.h
#include "render/backend/vk/spirv_compiler.h"

#include "core/log.h"
#include "render/shaders/shader_sources.h"

#include "SPIRV/GlslangToSpv.h"
#include "glslang/Public/ResourceLimits.h"
#include "glslang/Public/ShaderLang.h"

#include <cstring>
#include <memory>
#include <unordered_map>

namespace reborn::vk {

namespace {

constexpr const char* kUniformBlock = "Uniforms";
constexpr unsigned kUniformBlockBinding = 31;

void InitializeOnce() {
    static const bool done = [] {
        glslang::InitializeProcess();
        return true;
    }();
    (void)done;
}

std::unique_ptr<glslang::TShader> ParseStage(EShLanguage stage, const char* source, const std::string& name,
                                             std::string& log) {
    auto shader = std::make_unique<glslang::TShader>(stage);
    const char* names[] = {name.c_str()};
    shader->setStringsWithLengthsAndNames(&source, nullptr, names, 1);
    shader->setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
    shader->setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_2);
    shader->setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_5);
    shader->setEnvInputVulkanRulesRelaxed();   // loose uniforms -> one block, as written for OpenGL
    shader->setGlobalUniformBlockName(kUniformBlock);
    shader->setGlobalUniformSet(0);
    shader->setGlobalUniformBinding(kUniformBlockBinding);   // the textures count from 0
    shader->setAutoMapBindings(true);
    shader->setAutoMapLocations(true);
    const auto messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    if (!shader->parse(GetDefaultResources(), 330, false, messages)) {
        log += std::string(stage == EShLangVertex ? "vertex: " : "fragment: ") + shader->getInfoLog();
        return nullptr;
    }
    const char* info = shader->getInfoLog();
    if (info && *info) log += info;
    return shader;
}

/// glslang numbers each stage's textures on its own (the crowd's vertex texture and the fragment's first one both
/// got 0), so the bindings are set here: texture i of the program gets binding i in every stage, found by name.
/// Returns how many bindings it could not place (a resource without a name it knows): then the program is refused.
int SetTextureBindings(std::vector<uint32_t>& spirv, const std::vector<SpirvUniform>& uniforms) {
    constexpr uint32_t kOpName = 5, kOpDecorate = 71, kDecorationBinding = 33;
    std::unordered_map<uint32_t, int> bindingOf;   // result id -> binding
    for (size_t at = 5; at < spirv.size();) {
        const uint32_t words = spirv[at] >> 16, op = spirv[at] & 0xFFFF;
        if (words == 0) break;
        if (op == kOpName && words >= 3) {
            const char* name = reinterpret_cast<const char*>(&spirv[at + 2]);
            const size_t limit = (words - 2) * 4;
            const std::string text(name, strnlen(name, limit));
            for (const SpirvUniform& u : uniforms)
                if (u.offset < 0 && u.name == text) bindingOf[spirv[at + 1]] = u.binding;
        }
        at += words;
    }
    int unplaced = 0;
    for (size_t at = 5; at < spirv.size();) {
        const uint32_t words = spirv[at] >> 16, op = spirv[at] & 0xFFFF;
        if (words == 0) break;
        if (op == kOpDecorate && words == 4 && spirv[at + 2] == kDecorationBinding) {
            auto it = bindingOf.find(spirv[at + 1]);
            if (it != bindingOf.end()) spirv[at + 3] = (uint32_t)it->second;
            else if (spirv[at + 3] != kUniformBlockBinding) ++unplaced;
        }
        at += words;
    }
    return unplaced;
}

}  // namespace

const SpirvUniform* SpirvProgram::Find(const char* name) const {
    for (const SpirvUniform& u : uniforms)
        if (u.name == name) return &u;
    return nullptr;
}

bool CompileSpirv(const std::string& name, const char* vertexSource, const char* fragmentSource, SpirvProgram& out) {
    InitializeOnce();
    out = SpirvProgram{};
    auto vertex = ParseStage(EShLangVertex, vertexSource, name, out.log);
    auto fragment = ParseStage(EShLangFragment, fragmentSource, name, out.log);
    if (!vertex || !fragment) return false;

    glslang::TProgram program;
    program.addShader(vertex.get());
    program.addShader(fragment.get());
    const auto messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    if (!program.link(messages) || !program.mapIO()) {
        out.log += std::string("link: ") + program.getInfoLog();
        return false;
    }
    if (!program.buildReflection(EShReflectionDefault)) {
        out.log += "reflection failed";
        return false;
    }

    int block = -1;
    for (int i = 0; i < program.getNumUniformBlocks(); ++i) {
        const glslang::TObjectReflection& b = program.getUniformBlock(i);
        if (b.name == kUniformBlock) {
            block = i;
            out.uniformBlockSize = b.size;
            out.uniformBlockBinding = b.getBinding();
        }
    }
    for (int i = 0; i < program.getNumUniformVariables(); ++i) {
        const glslang::TObjectReflection& u = program.getUniform(i);
        SpirvUniform entry;
        entry.name = u.name;
        entry.arraySize = u.size;
        entry.glType = u.glDefineType;
        if (block >= 0 && u.index == block) {
            entry.offset = u.offset;
        } else {
            entry.binding = u.getBinding();
        }
        // "uLights[0]" as OpenGL names an array: found as "uLights" too
        const size_t bracket = entry.name.find("[0]");
        if (bracket != std::string::npos && bracket + 3 == entry.name.size()) entry.name.resize(bracket);
        out.uniforms.push_back(std::move(entry));
    }

    int nextBinding = 0;
    for (SpirvUniform& u : out.uniforms)
        if (u.offset < 0) u.binding = nextBinding++;

    glslang::SpvOptions options;
    options.disableOptimizer = true;   // no SPIRV-Tools in the build; the driver optimises
    spv::SpvBuildLogger logger;
    glslang::GlslangToSpv(*program.getIntermediate(EShLangVertex), out.vertex, &logger, &options);
    glslang::GlslangToSpv(*program.getIntermediate(EShLangFragment), out.fragment, &logger, &options);
    if (SetTextureBindings(out.vertex, out.uniforms) + SetTextureBindings(out.fragment, out.uniforms) > 0) {
        out.log += "a resource binding the compiler's reflection does not name";
        return false;
    }
    const std::string messagesText = logger.getAllMessages();
    if (!messagesText.empty()) out.log += messagesText;
    return !out.vertex.empty() && !out.fragment.empty();
}

int SpirvSelfTest() {
    using namespace shaders;
    struct Entry {
        const char* name;
        const char* vertex;
        const char* fragment;
    };
    const Entry programs[] = {
        {"world", kWorldVertex, kLitFragment},
        {"character", kCharacterVertex, kLitFragment},
        {"shadow", kShadowVertex, kShadowFragment},
        {"character shadow", kCharacterShadowVertex, kShadowFragment},
        {"sprite", kSpriteVertex, kSpriteFragment},
        {"rain", kRainVertex, kRainFragment},
        {"crowd", kCrowdVertex, InstancedLitFragment()},
        {"crowd shadow", kCrowdShadowVertex, kShadowFragment},
        {"world modern", Modern(kWorldVertex), Modern(kLitFragment)},
        {"character modern", Modern(kCharacterVertex), Modern(kLitFragment)},
        {"crowd modern", Modern(kCrowdVertex), Modern(InstancedLitFragment())},
        {"point shadow", kPointShadowVertex, kPointShadowFragment},
        {"character point shadow", kCharacterPointShadowVertex, kPointShadowFragment},
        {"crowd point shadow", kCrowdPointShadowVertex, kPointShadowFragment},
        {"post ssao", kFullscreenVertex, kSsaoFragment},
        {"post bright", kFullscreenVertex, kBrightFragment},
        {"post blur", kFullscreenVertex, kBlurFragment},
        {"post composite", kFullscreenVertex, kCompositeFragment},
        {"post fsr easu", kFullscreenVertex, kFsrEasuFragment},
        {"post fsr rcas", kFullscreenVertex, kFsrRcasFragment},
        {"post volume", kFullscreenVertex, kVolumeFragment},
        {"post composite modern", kFullscreenVertex, kCompositeModernFragment},
        {"post gtao", kFullscreenVertex, kGtaoFragment},
        {"post taa", kFullscreenVertex, kTaaFragment},
        {"ui", kUiVertex, kUiFragment},
    };
    int failed = 0;
    for (const Entry& e : programs) {
        SpirvProgram p;
        if (!CompileSpirv(e.name, e.vertex, e.fragment, p)) {
            ++failed;
            LogError("vk-shader-test: %s FAILED\n%s", e.name, p.log.c_str());
            continue;
        }
        int textures = 0;
        bool clash = false;   // two resources on one binding (the block included)
        for (size_t i = 0; i < p.uniforms.size(); ++i) {
            const SpirvUniform& u = p.uniforms[i];
            if (u.offset >= 0) continue;
            ++textures;
            clash |= p.uniformBlockSize > 0 && u.binding == p.uniformBlockBinding;
            for (size_t j = i + 1; j < p.uniforms.size(); ++j)
                clash |= p.uniforms[j].offset < 0 && p.uniforms[j].binding == u.binding;
        }
        if (clash) {
            ++failed;
            LogError("vk-shader-test: %s: two resources share a binding", e.name);
            continue;
        }
        LogInfo("vk-shader-test: %-24s %6zu + %6zu words, uniform block %5d bytes, %2zu uniforms, %d textures%s",
                e.name, p.vertex.size(), p.fragment.size(), p.uniformBlockSize, p.uniforms.size() - textures,
                textures, p.log.empty() ? "" : " (with messages)");
        if (!p.log.empty()) LogInfo("%s", p.log.c_str());
    }
    LogInfo("vk-shader-test: %d of %zu programs failed", failed, sizeof(programs) / sizeof(programs[0]));
    return failed == 0 ? 0 : 2;
}

}  // namespace reborn::vk

// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/spirv_compiler.cpp - see spirv_compiler.h
#include "render/backend/vk/spirv_compiler.h"

#include "core/log.h"
#include "render/shaders/shader_sources.h"

#include "SPIRV/GlslangToSpv.h"
#include "glslang/Public/ResourceLimits.h"
#ifdef _MSC_VER   // glslang's own header (a parameter named as a member); its type tells a resource's set
#pragma warning(push)
#pragma warning(disable : 4458)
#endif
#include "glslang/Include/Types.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif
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

const char* StageName(EShLanguage stage) {
    return stage == EShLangVertex ? "vertex: " : stage == EShLangFragment ? "fragment: " : "compute: ";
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
        log += std::string(StageName(stage)) + shader->getInfoLog();
        return nullptr;
    }
    const char* info = shader->getInfoLog();
    if (info && *info) log += info;
    return shader;
}

/// glslang numbers each stage's textures on its own (the crowd's vertex texture and the fragment's first one both
/// got 0), so the bindings are set here: texture i of the program gets binding i in every stage, found by name.
/// Returns how many bindings it could not place (a resource without a name it knows): then the program is refused.
int SetTextureBindings(std::vector<uint32_t>& spirv, const std::vector<SpirvUniform>& uniforms, std::string& log) {
    constexpr uint32_t kOpName = 5, kOpDecorate = 71, kDecorationBinding = 33, kDecorationDescriptorSet = 34;
    std::unordered_map<uint32_t, int> bindingOf;   // result id -> binding
    std::unordered_map<uint32_t, bool> rayScene;   // milestone S.5: ids in set 1 keep their binding
    std::unordered_map<uint32_t, bool> material;   // the material texture: moved to set 2
    std::unordered_map<uint32_t, std::string> names;
    for (size_t at = 5; at < spirv.size();) {
        const uint32_t words = spirv[at] >> 16, op = spirv[at] & 0xFFFF;
        if (words == 0) break;
        if (op == kOpDecorate && words == 4 && spirv[at + 2] == kDecorationDescriptorSet && spirv[at + 3] == 1)
            rayScene[spirv[at + 1]] = true;
        if (op == kOpName && words >= 3) {
            const char* name = reinterpret_cast<const char*>(&spirv[at + 2]);
            const size_t limit = (words - 2) * 4;
            const std::string text(name, strnlen(name, limit));
            names[spirv[at + 1]] = text;
            for (const SpirvUniform& u : uniforms)
                if (u.offset < 0 && u.name == text) {
                    bindingOf[spirv[at + 1]] = u.binding;
                    if (u.material) material[spirv[at + 1]] = true;
                }
        }
        at += words;
    }
    int unplaced = 0;
    for (size_t at = 5; at < spirv.size();) {
        const uint32_t words = spirv[at] >> 16, op = spirv[at] & 0xFFFF;
        if (words == 0) break;
        if (op == kOpDecorate && words == 4 && spirv[at + 2] == kDecorationDescriptorSet && material.count(spirv[at + 1]))
            spirv[at + 3] = 2;
        if (op == kOpDecorate && words == 4 && spirv[at + 2] == kDecorationBinding) {
            auto it = bindingOf.find(spirv[at + 1]);
            if (it != bindingOf.end()) spirv[at + 3] = (uint32_t)it->second;
            else if (spirv[at + 3] != kUniformBlockBinding && !rayScene.count(spirv[at + 1])) {
                ++unplaced;
                log += "unplaced resource: " + names[spirv[at + 1]] + "\n";
            }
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

bool CompileSpirv(const std::string& name, const char* vertexSource, const char* fragmentSource, SpirvProgram& out,
                  bool materialSet) {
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
        if (block < 0 || u.index != block) {   // milestone S.5: set 1 is the ray scene's, not the program's
            const glslang::TType* type = u.getType();
            if (type && type->getQualifier().hasSet() && type->getQualifier().layoutSet == 1) {
                out.usesRayScene = true;
                continue;
            }
        }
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
        if (materialSet && entry.offset < 0 && entry.name == "uTexture" && entry.glType == 0x8B5E) {   // sampler2D
            entry.material = true;
            out.usesMaterial = true;
        }
        out.uniforms.push_back(std::move(entry));
    }

    int nextBinding = 0;
    for (SpirvUniform& u : out.uniforms)
        if (u.offset < 0) u.binding = u.material ? 0 : nextBinding++;

    glslang::SpvOptions options;
    options.disableOptimizer = true;   // no SPIRV-Tools in the build; the driver optimises
    spv::SpvBuildLogger logger;
    glslang::GlslangToSpv(*program.getIntermediate(EShLangVertex), out.vertex, &logger, &options);
    glslang::GlslangToSpv(*program.getIntermediate(EShLangFragment), out.fragment, &logger, &options);
    if (SetTextureBindings(out.vertex, out.uniforms, out.log) + SetTextureBindings(out.fragment, out.uniforms, out.log) > 0) {
        out.log += "a resource binding the compiler's reflection does not name";
        return false;
    }
    const std::string messagesText = logger.getAllMessages();
    if (!messagesText.empty()) out.log += messagesText;
    return !out.vertex.empty() && !out.fragment.empty();
}

bool CompileCompute(const std::string& name, const char* source, std::vector<uint32_t>& out, std::string& log) {
    InitializeOnce();
    out.clear();
    auto shader = std::make_unique<glslang::TShader>(EShLangCompute);
    const char* names[] = {name.c_str()};
    shader->setStringsWithLengthsAndNames(&source, nullptr, names, 1);
    shader->setEnvInput(glslang::EShSourceGlsl, EShLangCompute, glslang::EShClientVulkan, 100);
    shader->setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_2);
    shader->setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_5);
    const auto messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    if (!shader->parse(GetDefaultResources(), 460, false, messages)) {
        log += std::string(StageName(EShLangCompute)) + shader->getInfoLog();
        return false;
    }
    glslang::TProgram program;
    program.addShader(shader.get());
    if (!program.link(messages)) {
        log += std::string("link: ") + program.getInfoLog();
        return false;
    }
    glslang::SpvOptions options;
    options.disableOptimizer = true;
    spv::SpvBuildLogger logger;
    glslang::GlslangToSpv(*program.getIntermediate(EShLangCompute), out, &logger, &options);
    log += logger.getAllMessages();
    return !out.empty();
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
        {"world ray", RayTraced(Modern(kWorldVertex), false), RayTraced(Modern(kLitFragment), true)},
        {"character ray", RayTraced(Modern(kCharacterVertex), false), RayTraced(Modern(kLitFragment), true)},
        {"crowd ray", RayTraced(Modern(kCrowdVertex), false), RayTraced(Modern(InstancedLitFragment()), true)},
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
        if (!CompileSpirv(e.name, e.vertex, e.fragment, p, std::strcmp(e.name, "ui") != 0)) {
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
            if (u.material) continue;   // alone in set 2
            clash |= p.uniformBlockSize > 0 && u.binding == p.uniformBlockBinding;
            for (size_t j = i + 1; j < p.uniforms.size(); ++j)
                clash |= p.uniforms[j].offset < 0 && !p.uniforms[j].material && p.uniforms[j].binding == u.binding;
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
    {   // milestone S.5: the men's poses for the ray scene
        std::vector<uint32_t> code;
        std::string log;
        if (!CompileCompute("ray pose", kRayPoseCompute, code, log)) {
            ++failed;
            LogError("vk-shader-test: ray pose FAILED\n%s", log.c_str());
        } else {
            LogInfo("vk-shader-test: %-24s %6zu words (compute)", "ray pose", code.size());
        }
    }
    LogInfo("vk-shader-test: %d of %zu programs failed", failed, sizeof(programs) / sizeof(programs[0]) + 1);
    return failed == 0 ? 0 : 2;
}

}  // namespace reborn::vk

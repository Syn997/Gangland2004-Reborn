// SPDX-License-Identifier: GPL-3.0-or-later
// render/passes/pictures.cpp - the HUD's portraits and the shop's model views (members of Renderer, see renderer.h)
#include "render/renderer_internal.h"

#include "core/log.h"
#include "formats/mmo_model.h"
#include "render/backend/vk/vk_device.h"
#include "render/shaders/shader_sources.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

using namespace renderer_detail;

// ---------------------------------------------------------------------------------------- portraits

GLuint Renderer::PortraitTexture(int key) const {
    auto it = mPortraitTextures.find(key);
    return it != mPortraitTextures.end() ? it->second : 0;
}

// The original renders the selected man live into the HUD's portrait frame ("character render window"): its
// camera sits at the animation's crwcampos (character.ini), in front of the head. Reborn does the same with a
// fixed studio light, into one texture per man.
void Renderer::PreparePictureTarget() {
    if (OnVulkan()) {   // milestone S.3b: the device's depth target (read as it is: no comparison)
        if (!mPortraitDepth) mPortraitDepth = vk::GetDevice().CreateDepthTarget(kPortraitSize, kPortraitSize, false);
        return;
    }
    if (!mPortraitFramebuffer) {
        glGenFramebuffers(1, &mPortraitFramebuffer);
        glGenTextures(1, &mPortraitDepth);   // a depth texture (the loader has no renderbuffer functions)
        glBindTexture(GL_TEXTURE_2D, mPortraitDepth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kPortraitSize, kPortraitSize, 0, GL_DEPTH_COMPONENT,
                     GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
}

namespace {
GLuint PictureTexture(std::map<int, GLuint>& textures, int key, int size) {
    GLuint& texture = textures[key];
    if (!texture && OnVulkan()) texture = vk::GetDevice().CreateColorTarget(size, size, VK_FORMAT_R8G8B8A8_UNORM);
    if (!texture) {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    return texture;
}
}  // namespace

// One picture: its colour and the shared depth cleared, drawn into until EndPicture.
void Renderer::BeginPicture(GLuint texture) {
    if (OnVulkan()) {
        vk::Device::TargetPass pass;
        pass.color[0] = texture;
        pass.depth = mPortraitDepth;
        pass.clearColor = pass.clearDepth = true;
        vk::GetDevice().BeginTargetPass(pass);
        return;
    }
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    const GLenum color = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &color);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::BeginPictures() {
    PreparePictureTarget();
    if (!OnVulkan()) {
        glBindFramebuffer(GL_FRAMEBUFFER, mPortraitFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, mPortraitDepth, 0);
        glViewport(0, 0, kPortraitSize, kPortraitSize);
    }
    gfx::EnableDepthTest(true);
    gfx::DepthMask(true);
    gfx::EnableBlend(false);
    if (!OnVulkan()) glDisable(GL_CULL_FACE);
    gfx::ActiveTexture(0);
}

void Renderer::EndPicture() {
    if (OnVulkan()) vk::GetDevice().EndTargetPass();
}

void Renderer::EndPictures() {
    if (!OnVulkan()) glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// Milestone G.5: the weapon shop's models, each framed by its bounds in its own picture, lit from above front.
void Renderer::RenderModelViews() {
    Lighting studio;
    studio.sunDirection = Normalize(Vec3(-0.3f, -0.6f, -0.75f));
    studio.sunColor = Vec3(0.85f, 0.83f, 0.78f);
    studio.ambient = Vec3(0.55f, 0.56f, 0.6f);
    studio.fogDensity = 0;
    BeginPictures();
    constexpr float kFov = 0.5f;
    for (const ModelViewDraw& v : modelViews) {
        if (!v.model) continue;
        const GLuint texture = PictureTexture(mModelViewTextures, v.key, kPortraitSize);
        BeginPicture(texture);
        const Vec3 lo(v.model->boundsMin[0], v.model->boundsMin[1], v.model->boundsMin[2]);
        const Vec3 hi(v.model->boundsMax[0], v.model->boundsMax[1], v.model->boundsMax[2]);
        const Vec3 centre = (lo + hi) * 0.5f;
        const float radius = std::max(0.01f, Length(hi - lo) * 0.5f);
        const float distance = radius / std::sin(kFov * 0.5f) * 1.02f;   // the whole model in any turn
        const Vec3 eye(0, 0, distance);
        const Mat4 viewProj = Mat4::Perspective(kFov, 1.f, distance * 0.05f, distance * 3.f) *
                              Mat4::LookAt(eye, Vec3(), Vec3(0, 1, 0));
        // tip: a rotation about X (the picture's horizontal axis); turn about the model's own up axis
        Mat4 tip = Mat4::Identity();
        const float c = std::cos(v.pitch), s = std::sin(v.pitch);
        tip.m[5] = c, tip.m[6] = s, tip.m[9] = -s, tip.m[10] = c;
        const Mat4 world = tip * Mat4::RotateY(v.yaw) * Mat4::Translate(Vec3() - centre);
        ApplyFrameUniforms(mWorldProgram, OnVulkan() ? VulkanDepth(viewProj) : viewProj, Mat4::Identity(), eye, studio, false, 0, 1.f);
        ApplyLights(mWorldProgram, false);
        mWorldProgram.Set("uExploredScale", 0.f, 0.f, 0.f, 0.f);
        mWorldProgram.Set("uModel", world);
        gfx::BindModel(*v.model);
        for (const GpuLayer& layer : v.model->layers) {
            if (IsHelperLayer(layer.name)) continue;
            for (const DrawBatch& batch : layer.batches) {
                gfx::BindTexture2D(batch.texture->id);
                mWorldProgram.Set("uColor", batch.color[0], batch.color[1], batch.color[2], 1.f);
                gfx::DrawBatch(batch);
                ++mDrawCalls;
            }
        }
        gfx::UnbindModel();
        EndPicture();
    }
    EndPictures();
}

void Renderer::RenderPortraits() {
    Lighting studio;
    studio.sunDirection = Normalize(Vec3(0.35f, -0.45f, 0.82f));   // onto his face (models face -Z), from above left
    studio.sunColor = Vec3(0.9f, 0.88f, 0.82f);
    studio.ambient = Vec3(0.62f, 0.64f, 0.7f);
    studio.fogDensity = 0;
    BeginPictures();
    std::vector<CharacterDraw> one(1);
    const float outsideShade = mOutsideShade;
    mOutsideShade = 1.f;   // portraits are never darkened
    for (const PortraitDraw& p : portraits) {
        const GLuint texture = PictureTexture(mPortraitTextures, p.key, kPortraitSize);
        BeginPicture(texture);
        const Mat4 viewProj = Mat4::Perspective(p.fovY, 1.f, 0.05f, 20.f) * Mat4::LookAt(p.eye, p.target, Vec3(0, 1, 0));
        ApplyFrameUniforms(mCharacterProgram, OnVulkan() ? VulkanDepth(viewProj) : viewProj, Mat4::Identity(), p.eye, studio, false, 0, 1.f);
        ApplyLights(mCharacterProgram, false);   // the portrait studio has only its own light
        mCharacterProgram.Set("uExploredScale", 0.f, 0.f, 0.f, 0.f);   // portraits stand at the origin: no fog of war
        one[0] = p.character;
        one[0].position = Vec3();
        one[0].yaw = 0;
        DrawCharacterList(mCharacterProgram, one, false);
        EndPicture();
    }
    mOutsideShade = outsideShade;
    EndPictures();
}

}  // namespace reborn

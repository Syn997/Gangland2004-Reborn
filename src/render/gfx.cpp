// SPDX-License-Identifier: GPL-3.0-or-later
// render/gfx.cpp - see gfx.h
#include "render/gfx.h"

#include "render/assets/model_cache.h"
#include "render/backend/gl/gl_api.h"
#include "render/backend/vk/vk_draw.h"
#include "render/gpu.h"

namespace reborn::gfx {

namespace {
bool Vulkan() {
    return gpu::ActiveApi() == gpu::Api::Vulkan;
}
}  // namespace

void ActiveTexture(int unit) {
    if (Vulkan()) vk::GetDraws().ActiveTexture(unit);
    else glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
}

void BindTexture2D(uint32_t texture) {
    if (Vulkan()) vk::GetDraws().BindTexture(texture);
    else glBindTexture(GL_TEXTURE_2D, texture);
}

void BindModel(const GpuModel& model) {
    if (Vulkan()) vk::GetDraws().BindModel(model.vbo, model.ibo);
    else glBindVertexArray(model.vao);
}

void UnbindModel() {
    if (Vulkan()) vk::GetDraws().BindModel(0, 0);
    else glBindVertexArray(0);
}

void DrawBatch(const reborn::DrawBatch& batch) {
    if (Vulkan()) vk::GetDraws().DrawIndexed(batch.indexCount, batch.firstIndex);
    else DrawBatchElements(batch);
}

void SetBlendFunc(bool additive, bool keepAlpha) {
    if (Vulkan()) {
        vk::GetDraws().SetBlendFunc(additive, keepAlpha);
        return;
    }
    const GLenum dst = additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;
    if (keepAlpha) glBlendFuncSeparate(GL_SRC_ALPHA, dst, GL_ZERO, GL_ONE);
    else glBlendFunc(GL_SRC_ALPHA, dst);
}

void EnableBlend(bool on) {
    if (Vulkan()) vk::GetDraws().EnableBlend(on);
    else if (on) glEnable(GL_BLEND);
    else glDisable(GL_BLEND);
}

void EnableDepthTest(bool on) {
    if (Vulkan()) vk::GetDraws().EnableDepthTest(on);
    else if (on) glEnable(GL_DEPTH_TEST);
    else glDisable(GL_DEPTH_TEST);
}

void DepthMask(bool write) {
    if (Vulkan()) vk::GetDraws().DepthMask(write);
    else glDepthMask(write ? GL_TRUE : GL_FALSE);
}

}  // namespace reborn::gfx

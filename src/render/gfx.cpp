// SPDX-License-Identifier: GPL-3.0-or-later
// render/gfx.cpp - see gfx.h
#include "render/gfx.h"

#include "render/assets/model_cache.h"
#include "render/backend/gl/gl_api.h"
#include "render/backend/vk/vk_device.h"
#include "render/backend/vk/vk_draw.h"
#include "render/gpu.h"
#include "render/scene/scene_types.h"

#include <algorithm>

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

void BindTextureCubeArray(uint32_t texture) {
    if (Vulkan()) vk::GetDraws().BindTexture(texture);   // the sampler's kind decides how it is read
    else glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, texture);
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

void BindTexelBuffer(uint32_t texture) {
    if (Vulkan()) vk::GetDraws().BindTexelBuffer(texture);
    else glBindTexture(GL_TEXTURE_BUFFER, texture);
}

void BindMorph(const MorphMesh& mesh, uint32_t bufferA, size_t offsetA, uint32_t bufferB, size_t offsetB) {
    if (Vulkan()) {
        vk::GetDraws().BindMorph(mesh.uvBuffer, mesh.indexBuffer, bufferA, offsetA, bufferB, offsetB);
        return;
    }
    // point attributes 0/1 at frame A and 3/4 at frame B inside the animation buffers
    glBindVertexArray(mesh.vao);
    const GLsizei stride = 6 * sizeof(float);
    const struct { GLuint location; GLuint buffer; size_t offset; } streams[] = {
        {0, bufferA, offsetA}, {1, bufferA, offsetA + 12}, {3, bufferB, offsetB}, {4, bufferB, offsetB + 12}};
    for (const auto& s : streams) {
        glBindBuffer(GL_ARRAY_BUFFER, s.buffer);
        glEnableVertexAttribArray(s.location);
        glVertexAttribPointer(s.location, 3, GL_FLOAT, GL_FALSE, stride, (const void*)(uintptr_t)s.offset);
    }
}

void UploadInstances(uint32_t glBuffer, size_t& glCapacity, const float* data, size_t bytes) {
    if (Vulkan()) {
        vk::GetDraws().UploadInstances(data, bytes);
        return;
    }
    glBindBuffer(GL_ARRAY_BUFFER, glBuffer);
    if (bytes > glCapacity) glCapacity = std::max(bytes, glCapacity * 2);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)glCapacity, nullptr, GL_STREAM_DRAW);   // a fresh buffer each pass
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, data);
}

void BindCrowd(const MorphMesh& mesh, uint32_t glBuffer, size_t firstByte, int stride) {
    if (Vulkan()) {
        vk::GetDraws().BindCrowd(mesh.uvBuffer, mesh.indexBuffer, firstByte);
        return;
    }
    glBindVertexArray(mesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, glBuffer);
    for (GLuint k = 0; k < (GLuint)stride / 16; ++k) {   // attributes 5 ... 10 (crowd_common.glsl)
        glEnableVertexAttribArray(5 + k);
        glVertexAttribPointer(5 + k, 4, GL_FLOAT, GL_FALSE, stride, (const void*)(uintptr_t)(firstByte + k * 4 * sizeof(float)));
        glVertexAttribDivisor(5 + k, 1);
    }
}

void DrawElements(uint32_t count, uint32_t first) {
    if (Vulkan()) vk::GetDraws().DrawIndexed(count, first);
    else glDrawElements(GL_TRIANGLES, (GLsizei)count, GL_UNSIGNED_INT, (const void*)(uintptr_t)(first * sizeof(uint32_t)));
}

void DrawElementsInstanced(uint32_t count, uint32_t first, uint32_t instances) {
    if (Vulkan()) vk::GetDraws().DrawIndexed(count, first, instances);
    else
        glDrawElementsInstanced(GL_TRIANGLES, (GLsizei)count, GL_UNSIGNED_INT,
                                (const void*)(uintptr_t)(first * sizeof(uint32_t)), (GLsizei)instances);
}

void DrawSpriteVertices(const std::vector<float>& vertices) {
    if (Vulkan()) {
        vk::GetDraws().DrawVertices(vk::VertexLayout::Sprite, vertices.data(), vertices.size() * sizeof(float),
                                    (uint32_t)(vertices.size() / 9));
        return;
    }
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vertices.size() * sizeof(float)), vertices.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(vertices.size() / 9));
}

void DrawGenerated(uint32_t vertexCount) {
    if (Vulkan()) vk::GetDraws().DrawGenerated(vertexCount);
    else glDrawArrays(GL_TRIANGLES, 0, (GLsizei)vertexCount);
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

void PolygonOffset(bool on, float factor, float units) {
    if (Vulkan()) {
        vk::GetDraws().PolygonOffset(on, factor, units);
        return;
    }
    if (on) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(factor, units);
    } else {
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
}

void DepthMask(bool write) {
    if (Vulkan()) vk::GetDraws().DepthMask(write);
    else glDepthMask(write ? GL_TRUE : GL_FALSE);
}

int Samples() {
    if (Vulkan()) return vk::GetDevice().Pass().samples;
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    return samples;
}

void AlphaToCoverage(bool on) {
    if (Vulkan()) vk::GetDraws().AlphaToCoverage(on);
    else if (on) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    else glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
}

void ColorMask1(bool write) {
    if (Vulkan()) vk::GetDraws().ColorMask1(write);
    else {
        const GLboolean w = write ? GL_TRUE : GL_FALSE;
        glColorMaski(1, w, w, w, w);
    }
}

}  // namespace reborn::gfx

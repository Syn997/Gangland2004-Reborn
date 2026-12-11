// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/gl/ui_batch_gl.cpp - render/ui_batch.h on OpenGL
#include "render/ui_batch.h"

#include "render/backend/gl/gl_api.h"
#include "render/backend/gl/shader.h"
#include "render/shaders/shader_sources.h"

namespace reborn {

struct UiBatch::Impl {
    ShaderProgram program;
    GLuint vao = 0, vbo = 0;
};

UiBatch::UiBatch() : mImpl(std::make_unique<Impl>()) {}

UiBatch::~UiBatch() {
    if (mImpl->vbo) glDeleteBuffers(1, &mImpl->vbo);
    if (mImpl->vao) glDeleteVertexArrays(1, &mImpl->vao);
}

bool UiBatch::Init() {
    if (!mImpl->program.Build("ui", shaders::kUiVertex, shaders::kUiFragment)) return false;
    glGenVertexArrays(1, &mImpl->vao);
    glBindVertexArray(mImpl->vao);
    glGenBuffers(1, &mImpl->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, mImpl->vbo);
    constexpr GLsizei stride = 9 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (const void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, (const void*)(4 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride, (const void*)(8 * sizeof(float)));
    glBindVertexArray(0);
    return true;
}

void UiBatch::Begin(int drawableWidth, int drawableHeight) {
    glViewport(0, 0, drawableWidth, drawableHeight);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    mImpl->program.Use();
    glUniform2f(mImpl->program.Location("uScreen"), (float)drawableWidth, (float)drawableHeight);
    mImpl->program.Set("uTexture", 0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(mImpl->vao);
    glBindBuffer(GL_ARRAY_BUFFER, mImpl->vbo);
}

void UiBatch::SetAdditive(bool additive) {
    glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
}

void UiBatch::Draw(gpu::Texture texture, const std::vector<float>& vertices) {
    if (vertices.empty()) return;
    glBindVertexArray(mImpl->vao);
    glBindBuffer(GL_ARRAY_BUFFER, mImpl->vbo);
    // a fresh store for every batch (the driver need not wait for the previous draw)
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vertices.size() * sizeof(float)), vertices.data(), GL_STREAM_DRAW);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(vertices.size() / 9));
}

void UiBatch::End() {
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

}  // namespace reborn

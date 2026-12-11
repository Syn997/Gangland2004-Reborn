// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/gl/ui_batch_gl.cpp - render/ui_batch.h on OpenGL
#include "render/backend/gpu_backends.h"

#include "render/backend/gl/gl_api.h"
#include "render/backend/gl/shader.h"
#include "render/shaders/shader_sources.h"

namespace reborn {

namespace {

class UiBatchGl final : public UiBatchBackend {
public:
    ~UiBatchGl() override {
        if (mVbo) glDeleteBuffers(1, &mVbo);
        if (mVao) glDeleteVertexArrays(1, &mVao);
    }

    bool Init() override {
        if (!mProgram.Build("ui", shaders::kUiVertex, shaders::kUiFragment)) return false;
        glGenVertexArrays(1, &mVao);
        glBindVertexArray(mVao);
        glGenBuffers(1, &mVbo);
        glBindBuffer(GL_ARRAY_BUFFER, mVbo);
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

    void Begin(int drawableWidth, int drawableHeight) override {
        glViewport(0, 0, drawableWidth, drawableHeight);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        mProgram.Use();
        glUniform2f(mProgram.Location("uScreen"), (float)drawableWidth, (float)drawableHeight);
        mProgram.Set("uTexture", 0);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(mVao);
        glBindBuffer(GL_ARRAY_BUFFER, mVbo);
    }

    void SetAdditive(bool additive) override {
        glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
    }

    void Draw(gpu::Texture texture, const std::vector<float>& vertices) override {
        if (vertices.empty()) return;
        glBindVertexArray(mVao);
        glBindBuffer(GL_ARRAY_BUFFER, mVbo);
        // a fresh store for every batch (the driver need not wait for the previous draw)
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vertices.size() * sizeof(float)), vertices.data(), GL_STREAM_DRAW);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(vertices.size() / 9));
    }

    void End() override {
        glBindVertexArray(0);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
    }

private:
    ShaderProgram mProgram;
    GLuint mVao = 0, mVbo = 0;
};

}  // namespace

std::unique_ptr<UiBatchBackend> MakeUiBatchGl() {
    return std::make_unique<UiBatchGl>();
}

}  // namespace reborn

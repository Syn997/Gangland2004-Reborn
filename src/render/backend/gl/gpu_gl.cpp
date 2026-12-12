// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/gl/gpu_gl.cpp - render/gpu.h on OpenGL
#include "render/backend/gpu_backends.h"

#include "render/backend/gl/gl_api.h"
#include "render/scene/scene_types.h"

#include <SDL.h>

#include <cstring>

namespace reborn::gpu_gl {

using gpu::PixelFormat;
using gpu::Texture;

namespace {

void Upload(PixelFormat format, int width, int height, const void* pixels) {
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (format == PixelFormat::R8)
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, pixels);
    else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
}

}  // namespace

Texture CreateTexture(PixelFormat format, int width, int height, const void* pixels) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    Upload(format, width, height, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

void UpdateTexture(Texture texture, PixelFormat format, int width, int height, const void* pixels) {
    glBindTexture(GL_TEXTURE_2D, texture);
    Upload(format, width, height, pixels);
}

void DeleteTexture(Texture texture) {
    if (!texture) return;
    GLuint name = texture;
    glDeleteTextures(1, &name);
}

void ClearFrame(int, int) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void WaitIdle() {
    glFinish();
}

void FinishUndrawnFrame() {}   // OpenGL uploads at once

void ReadFrame(int width, int height, std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> bottomUp((size_t)width * height * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());
    rgba.resize(bottomUp.size());
    const size_t row = (size_t)width * 4;
    for (int y = 0; y < height; ++y)   // OpenGL's rows start at the bottom
        std::memcpy(&rgba[(size_t)y * row], &bottomUp[(size_t)(height - 1 - y) * row], row);
}

std::string Describe() {
    const char* version = (const char*)glGetString(GL_VERSION);
    const char* renderer = (const char*)glGetString(GL_RENDERER);
    return std::string("OpenGL ") + (version ? version : "?") + " / " + (renderer ? renderer : "?");
}

void UploadMorphMesh(MorphMesh& mesh, const std::vector<float>& uvs, const std::vector<uint32_t>& indices) {
    GLuint vao = 0, uvBuffer = 0, indexBuffer = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &uvBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, uvBuffer);
    glBufferData(GL_ARRAY_BUFFER, uvs.size() * sizeof(float), uvs.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (const void*)0);
    glGenBuffers(1, &indexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
    mesh.vao = vao;
    mesh.uvBuffer = uvBuffer;
    mesh.indexBuffer = indexBuffer;
}

bool UploadMorphFrames(MorphMesh& mesh, const std::vector<float>& frames) {
    GLuint buffer = 0;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, frames.size() * sizeof(float), frames.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    mesh.frameBuffer = buffer;
    // the same floats as a texture buffer for instanced drawing, if the driver takes that many (OpenGL 3.3
    // only promises 65536 texels; desktop drivers take 2^27 and more)
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    if ((double)frames.size() > (double)maxTexels) return false;
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_BUFFER, texture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_R32F, buffer);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    mesh.frameTexture = texture;
    return true;
}

void ReleaseMorphMesh(MorphMesh& mesh) {
    GLuint name;
    if (mesh.frameTexture) glDeleteTextures(1, &(name = mesh.frameTexture));
    if (mesh.frameBuffer) glDeleteBuffers(1, &(name = mesh.frameBuffer));   // all animations share it
    if (mesh.uvBuffer) glDeleteBuffers(1, &(name = mesh.uvBuffer));
    if (mesh.indexBuffer) glDeleteBuffers(1, &(name = mesh.indexBuffer));
    if (mesh.vao) glDeleteVertexArrays(1, &(name = mesh.vao));
    mesh.frameTexture = mesh.frameBuffer = mesh.uvBuffer = mesh.indexBuffer = mesh.vao = 0;
}

void Present(SDL_Window* window) {
    SDL_GL_SwapWindow(window);
}

void DrawableSize(SDL_Window* window, int& width, int& height) {
    SDL_GL_GetDrawableSize(window, &width, &height);
}

bool SetSwapInterval(int interval) {
    return SDL_GL_SetSwapInterval(interval) == 0;
}

}  // namespace reborn::gpu_gl

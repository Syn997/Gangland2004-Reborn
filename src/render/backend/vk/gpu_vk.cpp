// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/gpu_vk.cpp - render/gpu.h on Vulkan (milestone S.3)
#include "render/backend/gpu_backends.h"

#include "render/backend/vk/vk_device.h"
#include "render/backend/vk/vk_draw.h"
#include "render/scene/scene_types.h"

#include <SDL.h>
#include <SDL_vulkan.h>

namespace reborn::gpu_vk {

namespace {
vk::TextureFormat Format(gpu::PixelFormat format) {
    return format == gpu::PixelFormat::R8 ? vk::TextureFormat::R8 : vk::TextureFormat::Rgba8;
}
}  // namespace

bool Init(SDL_Window* window) {
    return vk::GetDevice().Init(window);
}

void Shutdown() {
    vk::GetDraws().Release();
    vk::GetDevice().Shutdown();
}

gpu::Texture CreateTexture(gpu::PixelFormat format, int width, int height, const void* pixels) {
    return vk::GetDevice().CreateTexture(Format(format), width, height, pixels);
}

void UpdateTexture(gpu::Texture texture, gpu::PixelFormat format, int width, int height, const void* pixels) {
    vk::GetDevice().UpdateTexture(texture, Format(format), width, height, pixels);
}

void DeleteTexture(gpu::Texture texture) {
    if (texture) vk::GetDevice().DeleteTexture(texture);
}

void ClearFrame(int width, int height) {
    vk::GetDevice().BeginFrame(width, height);
}

void FinishUndrawnFrame() {
    vk::GetDevice().FinishUndrawnFrame();
}

void WaitIdle() {
    vk::GetDevice().Finish();   // this frame's commands so far too (they are submitted only when it is shown)
}

void ReadFrame(int width, int height, std::vector<uint8_t>& rgba) {
    vk::GetDevice().ReadFrame(width, height, rgba);
}

std::string Describe() {
    return vk::GetDevice().Describe();
}

void Present(SDL_Window* window) {
    vk::GetDevice().Present(window);
}

void DrawableSize(SDL_Window* window, int& width, int& height) {
    SDL_Vulkan_GetDrawableSize(window, &width, &height);
}

bool SetSwapInterval(int interval) {
    return vk::GetDevice().SetSwapInterval(interval);
}

// milestone S.3b: the people's meshes as device buffers (vao stays 0; vk::Draws binds the buffers itself)
void UploadMorphMesh(MorphMesh& mesh, const std::vector<float>& uvs, const std::vector<uint32_t>& indices) {
    vk::Device& device = vk::GetDevice();
    mesh.uvBuffer = device.CreateBuffer(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, uvs.data(), uvs.size() * sizeof(float));
    mesh.indexBuffer = device.CreateBuffer(VK_BUFFER_USAGE_INDEX_BUFFER_BIT, indices.data(), indices.size() * sizeof(uint32_t));
}

bool UploadMorphFrames(MorphMesh& mesh, const std::vector<float>& frames) {
    vk::Device& device = vk::GetDevice();
    // also a texel buffer of floats for the crowd when the card takes that many (as OpenGL's texture buffer)
    const bool texels = (double)frames.size() <= (double)device.MaxTexelBufferElements();
    VkBufferUsageFlags usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    if (texels) usage |= VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT;
    mesh.frameBuffer = device.CreateBuffer(usage, frames.data(), frames.size() * sizeof(float),
                                           texels ? VK_FORMAT_R32_SFLOAT : VK_FORMAT_UNDEFINED);
    if (!texels || !mesh.frameBuffer) return false;
    mesh.frameTexture = mesh.frameBuffer;   // the same buffer, read through its view
    return true;
}

void ReleaseMorphMesh(MorphMesh& mesh) {
    vk::Device& device = vk::GetDevice();
    for (uint32_t id : {mesh.frameBuffer, mesh.uvBuffer, mesh.indexBuffer})
        if (id) device.DeleteBuffer(id);
    mesh.frameTexture = mesh.frameBuffer = mesh.uvBuffer = mesh.indexBuffer = mesh.vao = 0;
}

}  // namespace reborn::gpu_vk

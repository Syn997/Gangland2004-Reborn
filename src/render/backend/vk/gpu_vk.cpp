// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/vk/gpu_vk.cpp - render/gpu.h on Vulkan (milestone S.3)
#include "render/backend/gpu_backends.h"

#include "render/backend/vk/vk_device.h"
#include "render/backend/vk/vk_draw.h"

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

void WaitIdle() {
    vk::GetDevice().WaitIdle();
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

// characters are drawn by the world renderer, which is OpenGL's still (milestone S.3b): nothing to keep here
void UploadMorphMesh(MorphMesh&, const std::vector<float>&, const std::vector<uint32_t>&) {}
bool UploadMorphFrames(MorphMesh&, const std::vector<float>&) {
    return false;
}
void ReleaseMorphMesh(MorphMesh&) {}

}  // namespace reborn::gpu_vk

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/gpu_backends.h - the two implementations behind render/gpu.h and render/ui_batch.h
// =====================================================================================================
//  render/gpu.cpp calls one or the other (gpu::ActiveApi()); nothing else includes this.
// =====================================================================================================
#pragma once

#include "render/gpu.h"

#include <memory>

namespace reborn {

/// The 2D layer's draws on one API (render/ui_batch.h).
class UiBatchBackend {
public:
    virtual ~UiBatchBackend() = default;
    virtual bool Init() = 0;
    virtual void Begin(int drawableWidth, int drawableHeight) = 0;
    virtual void SetAdditive(bool additive) = 0;
    virtual void Draw(gpu::Texture texture, const std::vector<float>& vertices) = 0;
    virtual void End() = 0;
};

std::unique_ptr<UiBatchBackend> MakeUiBatchGl();
std::unique_ptr<UiBatchBackend> MakeUiBatchVk();

#define REBORN_GPU_BACKEND_FUNCTIONS                                                                               \
    gpu::Texture CreateTexture(gpu::PixelFormat format, int width, int height, const void* pixels);              \
    void UpdateTexture(gpu::Texture texture, gpu::PixelFormat format, int width, int height, const void* pixels); \
    void DeleteTexture(gpu::Texture texture);                                                                    \
    void ClearFrame(int width, int height);                                                                       \
    void WaitIdle();                                                                                              \
    void FinishUndrawnFrame();                                                                                    \
    void ReadFrame(int width, int height, std::vector<uint8_t>& rgba);                                           \
    std::string Describe();                                                                                       \
    void Present(SDL_Window* window);                                                                             \
    void DrawableSize(SDL_Window* window, int& width, int& height);                                               \
    bool SetSwapInterval(int interval);                                                                           \
    void UploadMorphMesh(MorphMesh& mesh, const std::vector<float>& uvs, const std::vector<uint32_t>& indices);   \
    bool UploadMorphFrames(MorphMesh& mesh, const std::vector<float>& frames);                                    \
    void ReleaseMorphMesh(MorphMesh& mesh);

namespace gpu_gl {
REBORN_GPU_BACKEND_FUNCTIONS
}
namespace gpu_vk {
REBORN_GPU_BACKEND_FUNCTIONS
/// Starts the Vulkan device on the window (made with SDL_WINDOW_VULKAN). False: no usable Vulkan.
bool Init(SDL_Window* window);
void Shutdown();
}

#undef REBORN_GPU_BACKEND_FUNCTIONS

}  // namespace reborn

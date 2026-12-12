// SPDX-License-Identifier: GPL-3.0-or-later
// render/gpu.cpp - render/gpu.h and render/ui_batch.h: OpenGL or Vulkan
#include "render/gpu.h"

#include "render/backend/gpu_backends.h"
#include "render/ui_batch.h"

namespace reborn {

namespace gpu {

namespace {
Api gApi = Api::OpenGL;
}

Api ActiveApi() { return gApi; }
bool StartVulkan(SDL_Window* window) {
    if (!gpu_vk::Init(window)) return false;
    gApi = Api::Vulkan;
    return true;
}

#define REBORN_GPU_CALL(call) return gApi == Api::Vulkan ? gpu_vk::call : gpu_gl::call

Texture CreateTexture(PixelFormat format, int width, int height, const void* pixels) {
    REBORN_GPU_CALL(CreateTexture(format, width, height, pixels));
}
void UpdateTexture(Texture texture, PixelFormat format, int width, int height, const void* pixels) {
    REBORN_GPU_CALL(UpdateTexture(texture, format, width, height, pixels));
}
void DeleteTexture(Texture texture) { REBORN_GPU_CALL(DeleteTexture(texture)); }
void ClearFrame(int width, int height) { REBORN_GPU_CALL(ClearFrame(width, height)); }
void WaitIdle() { REBORN_GPU_CALL(WaitIdle()); }
void FinishUndrawnFrame() { REBORN_GPU_CALL(FinishUndrawnFrame()); }
void ReadFrame(int width, int height, std::vector<uint8_t>& rgba) { REBORN_GPU_CALL(ReadFrame(width, height, rgba)); }
std::string Describe() { REBORN_GPU_CALL(Describe()); }
void Present(SDL_Window* window) { REBORN_GPU_CALL(Present(window)); }
void DrawableSize(SDL_Window* window, int& width, int& height) { REBORN_GPU_CALL(DrawableSize(window, width, height)); }
bool SetSwapInterval(int interval) { REBORN_GPU_CALL(SetSwapInterval(interval)); }
void UploadMorphMesh(MorphMesh& mesh, const std::vector<float>& uvs, const std::vector<uint32_t>& indices) {
    REBORN_GPU_CALL(UploadMorphMesh(mesh, uvs, indices));
}
bool UploadMorphFrames(MorphMesh& mesh, const std::vector<float>& frames) { REBORN_GPU_CALL(UploadMorphFrames(mesh, frames)); }
void ReleaseMorphMesh(MorphMesh& mesh) { REBORN_GPU_CALL(ReleaseMorphMesh(mesh)); }
void Shutdown() {
    if (gApi == Api::Vulkan) gpu_vk::Shutdown();
    gApi = Api::OpenGL;   // (a window made for OpenGL may follow: the fallback when the renderer fails on Vulkan)
}

#undef REBORN_GPU_CALL

}  // namespace gpu

// ---- the 2D layer

struct UiBatch::Impl {
    std::unique_ptr<UiBatchBackend> backend;
};

UiBatch::UiBatch() : mImpl(std::make_unique<Impl>()) {}
UiBatch::~UiBatch() = default;

bool UiBatch::Init() {
    mImpl->backend = gpu::ActiveApi() == gpu::Api::Vulkan ? MakeUiBatchVk() : MakeUiBatchGl();
    return mImpl->backend && mImpl->backend->Init();
}
void UiBatch::Begin(int drawableWidth, int drawableHeight) { mImpl->backend->Begin(drawableWidth, drawableHeight); }
void UiBatch::SetAdditive(bool additive) { mImpl->backend->SetAdditive(additive); }
void UiBatch::Draw(gpu::Texture texture, const std::vector<float>& vertices) { mImpl->backend->Draw(texture, vertices); }
void UiBatch::End() { mImpl->backend->End(); }

}  // namespace reborn

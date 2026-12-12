// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/gpu.h - what the rest of the engine may ask of the graphics card
// =====================================================================================================
//  The game, the interface and the app never call the graphics API themselves: they go through these
//  functions (and the Renderer, the UiBatch). OpenGL (render/backend/gl/gpu_gl.cpp) or, with --renderer vulkan,
//  Vulkan (render/backend/vk/gpu_vk.cpp, milestone S.3: so far the 2D layer; the world still needs OpenGL).
//
//      gpu::Texture t = gpu::CreateTexture(gpu::PixelFormat::Rgba8, w, h, pixels);
//      ui.Quad(t, ...);
//      gpu::DeleteTexture(t);
// =====================================================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;

namespace reborn {

struct MorphMesh;

namespace gpu {

enum class Api { OpenGL, Vulkan };
/// OpenGL unless the app started Vulkan (StartVulkan, once, before anything else of this list).
Api ActiveApi();
/// Vulkan on a window made with SDL_WINDOW_VULKAN; false (and OpenGL stays) when this PC cannot.
bool StartVulkan(SDL_Window* window);

/// A texture as the engine passes it around; 0 = none.
using Texture = uint32_t;

enum class PixelFormat { Rgba8, R8 };

/// A 2D texture, filtered linearly, clamped at its edges, without mipmaps (pictures, fonts, the minimap).
Texture CreateTexture(PixelFormat format, int width, int height, const void* pixels);
/// New pixels for a texture from CreateTexture (any size).
void UpdateTexture(Texture texture, PixelFormat format, int width, int height, const void* pixels);
void DeleteTexture(Texture texture);

/// The frame starts black (colour and depth), width x height pixels (the window's).
void ClearFrame(int width, int height);
/// Waits until the card has finished everything asked of it (timing).
void WaitIdle();
/// A frame that was simulated but not drawn (test runs): what it uploaded goes to the card and its memory is
/// freed in time (Vulkan keeps upload memory until its frame slot comes round; without this it piled up).
void FinishUndrawnFrame();
/// The frame as it is now: width x height RGBA, rows from the top.
void ReadFrame(int width, int height, std::vector<uint8_t>& rgba);
/// "<API version> / <card>", for the log.
std::string Describe();
/// Shows the frame (OpenGL: swaps the window's buffers).
void Present(SDL_Window* window);
/// The window's size in pixels.
void DrawableSize(SDL_Window* window, int& width, int& height);
/// 0 off, 1 vsync, -1 adaptive; false when the driver cannot.
bool SetSwapInterval(int interval);
/// Frees the Vulkan device (after every texture); nothing on OpenGL.
void Shutdown();

/// Character meshes (game/characters/character_library): the texture coordinates and triangles, then every key
/// frame of every animation (frames x vertices x {position, normal}); ReleaseMorphMesh frees what both made.
void UploadMorphMesh(MorphMesh& mesh, const std::vector<float>& uvs, const std::vector<uint32_t>& indices);
/// False when the driver cannot see that many floats as one texture buffer (then each man is drawn on his own).
bool UploadMorphFrames(MorphMesh& mesh, const std::vector<float>& frames);
void ReleaseMorphMesh(MorphMesh& mesh);

}  // namespace gpu
}  // namespace reborn

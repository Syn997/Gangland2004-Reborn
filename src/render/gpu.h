// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/gpu.h - what the rest of the engine may ask of the graphics card
// =====================================================================================================
//  The game, the interface and the app never call the graphics API themselves: they go through these
//  functions (and the Renderer, the UiBatch). Today they are OpenGL (render/backend/gl/gpu_gl.cpp); a later
//  backend (Vulkan) implements the same list.
//
//      gpu::Texture t = gpu::CreateTexture(gpu::PixelFormat::Rgba8, w, h, pixels);
//      ui.Quad(t, ...);
//      gpu::DeleteTexture(t);
// =====================================================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

struct MorphMesh;

namespace gpu {

/// A texture as the engine passes it around; 0 = none.
using Texture = uint32_t;

enum class PixelFormat { Rgba8, R8 };

/// A 2D texture, filtered linearly, clamped at its edges, without mipmaps (pictures, fonts, the minimap).
Texture CreateTexture(PixelFormat format, int width, int height, const void* pixels);
/// New pixels for a texture from CreateTexture (any size).
void UpdateTexture(Texture texture, PixelFormat format, int width, int height, const void* pixels);
void DeleteTexture(Texture texture);

/// The frame starts black (colour and depth).
void ClearFrame();
/// Waits until the card has finished everything asked of it (timing).
void WaitIdle();
/// The frame as it is now: width x height RGBA, rows from the top.
void ReadFrame(int width, int height, std::vector<uint8_t>& rgba);
/// "<API version> / <card>", for the log.
std::string Describe();

/// Character meshes (game/characters/character_library): the texture coordinates and triangles, then every key
/// frame of every animation (frames x vertices x {position, normal}); ReleaseMorphMesh frees what both made.
void UploadMorphMesh(MorphMesh& mesh, const std::vector<float>& uvs, const std::vector<uint32_t>& indices);
/// False when the driver cannot see that many floats as one texture buffer (then each man is drawn on his own).
bool UploadMorphFrames(MorphMesh& mesh, const std::vector<float>& frames);
void ReleaseMorphMesh(MorphMesh& mesh);

}  // namespace gpu
}  // namespace reborn

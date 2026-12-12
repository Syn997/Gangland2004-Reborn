// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/gfx.h - The draws of the renderer's passes, on OpenGL or Vulkan (milestone S.3b)
// =====================================================================================================
//  The passes keep OpenGL's way of drawing - a texture unit is made active, a texture bound to it, a model
//  bound, its batches drawn with the program in use - and call these instead of OpenGL:
//
//      gfx::BindModel(*item.model);
//      gfx::BindTexture2D(batch.texture->id);   // on the active unit (gfx::ActiveTexture)
//      gfx::DrawBatch(batch);
//
//  OpenGL: each is the one call it replaces (glActiveTexture, glBindTexture, glBindVertexArray, glDrawElements),
//  so OpenGL draws exactly as before. Vulkan: render/backend/vk/vk_draw.h remembers the bindings and the state;
//  a draw takes the program in use (ShaderProgram::Use), its uniforms, the textures on the units its samplers
//  read, and makes or reuses the pipeline and the descriptor set.
// =====================================================================================================
#pragma once

#include <cstdint>
#include <vector>

namespace reborn {

struct GpuModel;
struct DrawBatch;
struct MorphMesh;

namespace gfx {

void ActiveTexture(int unit);
void BindTexture2D(uint32_t texture);
/// A cube map array on the active unit (the lamps' shadows; Vulkan: a depth cube array of the device).
void BindTextureCubeArray(uint32_t texture);
void BindModel(const GpuModel& model);
void UnbindModel();
void DrawBatch(const reborn::DrawBatch& batch);

// ---- the people
/// A buffer read as a samplerBuffer on the active unit (MorphMesh::frameTexture; 0 = none).
void BindTexelBuffer(uint32_t texture);
/// A man on his own: the mesh's texture coordinates, key frame A at byte offsetA of bufferA and key frame B at
/// offsetB of bufferB (MorphAnimation::frameBuffer; 6 floats a vertex).
void BindMorph(const MorphMesh& mesh, uint32_t bufferA, size_t offsetA, uint32_t bufferB, size_t offsetB);
/// The crowd's instances for this pass (OpenGL: into `glBuffer`, grown to `glCapacity` bytes as needed).
void UploadInstances(uint32_t glBuffer, size_t& glCapacity, const float* data, size_t bytes);
/// The crowd's mesh with its instances from byte firstByte of the upload (`stride` bytes each).
void BindCrowd(const MorphMesh& mesh, uint32_t glBuffer, size_t firstByte, int stride);
/// `count` indices from `first` of the bound mesh; instanced: `instances` times.
void DrawElements(uint32_t count, uint32_t first);
void DrawElementsInstanced(uint32_t count, uint32_t first, uint32_t instances);

// ---- vertices made each frame
/// Sprites' triangles, 9 floats a vertex (position, uv, colour; OpenGL: into the bound VAO's array buffer).
void DrawSpriteVertices(const std::vector<float>& vertices);
/// Triangles the vertex shader makes from gl_VertexID (rain, full-screen passes).
void DrawGenerated(uint32_t vertexCount);

/// Blending of see-through (alpha) or additive surfaces: source alpha, one minus it or one; `keepAlpha` leaves
/// the target's alpha alone (the modern look keeps its reflections there).
void SetBlendFunc(bool additive, bool keepAlpha);
void EnableBlend(bool on);
void EnableDepthTest(bool on);
void DepthMask(bool write);
/// The samples of what is drawn into (1 = none).
int Samples();
/// Cut-outs' alpha as the samples they cover (multisampled targets).
void AlphaToCoverage(bool on);
/// Writes to the second colour target (the velocity) on or off.
void ColorMask1(bool write);
/// Pushes depth away by factor x the slope + units x the depth's resolution (glPolygonOffset) while on.
void PolygonOffset(bool on, float factor, float units);

}  // namespace gfx
}  // namespace reborn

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

namespace reborn {

struct GpuModel;
struct DrawBatch;

namespace gfx {

void ActiveTexture(int unit);
void BindTexture2D(uint32_t texture);
void BindModel(const GpuModel& model);
void UnbindModel();
void DrawBatch(const reborn::DrawBatch& batch);

/// Blending of see-through (alpha) or additive surfaces: source alpha, one minus it or one; `keepAlpha` leaves
/// the target's alpha alone (the modern look keeps its reflections there).
void SetBlendFunc(bool additive, bool keepAlpha);
void EnableBlend(bool on);
void EnableDepthTest(bool on);
void DepthMask(bool write);

}  // namespace gfx
}  // namespace reborn

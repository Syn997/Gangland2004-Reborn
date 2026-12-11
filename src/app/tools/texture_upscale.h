// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  app/tools/texture_upscale.h - the HD texture tool (milestone M.1): --upscale-textures
// =====================================================================================================
//  Reads every texture of the player's copy, has Real-ESRGAN (realesrgan-ncnn-vulkan, the player's own download,
//  run on their graphics card) upscale it 4x and writes the HD texture pack (render/assets/texture_pack.h). Started by
//  UpscaleTextures.bat, which fetches Real-ESRGAN first. It can be stopped and started again: textures already in the
//  pack are skipped. Nothing it makes leaves the player's PC.
//
//  Per texture: level 0 decoded; wrapped around by an eighth of its size on every side (so the upscaler sees the
//  pattern continue and tiling textures stay seamless), upscaled 4x, cut back; the alpha is scaled up smoothly by
//  Reborn (Real-ESRGAN sees colour only); at most 2048 pixels a side (larger sources keep the original); DXT1 without
//  alpha, DXT5 with, the mip chain made as for the game's own (cut-outs keep their coverage).
// =====================================================================================================
#pragma once

#include "app/command_line.h"

namespace reborn {

/// Returns the process exit code (0: done, 1: no upscaler / nothing written, 2: stopped by an error).
int UpscaleTextures(const AppOptions& options);

}  // namespace reborn

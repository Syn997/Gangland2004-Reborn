// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/ui_batch.h - the 2D layer's draws: textured, coloured triangles in window pixels
// =====================================================================================================
//  ui/ui.cpp collects its quads and hands them over in batches that share a texture:
//
//      batch.Begin(drawableWidth, drawableHeight);
//      batch.Draw(texture, vertices);        // 9 floats a vertex: x, y (pixels, from the top left), u, v,
//      batch.SetAdditive(true); ...           //   r, g, b, a, coverage (1: an R8 font atlas, red is the alpha)
//      batch.End();
//
//  Implemented by the backends (render/backend/gl/ui_batch_gl.cpp, render/backend/vk/ui_batch_vk.cpp, chosen in
//  render/gpu.cpp); shaders render/shaders/ui/.
// =====================================================================================================
#pragma once

#include "render/gpu.h"

#include <memory>
#include <vector>

namespace reborn {

class UiBatch {
public:
    UiBatch();
    ~UiBatch();
    UiBatch(const UiBatch&) = delete;
    UiBatch& operator=(const UiBatch&) = delete;

    bool Init();
    void Begin(int drawableWidth, int drawableHeight);
    void SetAdditive(bool additive);
    void Draw(gpu::Texture texture, const std::vector<float>& vertices);
    void End();

private:
    struct Impl;
    std::unique_ptr<Impl> mImpl;
};

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/view_helpers.h - Converting between the 3D world, the window and the 1024 x 768 UI canvas
// =====================================================================================================
//  Three coordinate systems meet in a game mode:
//      window      SDL mouse events, in window points (top left = 0,0)
//      canvas      the UI's virtual 1024 x 768 (see ui/ui.h)
//      world       metres, Y up
// =====================================================================================================
#pragma once

#include "app/game_mode.h"
#include "core/math_types.h"

namespace reborn {

/// World point -> canvas position. False if the point is behind the camera.
bool ProjectToCanvas(const GameContext& ctx, const Vec3& world, float& canvasX, float& canvasY);

/// Window point -> the view ray through it (from the eye).
void PickRay(const GameContext& ctx, int windowX, int windowY, Vec3& origin, Vec3& direction);
/// Milestone P.2: window point -> the building the view ray hits first as the buildings are drawn (-1: none).
int PickBuilding(const GameContext& ctx, int windowX, int windowY);

/// Window point -> where the view ray through it hits the ground plane (y = 0).
bool PickGround(const GameContext& ctx, int windowX, int windowY, Vec3& ground);

/// Window point -> canvas position.
void WindowToCanvas(const GameContext& ctx, int windowX, int windowY, float& canvasX, float& canvasY);

/// Canvas position -> window point.
void CanvasToWindow(const GameContext& ctx, float canvasX, float canvasY, float& windowX, float& windowY);

}  // namespace reborn

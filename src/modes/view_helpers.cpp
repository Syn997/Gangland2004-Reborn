// SPDX-License-Identifier: GPL-3.0-or-later
// modes/view_helpers.cpp - see view_helpers.h
#include "modes/view_helpers.h"

#include "game/city/building_visibility.h"
#include "render/gpu.h"
#include "render/scene/camera.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>

namespace reborn {

namespace {

/// Window points and drawable pixels differ on high-DPI screens.
void PixelScale(SDL_Window* window, float& sx, float& sy, int& drawableW, int& drawableH) {
    int windowW, windowH;
    SDL_GetWindowSize(window, &windowW, &windowH);
    gpu::DrawableSize(window, drawableW, drawableH);
    sx = (float)drawableW / std::max(1, windowW);
    sy = (float)drawableH / std::max(1, windowH);
}

}  // namespace

bool ProjectToCanvas(const GameContext& ctx, const Vec3& p, float& canvasX, float& canvasY) {
    int w, h;
    gpu::DrawableSize(ctx.window, w, h);
    const Mat4 vp = ctx.camera.Projection((float)w / std::max(1, h)) * ctx.camera.View();
    const float clipX = vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12];
    const float clipY = vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13];
    const float clipW = vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
    if (clipW <= 0.01f) return false;
    const float pixelX = (clipX / clipW * 0.5f + 0.5f) * w;
    const float pixelY = (1 - (clipY / clipW * 0.5f + 0.5f)) * h;
    canvasX = ctx.ui.ToCanvasX(pixelX);
    canvasY = ctx.ui.ToCanvasY(pixelY);
    return true;
}

void PickRay(const GameContext& ctx, int windowX, int windowY, Vec3& origin, Vec3& direction) {
    float sx, sy;
    int w, h;
    PixelScale(ctx.window, sx, sy, w, h);
    const float px = windowX * sx, py = windowY * sy;
    const RtsCamera& cam = ctx.camera;
    origin = cam.Eye();
    const Vec3 forward = Normalize(cam.target - origin);
    const Vec3 right = Normalize(Cross(forward, {0, 1, 0}));
    const Vec3 up = Cross(right, forward);
    const float tanHalfFov = std::tan(cam.ViewFov() * 0.5f), aspect = (float)w / std::max(1, h);
    const float ndcX = px / w * 2 - 1, ndcY = 1 - py / h * 2;
    direction = Normalize(forward + right * (ndcX * tanHalfFov * aspect) + up * (ndcY * tanHalfFov));
}

int PickBuilding(const GameContext& ctx, int windowX, int windowY) {
    if (!ctx.buildings) return -1;
    Vec3 origin, direction;
    PickRay(ctx, windowX, windowY, origin, direction);
    return ctx.buildings->Pick(origin, direction);
}

bool PickGround(const GameContext& ctx, int windowX, int windowY, Vec3& ground) {
    float sx, sy;
    int w, h;
    PixelScale(ctx.window, sx, sy, w, h);
    const float px = windowX * sx, py = windowY * sy;

    // view ray from the camera basis
    const RtsCamera& cam = ctx.camera;
    const Vec3 eye = cam.Eye();
    const Vec3 forward = Normalize(cam.target - eye);
    const Vec3 right = Normalize(Cross(forward, {0, 1, 0}));
    const Vec3 up = Cross(right, forward);
    const float tanHalfFov = std::tan(cam.ViewFov() * 0.5f), aspect = (float)w / std::max(1, h);
    const float ndcX = px / w * 2 - 1, ndcY = 1 - py / h * 2;
    const Vec3 dir = Normalize(forward + right * (ndcX * tanHalfFov * aspect) + up * (ndcY * tanHalfFov));
    if (std::fabs(dir.y) < 1e-4f) return false;
    const float t = -eye.y / dir.y;
    if (t <= 0) return false;
    ground = eye + dir * t;
    return true;
}

void WindowToCanvas(const GameContext& ctx, int windowX, int windowY, float& canvasX, float& canvasY) {
    float sx, sy;
    int w, h;
    PixelScale(ctx.window, sx, sy, w, h);
    canvasX = ctx.ui.ToCanvasX(windowX * sx);
    canvasY = ctx.ui.ToCanvasY(windowY * sy);
}

void CanvasToWindow(const GameContext& ctx, float canvasX, float canvasY, float& windowX, float& windowY) {
    float sx, sy;
    int w, h;
    PixelScale(ctx.window, sx, sy, w, h);
    windowX = ctx.ui.ToPixelX(canvasX) / sx;
    windowY = ctx.ui.ToPixelY(canvasY) / sy;
}

}  // namespace reborn

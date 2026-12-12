// SPDX-License-Identifier: GPL-3.0-or-later
// render/passes/effects.cpp - sprites, rain and the snow's tracks (members of Renderer, see renderer.h)
#include "render/renderer_internal.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"
#include "render/shaders/shader_sources.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

using namespace renderer_detail;

// ---------------------------------------------------------------------------------------- sprites

void Renderer::DrawSprites(const Mat4& viewProj, const Vec3& eye) {
    if (sprites.empty()) return;
    if (!mSpriteVao && !OnVulkan()) {
        glGenVertexArrays(1, &mSpriteVao);
        glGenBuffers(1, &mSpriteBuffer);
        glBindVertexArray(mSpriteVao);
        glBindBuffer(GL_ARRAY_BUFFER, mSpriteBuffer);
        constexpr GLsizei stride = 9 * sizeof(float);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, (void*)(5 * sizeof(float)));
    }
    mSpriteProgram.Use();
    mSpriteProgram.Set("uViewProj", viewProj);
    mSpriteProgram.Set("uTexture", 0);
    mSpriteProgram.Set("uLinear", mModernThisFrame ? 1.f : 0.f);   // milestone M.2: linear light
    if (!OnVulkan()) {
        glBindVertexArray(mSpriteVao);
        glBindBuffer(GL_ARRAY_BUFFER, mSpriteBuffer);
    }
    gfx::ActiveTexture(0);
    // milestone G.9: the blended ones (smoke) first, farthest first, lit by the day; then the additive ones. One draw
    // per run of the same texture.
    std::vector<const SpriteDraw*> order;
    order.reserve(sprites.size());
    for (const SpriteDraw& s : sprites)
        if (s.blended) order.push_back(&s);
    std::sort(order.begin(), order.end(), [&](const SpriteDraw* a, const SpriteDraw* b) {
        const Vec3 da = (a->from + a->to) * 0.5f - eye, db = (b->from + b->to) * 0.5f - eye;
        return Dot(da, da) > Dot(db, db);
    });
    const size_t blendedCount = order.size();
    for (const SpriteDraw& s : sprites)
        if (!s.blended) order.push_back(&s);
    std::vector<float> v;
    auto flush = [&](const std::string& texture) {
        if (v.empty()) return;
        const Texture* t = mTextures->Get(texture);
        gfx::BindTexture2D(t ? t->id : 0);
        gfx::DrawSpriteVertices(v);
        ++mDrawCalls;
        v.clear();
    };
    std::string current;
    if (blendedCount > 0) SetBlendState(BlendMode::Alpha);
    for (size_t index = 0; index < order.size(); ++index) {
        const SpriteDraw& s = *order[index];
        if (index == blendedCount && blendedCount > 0) {   // from here on additive
            flush(current);
            current.clear();
            SetBlendState(BlendMode::Additive);
        }
        if (index == blendedCount && mModernThisFrame) mSpriteProgram.Set("uLinear", 2.f);   // flashes and sparks glow
        if (s.texture != current) {
            flush(current);
            current = s.texture;
        }
        const Vec3 color = s.blended ? Vec3(s.color.x * mSpriteLight.x, s.color.y * mSpriteLight.y, s.color.z * mSpriteLight.z)
                                     : s.color;
        Vec3 axis = s.to - s.from;
        Vec3 side;
        const Vec3 mid = (s.from + s.to) * 0.5f;
        Vec3 view = eye - mid;
        if (Length(axis) < 1e-4f) {   // a square facing the camera
            const Vec3 forward = Normalize(view);
            side = Normalize(Cross(forward, std::fabs(forward.y) > 0.95f ? Vec3(1, 0, 0) : Vec3(0, 1, 0))) * (s.width * 0.5f);
            axis = Normalize(Cross(side, forward)) * (s.width * 0.5f);
        } else {                      // a beam turned towards the camera
            side = Normalize(Cross(axis, view)) * (s.width * 0.5f);
            axis = axis * 0.5f;
        }
        const Vec3 c[4] = {mid - axis - side, mid - axis + side, mid + axis + side, mid + axis - side};
        const float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        for (int i : {0, 1, 2, 0, 2, 3}) {
            v.insert(v.end(), {c[i].x, c[i].y, c[i].z, uv[i][0], uv[i][1], color.x, color.y, color.z, s.alpha});
        }
    }
    flush(current);
    sprites.clear();
}

// ---------------------------------------------------------------------------------------- rain (milestone G.10)

void Renderer::RenderRainMap() {
    mRainMapValid = true;
    if (mSceneLo.x > mSceneHi.x) return;
    if (OnVulkan() && !mRainMapTexture) {   // milestone S.3b: a depth target read as heights
        mRainMapTexture = vk::GetDevice().CreateDepthTarget(kRainMapSize, kRainMapSize, false);
        if (!mRainMapTexture) {
            LogWarn("rain map: not available; rain falls everywhere");
            return;
        }
    }
    if (!OnVulkan() && !mRainMapFramebuffer) {
        glGenTextures(1, &mRainMapTexture);
        glBindTexture(GL_TEXTURE_2D, mRainMapTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kRainMapSize, kRainMapSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);   // read as heights, not compared
        glGenFramebuffers(1, &mRainMapFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, mRainMapFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, mRainMapTexture, 0);
        const GLenum noColor = GL_NONE;
        glDrawBuffers(1, &noColor);
        const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        if (!complete) {
            LogWarn("rain map framebuffer incomplete; rain falls everywhere");
            glDeleteFramebuffers(1, &mRainMapFramebuffer);
            glDeleteTextures(1, &mRainMapTexture);
            mRainMapFramebuffer = mRainMapTexture = 0;
            return;
        }
    }
    // straight down: x across, z up the picture, height into the depth (the highest surface is the nearest)
    const float cx = (mSceneLo.x + mSceneHi.x) * 0.5f, cz = (mSceneLo.z + mSceneHi.z) * 0.5f;
    const float hx = std::max(1.f, (mSceneHi.x - mSceneLo.x) * 0.5f), hz = std::max(1.f, (mSceneHi.z - mSceneLo.z) * 0.5f);
    mRainTop = mSceneHi.y + 1.f;
    mRainRange = std::max(1.f, mRainTop - mSceneLo.y + 1.f);
    Mat4 viewProj = Mat4::Identity();
    float* m = viewProj.m;   // column-major
    m[0] = 1.f / hx;
    m[12] = -cx / hx;
    m[5] = 0.f;
    m[9] = 1.f / hz;
    m[13] = -cz / hz;
    m[6] = -2.f / mRainRange;
    m[10] = 0.f;
    m[14] = 2.f * mRainTop / mRainRange - 1.f;
    mRainArea[0] = cx;
    mRainArea[1] = cz;
    mRainArea[2] = 1.f / hx;
    mRainArea[3] = 1.f / hz;

    if (OnVulkan()) {
        vk::GetDevice().BeginDepthPass(mRainMapTexture);
        gfx::EnableDepthTest(true);
        gfx::DepthMask(true);
        gfx::EnableBlend(false);
        gfx::ActiveTexture(0);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, mRainMapFramebuffer);
        glViewport(0, 0, kRainMapSize, kRainMapSize);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDisable(GL_CULL_FACE);
        glClear(GL_DEPTH_BUFFER_BIT);
        glActiveTexture(GL_TEXTURE0);
    }
    // every building closed, as the roofs really are (a cut-away is only how it is shown)
    std::vector<BuildingView> views;
    views.swap(mBuildingViews);
    const bool openAll = mOpenAll, cull = mCull;
    mOpenAll = false;
    mCull = false;
    mShadowProgram.Use();
    mShadowProgram.Set("uViewProj", OnVulkan() ? VulkanDepth(viewProj) : viewProj);
    mShadowProgram.Set("uTexture", 0);
    const size_t calls = mDrawCalls;
    DrawStaticItems(mShadowProgram, BlendMode::Opaque, false, true);
    LogInfo("rain map: %.0f x %.0f m, heights %.1f .. %.1f m, %zu draws", hx * 2, hz * 2, mSceneLo.y, mSceneHi.y,
            mDrawCalls - calls);
    mDrawCalls = calls;
    mBuildingViews.swap(views);
    mOpenAll = openAll;
    mCull = cull;
    if (OnVulkan()) vk::GetDevice().EndDepthPass();
    else glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::DrawRain(const Mat4& viewProj, const RtsCamera& camera, const Lighting& light, float time) {
    if (!mRainReady || (light.rain <= 0.01f && light.snow <= 0.01f)) return;
    const float half = std::clamp(camera.EyeDistance() * 0.6f, 20.f, 60.f);
    const float area = (half / 40.f) * (half / 40.f);
    const int streaks = std::min(24000, (int)(light.rain * 14000.f * area));
    const int splashes = std::min(5000, (int)(light.rain * 2600.f * area));
    mRainProgram.Use();
    mRainProgram.Set("uViewProj", viewProj);
    mRainProgram.Set("uLinear", mModernThisFrame ? kLightScale * 0.5f : 0.f);
    mRainProgram.Set("uEye", camera.Eye());
    mRainProgram.Set("uCentre", camera.target);
    mRainProgram.Set("uBox", half, 30.f, 9.f, 0.9f);
    mRainProgram.Set("uWind", light.wind);
    mRainProgram.Set("uTime", time);
    mRainProgram.Set("uRainMap", 4);
    mRainProgram.Set("uRainArea", mRainArea[0], mRainArea[1], mRainMapOn ? mRainArea[2] : 0.f, mRainMapOn ? mRainArea[3] : 0.f);
    mRainProgram.Set("uRainState", mRainTop, mRainRange, light.wetness, light.rain);
    mRainProgram.Set("uExplored", 2);
    mRainProgram.Set("uExploredScale", mExplorationOn ? mExploredScaleX : 0.f, mExplorationOn ? mExploredScaleZ : 0.f, 0.f, 0.f);
    // the drops take the light of the day (and a little of the lamps' glow at night)
    const Vec3 c = mSpriteLight * 0.85f + Vec3(0.08f, 0.08f, 0.1f);
    if (!OnVulkan()) glBindVertexArray(mRainVao);
    SetBlendState(BlendMode::Alpha);
    if (light.snow > 0.01f) {   // milestone G.11: flakes, slow and swaying
        const int flakes = std::min(20000, (int)(light.snow * 11000.f * area));
        const Vec3 white = mSpriteLight * 1.05f + Vec3(0.12f, 0.12f, 0.13f);
        mRainProgram.Set("uBox", half, 25.f, 1.1f, 0.07f);
        mRainProgram.Set("uMode", 2);
        mRainProgram.Set("uColor", white.x, white.y, white.z, 0.8f);
        gfx::DrawGenerated((uint32_t)flakes * 6);
        ++mDrawCalls;
    }
    if (light.rain <= 0.01f) {
        gfx::UnbindModel();
        return;
    }
    mRainProgram.Set("uBox", half, 30.f, 9.f, 0.9f);
    mRainProgram.Set("uMode", 0);
    mRainProgram.Set("uColor", c.x, c.y, c.z, 0.28f + 0.14f * light.rain);
    gfx::DrawGenerated((uint32_t)streaks * 6);
    mRainProgram.Set("uMode", 1);
    mRainProgram.Set("uColor", c.x, c.y, c.z, 0.35f);
    gfx::DrawGenerated((uint32_t)splashes * 6);
    mDrawCalls += 2;
    gfx::UnbindModel();
}

// ---------------------------------------------------------------------------------------- snow tracks

bool Renderer::TrailTexel(const Vec3& p, float& u, float& v) const {
    if (!mTrailsWanted || mRainArea[2] <= 0) return false;
    u = ((p.x - mRainArea[0]) * mRainArea[2] * 0.5f + 0.5f) * kTrailSize;
    v = ((p.z - mRainArea[1]) * mRainArea[3] * 0.5f + 0.5f) * kTrailSize;
    return u >= 0 && v >= 0 && u < kTrailSize && v < kTrailSize;
}

void Renderer::StampTrail(const Vec3& at, const Vec3& direction, float halfLength, float halfWidth, uint8_t depth) {
    float u, v;
    if (!TrailTexel(at, u, v) || mTrails.empty()) return;
    const float perMetre = kTrailSize * mRainArea[2] * 0.5f;   // texels per metre (x and z alike: square texels)
    const float a = std::max(0.6f, halfLength * perMetre), b = std::max(0.5f, halfWidth * perMetre);
    const float dx = direction.x, dz = direction.z;
    const int r = (int)std::ceil(a) + 1;
    const int x0 = std::max(0, (int)u - r), x1 = std::min(kTrailSize - 1, (int)u + r);
    const int y0 = std::max(0, (int)v - r), y1 = std::min(kTrailSize - 1, (int)v + r);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float px = x + 0.5f - u, py = y + 0.5f - v;
            const float along = px * dx + py * dz, across = -px * dz + py * dx;
            const float e = (along * along) / (a * a) + (across * across) / (b * b);
            if (e > 1.f) continue;
            uint8_t& t = mTrails[(size_t)y * kTrailSize + x];
            t = std::max(t, (uint8_t)(depth * std::min(1.f, 1.6f * (1.f - e))));
        }
    mTrailDirty[0] = std::min(mTrailDirty[0], x0);
    mTrailDirty[1] = std::min(mTrailDirty[1], y0);
    mTrailDirty[2] = std::max(mTrailDirty[2], x1);
    mTrailDirty[3] = std::max(mTrailDirty[3], y1);
}

void Renderer::StampTrailLine(const Vec3& from, const Vec3& to, float halfWidth, uint8_t depth) {
    Vec3 d = to - from;
    d.y = 0;
    const float length = Length(d);
    if (length < 1e-3f) return;
    d = d * (1.f / length);
    const float step = std::max(0.05f, 0.5f / (kTrailSize * std::max(1e-6f, mRainArea[2]) * 0.5f));   // half a texel
    for (float t = 0; t <= length; t += step) StampTrail(from + d * t, d, halfWidth, halfWidth, depth);
}

void Renderer::UpdateTrails(const Lighting& light, float time) {
    mTrailsWanted = light.snowCover > 0.05f && mRainMapOn;
    if (!mTrailsWanted) return;
    if (mTrails.empty() && OnVulkan()) {
        mTrails.assign((size_t)kTrailSize * kTrailSize, 0);
        mTrailTexture = gpu::CreateTexture(gpu::PixelFormat::R8, kTrailSize, kTrailSize, mTrails.data());
        mTrailFadeAt = time + 1.f;
        mTrailsUploaded = true;
    }
    if (mTrails.empty()) {
        mTrails.assign((size_t)kTrailSize * kTrailSize, 0);
        glGenTextures(1, &mTrailTexture);
        glBindTexture(GL_TEXTURE_2D, mTrailTexture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kTrailSize, kTrailSize, 0, GL_RED, GL_UNSIGNED_BYTE, mTrails.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        mTrailFadeAt = time + 1.f;
        mTrailsUploaded = true;
    }
    // new snow fills the tracks: once a second, faster the harder it snows (heavy snow: gone in about 12 s); without
    // snow they stay a long while (about 8 minutes)
    bool all = false;
    if (time >= mTrailFadeAt) {
        const int fade = light.snow > 0.05f ? (int)(4.f + 18.f * light.snow) : (std::fmod(time, 2.f) < 1.f ? 1 : 0);
        mTrailFadeAt = time + 1.f;
        if (fade > 0) {
            for (uint8_t& t : mTrails) t = (uint8_t)std::max(0, (int)t - fade);
            all = true;
        }
    }
    if (OnVulkan()) {
        vk::Device& device = vk::GetDevice();
        if (all) {
            device.UpdateTextureRegion(mTrailTexture, vk::TextureFormat::R8, 0, 0, kTrailSize, kTrailSize, mTrails.data(),
                                       kTrailSize);
        } else if (mTrailDirty[2] >= mTrailDirty[0]) {
            const int x0 = mTrailDirty[0], y0 = mTrailDirty[1], w = mTrailDirty[2] - x0 + 1, h = mTrailDirty[3] - y0 + 1;
            device.UpdateTextureRegion(mTrailTexture, vk::TextureFormat::R8, x0, y0, w, h,
                                       mTrails.data() + (size_t)y0 * kTrailSize + x0, kTrailSize);
        }
        mTrailDirty[0] = mTrailDirty[1] = kTrailSize;
        mTrailDirty[2] = mTrailDirty[3] = -1;
        return;
    }
    glBindTexture(GL_TEXTURE_2D, mTrailTexture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (all) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kTrailSize, kTrailSize, GL_RED, GL_UNSIGNED_BYTE, mTrails.data());
    } else if (mTrailDirty[2] >= mTrailDirty[0]) {
        const int x0 = mTrailDirty[0], y0 = mTrailDirty[1], w = mTrailDirty[2] - x0 + 1, h = mTrailDirty[3] - y0 + 1;
        glPixelStorei(GL_UNPACK_ROW_LENGTH, kTrailSize);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x0, y0, w, h, GL_RED, GL_UNSIGNED_BYTE, mTrails.data() + (size_t)y0 * kTrailSize + x0);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    mTrailDirty[0] = mTrailDirty[1] = kTrailSize;
    mTrailDirty[2] = mTrailDirty[3] = -1;
}

}  // namespace reborn

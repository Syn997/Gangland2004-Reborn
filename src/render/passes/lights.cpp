// SPDX-License-Identifier: GPL-3.0-or-later
// render/passes/lights.cpp - the lamps: the original's chosen lights, the modern light lists, the lamps' shadow cubes (members of Renderer, see renderer.h)
#include "render/renderer_internal.h"

#include "core/log.h"
#include "render/backend/vk/vk_device.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

using namespace renderer_detail;

void Renderer::SetBuildingFootprints(const std::vector<std::array<float, 4>>& footprints) {
    if (footprints == mFootprints) return;
    mFootprints = footprints;
    MakeRoomLights();
}

// A grid of warm lamps under each room's ceiling (one every kRoomSpacing metres, 2.5 m above its floor), each lighting
// only its building's footprint (the models' boxes reach over the pavement and into the neighbours).
void Renderer::MakeRoomLights() {
    mRoomLights.clear();
    for (const RoomBox& box : mRoomBoxes) {
        float x0 = box.x0, z0 = box.z0, x1 = box.x1, z1 = box.z1;
        if (box.building < (int)mFootprints.size() && mFootprints[box.building][2] > mFootprints[box.building][0]) {
            const auto& f = mFootprints[box.building];
            x0 = f[0], z0 = f[1], x1 = f[2], z1 = f[3];
        }
        const float sizeX = std::max(0.f, x1 - x0 - 2.4f), sizeZ = std::max(0.f, z1 - z0 - 2.4f);
        const int nx = std::max(1, (int)std::lround(sizeX / kRoomSpacing)), nz = std::max(1, (int)std::lround(sizeZ / kRoomSpacing));
        for (int ix = 0; ix < nx; ++ix)
            for (int iz = 0; iz < nz; ++iz) {
                ModernLight room;
                room.position = Vec3(x0 + 1.2f + sizeX * (ix + 0.5f) / nx, box.floorY + 2.5f, z0 + 1.2f + sizeZ * (iz + 0.5f) / nz);
                room.color = kRoomColor * kRoomLight;
                room.constant = 1.f;
                room.quadratic = 0.22f;
                room.range = 10.f;
                room.boxed = true;
                room.castsShadow = true;
                room.lo = Vec3(x0 - 0.15f, box.floorY - 0.6f, z0 - 0.15f);
                room.hi = Vec3(x1 + 0.15f, box.floorY + 4.5f, z1 + 0.15f);
                mRoomLights.push_back(room);
            }
    }
}

// ---------------------------------------------------------------------------------------- lights

namespace {
constexpr int kMaxLights = 32;   // = kMaxLights in kLitFragment
// a lamp post's light (0x524af0): white, 3.8 m up, 1 / (0.1 + 0.15 d^2) - about 13 m
constexpr float kLampConstant = 0.1f, kLampQuadratic = 0.15f;
}  // namespace

// The original gives each object the 8 lights that reach it most (0x5fbfe0). Reborn lights per pixel: the lights
// whose reach touches the view, the nearest to where the camera looks first.
void Renderer::ChooseLights(const Vec3& target, float viewRadius) {
    struct Candidate {
        PointLight light;
        float distance;
    };
    std::vector<Candidate> candidates;
    auto consider = [&](const PointLight& l) {
        const float d = DistanceXZ(l.position, target);
        if (d - l.Range() < viewRadius) candidates.push_back({l, d});
    };
    PointLight lamp;
    lamp.constant = kLampConstant;
    lamp.quadratic = kLampQuadratic;
    for (const Lamp& l : mLamps)
        if (LampLit(l.lampSwitch, mDarkness) && !Hidden(l.object)) {
            lamp.position = l.position;
            consider(lamp);
        }
    for (const PointLight& l : lights) consider(l);
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.distance < b.distance; });
    mLightCount = std::min((int)candidates.size(), kMaxLights);
    mLightData.assign((size_t)kMaxLights * 12, 0.f);
    for (int i = 0; i < mLightCount; ++i) {
        const PointLight& l = candidates[i].light;
        float* p = &mLightData[(size_t)i * 4];
        p[0] = l.position.x, p[1] = l.position.y, p[2] = l.position.z;
        float* c = &mLightData[(size_t)(kMaxLights + i) * 4];
        c[0] = l.color.x, c[1] = l.color.y, c[2] = l.color.z;
        float* a = &mLightData[(size_t)(2 * kMaxLights + i) * 4];
        a[0] = l.constant, a[1] = l.linear, a[2] = l.quadratic;
    }
}

// Milestone M.2: every light that can reach the view - the lit lamp posts, the game's lights (headlights, flashes,
// fires), the rooms' lamps and at night the light at the doors - sorted into screen tiles of mTileSize pixels; the
// lit shader reads its tile's list. The nearest unboxed ones also go to the light in the air (ModernPost).
void Renderer::BuildModernLights(const Mat4& viewProj, int width, int height, const Vec3& target, float viewRadius,
                                 bool night, ModernPost& post) {
    struct Entry {
        ModernLight light;
        float distance;
    };
    std::vector<Entry> all;
    auto add = [&](const ModernLight& l) {
        const float d = DistanceXZ(l.position, target);
        if (d - l.range < viewRadius) all.push_back({l, d});
    };
    auto fromOriginal = [&](const PointLight& p, const Vec3& tint) {
        ModernLight l;
        l.position = p.position;
        l.color = Vec3(ToLinear(p.color).x * tint.x, ToLinear(p.color).y * tint.y, ToLinear(p.color).z * tint.z) * kLightScale;
        l.constant = std::max(0.05f, p.constant);
        l.quadratic = std::max(0.002f, p.quadratic);
        l.range = std::min(80.f, p.Range());
        return l;
    };
    PointLight lamp;
    lamp.constant = kLampConstant;
    lamp.quadratic = kLampQuadratic;
    for (const Lamp& l : mLamps)
        if (LampLit(l.lampSwitch, mDarkness) && !Hidden(l.object)) {
            lamp.position = l.position;
            ModernLight m = fromOriginal(lamp, kLampColor);
            m.castsShadow = true;
            add(m);
        }
    // a car's headlights light the street in the colour of their beams (Q.3b tints the beams like the lamps)
    for (const PointLight& l : lights) add(fromOriginal(l, l.headlight ? kLampColor : Vec3(1, 1, 1)));
    // the rooms' lamps are on by day too (the light inside a shop); at night they glow at the door
    for (const ModernLight& l : mRoomLights) add(l);
    if (night)
        for (size_t i = 0; i < mDoorPoints.size() && i < mDoorHas.size(); ++i)
            if (mDoorHas[i]) {
                ModernLight door;
                door.position = mDoorPoints[i] + Vec3(0, 2.2f, 0);
                door.color = kRoomColor * 0.9f;
                door.constant = 1.f;
                door.quadratic = 0.35f;
                door.range = 8.f;
                add(door);
            }
    std::sort(all.begin(), all.end(), [](const Entry& a, const Entry& b) { return a.distance < b.distance; });
    if ((int)all.size() > kMaxModernLights) all.resize(kMaxModernLights);

    mTileSize = std::max(32, std::min(width, height) / 20);
    mTilesX = (width + mTileSize - 1) / mTileSize;
    const int tilesY = (height + mTileSize - 1) / mTileSize;
    std::vector<std::vector<uint32_t>> tiles((size_t)mTilesX * tilesY);
    mModernLightData.clear();
    post.lightCount = 0;
    uint32_t index = 0;
    for (ShadowSlot& slot : mShadowSlots) slot.keep = false;
    int shadowsWanted = mLightShadowsThisFrame ? kPointShadowSlots : 0;
    for (Entry& e : all) {
        ModernLight& l = e.light;
        // the screen rectangle of the light's box (its reach, cut to its room)
        Vec3 lo = l.position - Vec3(l.range, l.range, l.range), hi = l.position + Vec3(l.range, l.range, l.range);
        if (l.boxed) {
            lo = Vec3(std::max(lo.x, l.lo.x), std::max(lo.y, l.lo.y), std::max(lo.z, l.lo.z));
            hi = Vec3(std::min(hi.x, l.hi.x), std::min(hi.y, l.hi.y), std::min(hi.z, l.hi.z));
            if (lo.x > hi.x || lo.y > hi.y || lo.z > hi.z) continue;
        }
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        bool behind = false;
        for (int c = 0; c < 8; ++c) {
            const Vec3 p(c & 1 ? hi.x : lo.x, c & 2 ? hi.y : lo.y, c & 4 ? hi.z : lo.z);
            const float* m = viewProj.m;
            const float cx = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
            const float cy = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
            const float cw = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
            if (cw <= 0.05f) {
                behind = true;
                break;
            }
            x0 = std::min(x0, cx / cw), x1 = std::max(x1, cx / cw);
            y0 = std::min(y0, cy / cw), y1 = std::max(y1, cy / cw);
        }
        if (behind) x0 = y0 = -1.f, x1 = y1 = 1.f;
        if (x1 < -1.f || y1 < -1.f || x0 > 1.f || y0 > 1.f) continue;   // outside the view
        // milestone M.5: the nearest casting lights in view get a shadow cube
        l.shadowSlot = -1;
        if (mRayThisFrame) l.shadowSlot = l.castsShadow ? 0 : -1;   // milestone S.5: a ray to it, no cube
        else if (l.castsShadow && shadowsWanted > 0) {
            l.shadowSlot = AssignShadowSlot(l);
            if (l.shadowSlot >= 0) --shadowsWanted;
        }
        const int tx0 = std::clamp((int)((x0 * 0.5f + 0.5f) * width) / mTileSize, 0, mTilesX - 1);
        const int tx1 = std::clamp((int)((x1 * 0.5f + 0.5f) * width) / mTileSize, 0, mTilesX - 1);
        const int ty0 = std::clamp((int)((y0 * 0.5f + 0.5f) * height) / mTileSize, 0, tilesY - 1);
        const int ty1 = std::clamp((int)((y1 * 0.5f + 0.5f) * height) / mTileSize, 0, tilesY - 1);
        for (int ty = ty0; ty <= ty1; ++ty)
            for (int tx = tx0; tx <= tx1; ++tx) {
                std::vector<uint32_t>& list = tiles[(size_t)ty * mTilesX + tx];
                if ((int)list.size() < kMaxLightsPerTile) list.push_back(index);
            }
        mModernLightData.insert(mModernLightData.end(),
                                {l.position.x, l.position.y, l.position.z, l.range, l.color.x, l.color.y, l.color.z,
                                 (l.boxed ? 1.f : 0.f) + 2.f * (float)(l.shadowSlot + 1), l.lo.x, l.lo.y, l.lo.z, l.constant, l.hi.x, l.hi.y, l.hi.z, l.quadratic});
        ++index;
        if (!l.boxed && post.lightCount < 16) {   // halos in the air
            float* p = &post.lightPosition[post.lightCount * 4];
            float* c = &post.lightColor[post.lightCount * 4];
            p[0] = l.position.x, p[1] = l.position.y, p[2] = l.position.z, p[3] = std::min(l.range, 14.f);
            c[0] = l.color.x, c[1] = l.color.y, c[2] = l.color.z, c[3] = l.quadratic / std::max(0.05f, l.constant);
            ++post.lightCount;
        }
    }
    mModernLightCount = index;
    for (ShadowSlot& slot : mShadowSlots)   // lights no longer chosen give their slot back
        if (!slot.keep) slot.used = false;
    if (mModernLightData.empty()) mModernLightData.assign(16, 0.f);
    mTileData.assign(tiles.size() * 2, 0);
    for (size_t t = 0; t < tiles.size(); ++t) {
        mTileData[t * 2] = (uint32_t)mTileData.size();
        mTileData[t * 2 + 1] = (uint32_t)tiles[t].size();
        mTileData.insert(mTileData.end(), tiles[t].begin(), tiles[t].end());
    }
    if (OnVulkan()) {   // milestone S.3b: this frame's lists as texel buffers (the last ones go once the frame is done)
        vk::Device& device = vk::GetDevice();
        for (GLuint buffer : {mLightTbo, mTileTbo})
            if (buffer) device.DeleteBuffer(buffer);
        mLightTbo = device.CreateBuffer(VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, mModernLightData.data(),
                                        mModernLightData.size() * sizeof(float), VK_FORMAT_R32G32B32A32_SFLOAT);
        mTileTbo = device.CreateBuffer(VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, mTileData.data(),
                                       mTileData.size() * sizeof(uint32_t), VK_FORMAT_R32_UINT);
        gfx::ActiveTexture(6);
        gfx::BindTexelBuffer(mLightTbo);
        gfx::ActiveTexture(7);
        gfx::BindTexelBuffer(mTileTbo);
        gfx::ActiveTexture(0);
        return;
    }
    glBindBuffer(GL_TEXTURE_BUFFER, mLightTbo);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)(mModernLightData.size() * sizeof(float)), mModernLightData.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_TEXTURE_BUFFER, mTileTbo);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)(mTileData.size() * sizeof(uint32_t)), mTileData.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_BUFFER, mLightTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, mLightTbo);
    glActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_BUFFER, mTileTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_R32UI, mTileTbo);
    glActiveTexture(GL_TEXTURE0);
}

// A light keeps the slot it had (found by its place); a new one takes a free slot and is drawn this frame.
int Renderer::AssignShadowSlot(const ModernLight& light) {
    for (int i = 0; i < kPointShadowSlots; ++i) {
        ShadowSlot& s = mShadowSlots[i];
        if (s.used && !s.keep && Length(s.position - light.position) < 0.01f) {
            s.keep = true;
            return i;
        }
    }
    for (int i = 0; i < kPointShadowSlots; ++i) {
        ShadowSlot& s = mShadowSlots[i];
        if (s.used || s.keep) continue;
        // a slot freed this frame may still be claimed by its light later in the list: take only those not in use
        s.used = s.keep = s.dirty = true;
        s.position = light.position;
        s.range = light.range;
        return i;
    }
    return -1;
}

// Milestone M.5: the six faces of each slot due this frame - from the light, 90 degrees each, the distance to the
// light / its reach as depth; the city (without the lamp posts themselves), cars and people.
void Renderer::RenderPointShadows(bool night) {
    mPointShadowsDrawn = 0;
    const bool vulkan = OnVulkan();
    if (vulkan && mPointShadowTexture && !mPointShadowsCleared) {   // every cube readable before it is drawn
        for (int layer = 0; layer < 6 * kPointShadowSlots; ++layer) {
            vk::Device::TargetPass pass;
            pass.depth = mPointShadowTexture;
            pass.depthLayer = layer;
            pass.clearDepth = true;
            vk::GetDevice().BeginTargetPass(pass);
        }
        mPointShadowsCleared = true;
        mPost->BindScene();
    }
    if (!mLightShadowsThisFrame) return;
    ++mFrameNumber;
    int order[kPointShadowSlots], count = 0;
    for (int i = 0; i < kPointShadowSlots; ++i)
        if (mShadowSlots[i].used) order[count++] = i;
    // new ones first, then those drawn longest ago (an insertion sort: std::sort on this small array makes gcc
    // warn about reads past its end that cannot happen)
    auto before = [this](int a, int b) {
        const ShadowSlot &sa = mShadowSlots[a], &sb = mShadowSlots[b];
        if (sa.dirty != sb.dirty) return sa.dirty;
        return sa.drawnFrame < sb.drawnFrame;
    };
    for (int i = 1; i < count; ++i)
        for (int k = i; k > 0 && before(order[k], order[k - 1]); --k) std::swap(order[k], order[k - 1]);
    int budget = kPointShadowsPerFrame;
    if (!vulkan) {
        glBindFramebuffer(GL_FRAMEBUFFER, mPointShadowFbo);
        glViewport(0, 0, kPointShadowSize, kPointShadowSize);
        glDisable(GL_CULL_FACE);
    }
    gfx::EnableDepthTest(true);
    gfx::DepthMask(true);
    gfx::EnableBlend(false);
    gfx::PolygonOffset(true, 1.5f, 2.f);
    gfx::ActiveTexture(0);
    static const Vec3 kAxis[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const Vec3 kUp[6] = {{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}};
    const bool cull = mCull, shadowCulling = mShadowCulling, counting = mCountCharacters;
    const Mat4 cullViewProj = mCullViewProj;
    mCull = true;
    mShadowCulling = false;
    mCountCharacters = false;
    mPointShadowPass = true;
    for (int k = 0; k < count && (budget > 0 || mShadowSlots[order[k]].dirty); ++k) {
        ShadowSlot& s = mShadowSlots[order[k]];
        --budget;
        const Mat4 projection = Mat4::Perspective(kPi * 0.5f, 1.f, 0.05f, s.range);
        for (int face = 0; face < 6; ++face) {
            if (vulkan) {
                vk::Device::TargetPass pass;
                pass.depth = mPointShadowTexture;
                pass.depthLayer = order[k] * 6 + face;
                pass.clearDepth = true;
                vk::GetDevice().BeginTargetPass(pass);
            } else {
                glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, mPointShadowTexture, 0, order[k] * 6 + face);
                glClear(GL_DEPTH_BUFFER_BIT);
            }
            const Mat4 viewProj = projection * Mat4::LookAt(s.position, s.position + kAxis[face], kUp[face]);
            const Mat4 deviceViewProj = vulkan ? VulkanDepth(viewProj) : viewProj;   // the depth is the shader's
            mCullViewProj = viewProj;
            for (ShaderProgram* p : {&mPointShadowProgram, &mCharacterPointShadowProgram, &mCrowdPointShadowProgram}) {
                if (p == &mCrowdPointShadowProgram && !mInstancing) continue;
                p->Use();
                p->Set("uViewProj", deviceViewProj);
                p->Set("uTexture", 0);
                p->Set("uLightPosition", s.position.x, s.position.y, s.position.z, s.range);
            }
            mPointShadowProgram.Use();
            DrawStaticItems(mPointShadowProgram, BlendMode::Opaque, night, true);
            DrawDynamics(mPointShadowProgram, BlendMode::Opaque, true);
            DrawCharacters(mCharacterPointShadowProgram, mCrowdPointShadowProgram, true);
        }
        s.dirty = false;
        s.drawnFrame = mFrameNumber;
        ++mPointShadowsDrawn;
    }
    mPointShadowPass = false;
    mCull = cull;
    mShadowCulling = shadowCulling;
    mCountCharacters = counting;
    mCullViewProj = cullViewProj;
    gfx::PolygonOffset(false, 0.f, 0.f);
    mPost->BindScene();
}

void Renderer::ApplyModernUniforms(ShaderProgram& p, const Lighting& light, bool night) {
    p.Set("uPointShadows", 8);
    p.Set("uLightList", 6);
    p.Set("uTileList", 7);
    p.Set("uTileInfo", (float)mTileSize, (float)mTilesX, 0.f, 0.f);
    p.Set("uInterior", 0.f);
    p.Set("uMen", 0.f);
    p.Set("uMenFill", Vec3(0, 0, 0));
    // a room's own light besides its lamps: daylight through the windows, a little dimmer at night
    p.Set("uRoomAmbient", kRoomAmbient * (night ? kRoomAmbientNight : 1.f));
    const float dark = std::clamp(light.darkness, 0.f, 1.f);
    p.Set("uSkyTint", kSkyTint * (1.f - dark) + kNightSkyTint * dark);
    p.Set("uWindowTint", kNightWindowTint);
    p.Set("uMaterial", 0.82f, 0.04f, 1.f, 0.f);
    p.Set("uOutdoorLight", 1.f + (kNightOutdoorLight - 1.f) * dark);
    p.Set("uLightScale", kLightScale);
    p.Set("uBump", 3.f);
    p.Set("uNight", std::clamp(light.darkness, 0.f, 1.f));
}

void Renderer::ApplyLights(ShaderProgram& program, bool on) {
    program.Set("uLightCount", on ? mLightCount : 0);
    if (!on || mLightCount == 0) return;
    program.SetArray4("uLightPosition", mLightData.data(), mLightCount);
    program.SetArray4("uLightColor", mLightData.data() + kMaxLights * 4, mLightCount);
    program.SetArray4("uLightAttenuation", mLightData.data() + kMaxLights * 8, mLightCount);
}

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// render/passes/geometry.cpp - drawing the city, the cars and the people (every pass's geometry) (members of Renderer, see renderer.h)
#include "render/renderer_internal.h"

#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

using namespace renderer_detail;

void Renderer::DrawStaticItems(ShaderProgram& program, BlendMode blend, bool night, bool shadowPass) {
    bool receivingShadows = true;
    int material = -1;
    // see-through batches (glass) of opaque objects are drawn with the blended objects
    const bool glassPass = blend == BlendMode::Alpha && !shadowPass;
    for (const Item& item : mItems) {
        const bool glassOnly = glassPass && item.blend == BlendMode::Opaque;
        if ((item.blend != blend && !glassOnly) || !ItemVisible(item, night) || !PartVisible(item)) continue;
        if (mPointShadowPass && item.lampSwitch >= 0) continue;   // a lamp's own post and head do not hide its light
        if (item.classicOnly && (mRemasterThisFrame || shadowPass)) continue;
        if (mCull && !InView(item.centre, item.radius)) continue;   // outside the view
        program.Set("uModel", item.world);
        if (!shadowPass && mModernThisFrame) program.Set("uPrevModel", item.world);   // milestone S.2: the city stands still
        if (!shadowPass) {
            const bool litWindow = item.visibility == Visibility::NightOnly && blend == BlendMode::Opaque;
            // milestone Q.2: Classic draws a lit window at its full texture colour, as the original (171 / 175 / 160
            // on screen at 21:00, with the world's gain); Modern lets it glow into the bloom
            float emissive = litWindow ? (mModernThisFrame ? kLitWindowGlow : 1.f) : item.emissive;
            if (mModernThisFrame) {   // milestone M.2: rooms have their own light instead of the original's full colour
                const bool room = item.part == Part::Interior;
                if (room) emissive = 0.f;
                if (item.lampSwitch >= 0 && item.lampLit) emissive = 0.9f;   // a lit lamp head glows (and shows in the wet)
                program.Set("uInterior", room ? 1.f : 0.f);
            }
            program.Set("uEmissive", emissive);
            if (item.receivesShadows != receivingShadows) {   // interiors: lit evenly, like the original
                receivingShadows = item.receivesShadows;
                program.Set("uUseShadows", receivingShadows && mShadowsThisFrame ? 1.f : 0.f);
            }
        }
        glBindVertexArray(item.model->vao);
        for (const GpuLayer* layer : item.layers)
            for (const DrawBatch& batch : layer->batches) {
                const bool glass = batch.opacity < 1.f;
                if (item.blend == BlendMode::Opaque && glass != glassOnly) continue;
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                if (!shadowPass && mModernThisFrame) SetMaterial(program, batch.texture, material);
                if (!shadowPass) {
                    const float shade = item.shade * ShadeOf(item.building);
                    program.Set("uColor", batch.color[0] * shade, batch.color[1] * shade, batch.color[2] * shade,
                                (glass ? batch.opacity : 1.f) * item.opacity);
                }
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
    }
    if (!shadowPass && !receivingShadows) program.Set("uUseShadows", mShadowsThisFrame ? 1.f : 0.f);
    if (!shadowPass && mModernThisFrame && material > 0) SetMaterial(program, nullptr, material);
}

void Renderer::DrawWater(ShaderProgram& program, bool night) {
    program.Set("uEmissive", 0.f);
    for (const Item& item : mItems) {
        if (item.waterLayers.empty() || !ItemVisible(item, night) || !PartVisible(item)) continue;
        if (mCull && !InView(item.centre, item.radius)) continue;
        program.Set("uModel", item.world);
        if (mModernThisFrame) program.Set("uPrevModel", item.world);
        glBindVertexArray(item.model->vao);
        for (const GpuLayer* layer : item.waterLayers) {
            // "water0".."water9": odd and even layers flow in opposite directions
            program.Set("uWater", (float)(1 + (std::atoi(layer->name.c_str() + 5) & 1)));
            for (const DrawBatch& batch : layer->batches) {
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                program.Set("uColor", batch.color[0], batch.color[1], batch.color[2], 1.f);
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
        }
    }
    program.Set("uWater", 0.f);
}


Mat4 Renderer::PreviousWorld(const DynamicDraw& d) {
    if (!d.motion) return d.world;
    Mat4 before = d.world;
    if (mMotionValid) {
        auto it = mPrevMotion.find(d.motion);
        if (it != mPrevMotion.end()) before = it->second;
    }
    if (mRecordMotion) mNextMotion[d.motion] = d.world;
    return before;
}

void Renderer::DrawDynamics(ShaderProgram& program, BlendMode blend, bool shadowPass) {
    int material = -1;
    for (const DynamicDraw& d : dynamics) {
        if (!d.model || d.blend != blend) continue;
        if (mCull && !InView(d.world.TransformPoint(Vec3()), kDynamicRadius)) continue;
        program.Set("uModel", d.world);
        if (!shadowPass && mModernThisFrame) program.Set("uPrevModel", PreviousWorld(d));   // milestone S.2
        if (!shadowPass) program.Set("uEmissive", d.emissive);
        // markers and lights stay bright; cars and props outside darken with the street
        float shade = d.emissive >= 0.5f ? 1.f : ShadeAt(d.world.TransformPoint(Vec3()));
        // the modern look adds flashes in linear light x 1.6: a white texel reaches ~1.6, over the bloom threshold
        // (1.4); at 0.85 it stays ~1.1 - bright, but without the glowing blob around the fighters
        if (d.noGlow && mModernThisFrame && d.blend == BlendMode::Additive) shade *= 0.85f;
        // milestone Q.3b: the cars' beams and pools warm, like the lamps (1920s bulbs), instead of a grey veil
        const Vec3 tint = d.headlight && mModernThisFrame ? Vec3(d.tint.x * kLampColor.x, d.tint.y * kLampColor.y,
                                                                 d.tint.z * kLampColor.z) : d.tint;
        glBindVertexArray(d.model->vao);
        for (const GpuLayer* layer : d.layers)
            for (const DrawBatch& batch : layer->batches) {
                glBindTexture(GL_TEXTURE_2D, batch.texture->id);
                if (!shadowPass && mModernThisFrame) SetMaterial(program, batch.texture, material);
                if (!shadowPass)
                    program.Set("uColor", batch.color[0] * tint.x * shade, batch.color[1] * tint.y * shade,
                                batch.color[2] * tint.z * shade, 1.f);
                DrawBatchElements(batch);
                ++mDrawCalls;
            }
    }
    glBindVertexArray(0);
    if (!shadowPass && mModernThisFrame && material > 0) SetMaterial(program, nullptr, material);
}


void Renderer::DrawCharacterList(ShaderProgram& program, const std::vector<CharacterDraw>& list, bool shadowPass) {
    for (const CharacterDraw& c : list) {
        if (!c.mesh || !c.animation || !c.textures || !c.animation->frameBuffer || c.animation->keyTimes.empty())
            continue;
        if (mCull && !InView(c.position + Vec3(0, 0.9f, 0), kCharacterRadius)) {
            if (mCountCharacters) ++mCharactersCulled;
            continue;
        }
        if (mCountCharacters) ++mCharactersDrawn;
        const MorphAnimation& anim = *c.animation;
        const MorphSample sample = SampleMorph(anim, c.animTime);
        // crossfade: stream A holds the old animation's pose, stream B the new one's (nearest key frames)
        const bool blend = c.blendFrom && c.blendWeight > 0 && c.blendFrom->frameBuffer &&
                           !c.blendFrom->keyTimes.empty();
        MorphSample old;
        if (blend) old = SampleMorph(*c.blendFrom, c.blendFromTime);
        const GLuint bufferA = blend ? c.blendFrom->frameBuffer : anim.frameBuffer;
        const size_t frameA = blend ? (old.lerp < 0.5f ? old.frameA : old.frameB) : sample.frameA;
        const size_t frameB = blend ? (sample.lerp < 0.5f ? sample.frameA : sample.frameB) : sample.frameB;

        program.Set("uModel", Mat4::Translate(c.position) * Mat4::RotateY(c.yaw));
        if (!shadowPass && mModernThisFrame) {   // milestone S.2: where he stood a frame ago (his pose as now)
            Vec3 position = c.position;
            float yaw = c.yaw;
            if (c.motion) {
                if (mMotionValid)
                    if (auto it = mPrevCharacters.find(c.motion); it != mPrevCharacters.end())
                        position = it->second.position, yaw = it->second.yaw;
                if (mRecordMotion) mNextCharacters[c.motion] = {c.position, c.yaw, 0.f, 0.f, 0.f};
            }
            program.Set("uPrevModel", Mat4::Translate(position) * Mat4::RotateY(yaw));
        }
        program.Set("uLerp", blend ? 1.f - c.blendWeight : sample.lerp);
        if (!shadowPass) program.Set("uEmissive", CharacterGlow(c));

        // point attributes 0/1 at frame A and 3/4 at frame B inside the animation buffer
        glBindVertexArray(c.mesh->vao);
        const GLsizei stride = 6 * sizeof(float);
        const size_t frameBytes = c.mesh->vertexCount * stride;
        const struct { GLuint location; GLuint buffer; size_t frame; size_t offset; } streams[] = {
            {0, bufferA, (blend ? c.blendFrom->firstFrame : anim.firstFrame) + frameA, 0},
            {1, bufferA, (blend ? c.blendFrom->firstFrame : anim.firstFrame) + frameA, 12},
            {3, anim.frameBuffer, anim.firstFrame + frameB, 0}, {4, anim.frameBuffer, anim.firstFrame + frameB, 12}};
        for (const auto& s : streams) {
            glBindBuffer(GL_ARRAY_BUFFER, s.buffer);
            glEnableVertexAttribArray(s.location);
            glVertexAttribPointer(s.location, 3, GL_FLOAT, GL_FALSE, stride,
                                  (const void*)(uintptr_t)(s.frame * frameBytes + s.offset));
        }

        for (const MorphBatch& batch : c.mesh->batches) {
            if (batch.material < 0 || batch.material >= (int)c.textures->size()) continue;
            const Texture* texture = (*c.textures)[batch.material];
            if (!texture) continue;   // hidden material (weapon sockets ...)
            glBindTexture(GL_TEXTURE_2D, texture->id);
            if (!shadowPass) {
                const float shade = ShadeAt(c.position);
                program.Set("uColor", c.tint.x * shade, c.tint.y * shade, c.tint.z * shade, 1.f);
            }
            glDrawElements(GL_TRIANGLES, (GLsizei)batch.indexCount, GL_UNSIGNED_INT,
                           (const void*)(uintptr_t)(batch.firstIndex * sizeof(uint32_t)));
            ++mDrawCalls;
            ++mCharacterDrawCalls;
        }
    }
    glBindVertexArray(0);
}

void Renderer::DrawCharacters(ShaderProgram& single, ShaderProgram& crowd, bool shadowPass) {
    if (!mInstancing) {
        single.Use();
        DrawCharacterList(single, characters, shadowPass);
        return;
    }
    mCrowdList.clear();
    mSingleList.clear();
    for (const CharacterDraw& c : characters) {
        if (c.mesh && c.mesh->frameTexture) mCrowdList.push_back(&c);
        else mSingleList.push_back(c);
    }
    if (!mSingleList.empty()) {
        single.Use();
        DrawCharacterList(single, mSingleList, shadowPass);
    }
    if (!mCrowdList.empty()) {
        crowd.Use();
        DrawCrowd(crowd, mCrowdList, shadowPass);
    }
}

// Milestone G.3: the men are sorted by type and skin; each group is one instanced draw per material, every man's
// pose fetched from the type's frame texture by his own key frames (the same choice as DrawCharacterList).
void Renderer::DrawCrowd(ShaderProgram& program, const std::vector<const CharacterDraw*>& list, bool shadowPass) {
    struct Entry {
        const CharacterDraw* draw;
        float data[kInstanceFloats];
    };
    std::vector<Entry> entries;
    entries.reserve(list.size());
    for (const CharacterDraw* cp : list) {
        const CharacterDraw& c = *cp;
        if (!c.animation || !c.textures || !c.animation->frameBuffer || c.animation->keyTimes.empty()) continue;
        if (mCull && !InView(c.position + Vec3(0, 0.9f, 0), kCharacterRadius)) {
            if (mCountCharacters) ++mCharactersCulled;
            continue;
        }
        if (mCountCharacters) ++mCharactersDrawn;
        const MorphAnimation& anim = *c.animation;
        const MorphSample sample = SampleMorph(anim, c.animTime);
        const bool blend = c.blendFrom && c.blendWeight > 0 && c.blendFrom->frameBuffer &&
                           !c.blendFrom->keyTimes.empty();
        // milestone Q.4: a crossfade blends both animations' poses between their key frames (before: each the nearest
        // key frame, which stepped through the fade)
        const float frameA = (float)(anim.firstFrame + sample.frameA), frameB = (float)(anim.firstFrame + sample.frameB);
        float oldA = 0, oldB = 0, oldLerp = 0, oldWeight = 0;
        if (blend) {
            const MorphSample old = SampleMorph(*c.blendFrom, c.blendFromTime);
            oldA = (float)(c.blendFrom->firstFrame + old.frameA);
            oldB = (float)(c.blendFrom->firstFrame + old.frameB);
            oldLerp = old.lerp;
            oldWeight = std::clamp(c.blendWeight, 0.f, 1.f);
        }
        const float shade = shadowPass ? 1.f : ShadeAt(c.position);
        // milestone S.2: where he stood and how a frame ago (iPrevPlace / iPrevFrames; w 0: as now)
        PrevCharacter before{c.position, c.yaw, frameA, frameB, sample.lerp};
        float known = 0.f;
        if (!shadowPass && c.motion) {
            if (mMotionValid)
                if (auto it = mPrevCharacters.find(c.motion); it != mPrevCharacters.end()) before = it->second, known = 1.f;
            if (mRecordMotion) mNextCharacters[c.motion] = {c.position, c.yaw, frameA, frameB, sample.lerp};
        }
        entries.push_back({cp, {c.position.x, c.position.y, c.position.z, c.yaw, frameA, frameB, sample.lerp,
                                shadowPass ? 0.f : CharacterGlow(c), c.tint.x * shade, c.tint.y * shade, c.tint.z * shade, 1.f,
                                oldA, oldB, oldLerp, oldWeight,
                                before.position.x, before.position.y, before.position.z, before.yaw,
                                before.frameA, before.frameB, before.lerp, known}});
    }
    if (entries.empty()) return;
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.draw->mesh != b.draw->mesh) return a.draw->mesh < b.draw->mesh;
        return a.draw->textures < b.draw->textures;
    });
    mInstanceData.clear();
    for (const Entry& e : entries) mInstanceData.insert(mInstanceData.end(), e.data, e.data + kInstanceFloats);
    const size_t bytes = mInstanceData.size() * sizeof(float);
    glBindBuffer(GL_ARRAY_BUFFER, mInstanceBuffer);
    if (bytes > mInstanceBufferBytes) mInstanceBufferBytes = std::max(bytes, mInstanceBufferBytes * 2);
    glBufferData(GL_ARRAY_BUFFER, mInstanceBufferBytes, nullptr, GL_STREAM_DRAW);   // a fresh buffer each pass
    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, mInstanceData.data());

    program.Set("uFrames", 3);
    constexpr GLsizei kStride = (GLsizei)(kInstanceFloats * sizeof(float));
    for (size_t first = 0; first < entries.size();) {
        const CharacterDraw& c = *entries[first].draw;
        size_t end = first + 1;
        while (end < entries.size() && entries[end].draw->mesh == c.mesh && entries[end].draw->textures == c.textures)
            ++end;
        const GLsizei count = (GLsizei)(end - first);
        glBindVertexArray(c.mesh->vao);
        glBindBuffer(GL_ARRAY_BUFFER, mInstanceBuffer);
        for (GLuint k = 0; k < kInstanceFloats / 4; ++k) {   // attributes 5 ... 10 (crowd_common.glsl)
            glEnableVertexAttribArray(5 + k);
            glVertexAttribPointer(5 + k, 4, GL_FLOAT, GL_FALSE, kStride,
                                  (const void*)(uintptr_t)(first * kStride + k * 4 * sizeof(float)));
            glVertexAttribDivisor(5 + k, 1);
        }
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_BUFFER, c.mesh->frameTexture);
        glActiveTexture(GL_TEXTURE0);
        program.Set("uVertexCount", (int)c.mesh->vertexCount);
        for (const MorphBatch& batch : c.mesh->batches) {
            if (batch.material < 0 || batch.material >= (int)c.textures->size()) continue;
            const Texture* texture = (*c.textures)[batch.material];
            if (!texture) continue;   // hidden material (weapon sockets ...)
            glBindTexture(GL_TEXTURE_2D, texture->id);
            glDrawElementsInstanced(GL_TRIANGLES, (GLsizei)batch.indexCount, GL_UNSIGNED_INT,
                                    (const void*)(uintptr_t)(batch.firstIndex * sizeof(uint32_t)), count);
            ++mDrawCalls;
            ++mCharacterDrawCalls;
        }
        first = end;
    }
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
}

void Renderer::ApplyFrameUniforms(ShaderProgram& p, const Mat4& viewProj, const Mat4& shadowViewProj,
                                  const Vec3& eye, const Lighting& light, bool useShadows, float time,
                                  float ambientScale) {
    p.Use();
    p.Set("uViewProj", viewProj);
    p.Set("uShadowViewProj", shadowViewProj);
    p.Set("uSunDirection", light.sunDirection);
    p.Set("uSunColor", light.sunColor);
    p.Set("uAmbient", light.ambient * ambientScale);
    p.Set("uFogColor", light.fogColor);
    // milestone Q.2: the original draws without fog; only the weather's (Reborn's own, G.10) - Modern too (Q.3)
    p.Set("uFogDensity", std::max(0.f, light.fogDensity - light.clearHaze));
    p.Set("uEye", eye);
    p.Set("uUseShadows", useShadows ? 1.f : 0.f);
    p.Set("uSoftShadows", mRemasterThisFrame ? 1.f : 0.f);
    p.Set("uLodBias", mLodBias);
    p.Set("uTime", time);
    p.Set("uEmissive", 0.f);
    p.Set("uCoverage", mCoverageThisFrame ? 1.f : 0.f);
    p.Set("uAlphaRef", kOpaqueAlphaRef);
    p.Set("uBlendMode", 0.f);
    p.Set("uWater", 0.f);
    p.Set("uTexture", 0);
    p.Set("uShadowMap", 1);
    p.Set("uExplored", 2);
    p.Set("uExploredScale", mExplorationOn ? mExploredScaleX : 0.f, mExplorationOn ? mExploredScaleZ : 0.f, 0.f, 0.f);
    // milestone G.10: the weather (people do not get wet streets on their clothes: see Draw)
    p.Set("uRainMap", 4);
    p.Set("uRainArea", mRainArea[0], mRainArea[1], mRainMapOn ? mRainArea[2] : 0.f, mRainMapOn ? mRainArea[3] : 0.f);
    const float dew = mModernThisFrame ? kNightDew * std::clamp(light.darkness, 0.f, 1.f) : 0.f;   // milestone Q.3b
    p.Set("uRainState", mRainTop, mRainRange, std::max(light.wetness, dew), light.rain);
    p.Set("uGroundFog", light.groundFog, light.groundFogHeight, 0.f, 0.f);
    // milestone G.11: the snow lying, falling, and its tracks
    p.Set("uSnow", light.snowCover, light.snow, mTrailsUploaded ? 1.f : 0.f, 0.f);
    p.Set("uTrails", 5);
}

}  // namespace reborn

// SPDX-License-Identifier: GPL-3.0-or-later
// render/passes/shadows.cpp - the sun's shadow map (members of Renderer, see renderer.h)
#include "render/renderer_internal.h"

#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace reborn {

using namespace renderer_detail;


uint64_t Renderer::StaticShadowKey(bool night) const {
    uint64_t hash = 1469598103934665603ull;
    auto add = [&hash](uint64_t value) { hash = (hash ^ value) * 1099511628211ull; };
    for (BuildingView v : mBuildingViews) add((uint64_t)v + 1);
    add(0xff);
    for (size_t i = 0; i < mRuins.size(); ++i)
        if (mRuins[i]) add(i + 7);
    add(0xfe);
    for (size_t i = 0; i < mHidden.size(); ++i)   // milestone T.6: props knocked over
        if (mHidden[i]) add(i + 3);
    add(night ? 3 : 5);
    add(mOpenAll ? 11 : 13);
    add((uint64_t)(int64_t)std::lround(mDarkness * 50.f));   // the lamps switch one by one
    return hash;
}

void Renderer::RenderShadowMap(const Mat4& shadowViewProj, bool night) {
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.f, 4.f);
    glActiveTexture(GL_TEXTURE0);
    glViewport(0, 0, kShadowMapSize, kShadowMapSize);

    mShadowProgram.Use();
    mShadowProgram.Set("uViewProj", shadowViewProj);
    mCull = true;
    mCullViewProj = shadowViewProj;
    mCountCharacters = false;
    mShadowProgram.Set("uTexture", 0);
    // milestone G.6: the city's casters are drawn into their own map only when something they depend on changed;
    // that map covers its whole box (not only what falls into the view), so it stays right while the camera moves
    const bool keep = mStaticShadowFramebuffer != 0;
    const uint64_t key = StaticShadowKey(night);
    const bool reuse = keep && mStaticShadowValid && key == mStaticShadowKey &&
                       std::equal(shadowViewProj.m, shadowViewProj.m + 16, mStaticShadowViewProj.m);
    if (!reuse) {
        glBindFramebuffer(GL_FRAMEBUFFER, keep ? mStaticShadowFramebuffer : mShadowFramebuffer);
        glClear(GL_DEPTH_BUFFER_BIT);
        const bool viewCulling = mShadowCulling;
        if (keep) mShadowCulling = false;
        DrawStaticItems(mShadowProgram, BlendMode::Opaque, night, true);
        mShadowCulling = viewCulling;
        if (keep) {
            mStaticShadowValid = true;
            mStaticShadowKey = key;
            mStaticShadowViewProj = shadowViewProj;
        }
        ++mShadowRebuilds;
    }
    if (keep) {   // the kept map, then the moving things on top
        glBindFramebuffer(GL_READ_FRAMEBUFFER, mStaticShadowFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mShadowFramebuffer);
        glBlitFramebuffer(0, 0, kShadowMapSize, kShadowMapSize, 0, 0, kShadowMapSize, kShadowMapSize,
                          GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, mShadowFramebuffer);
    DrawDynamics(mShadowProgram, BlendMode::Opaque, true);

    for (ShaderProgram* program : {&mCharacterShadowProgram, &mCrowdShadowProgram}) {
        if (program == &mCrowdShadowProgram && !mInstancing) continue;
        program->Use();
        program->Set("uViewProj", shadowViewProj);
        program->Set("uTexture", 0);
    }
    DrawCharacters(mCharacterShadowProgram, mCrowdShadowProgram, true);

    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

}  // namespace reborn

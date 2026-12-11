#include "world/crowd_common.glsl"
// SPDX-License-Identifier: GPL-3.0-or-later
uniform mat4 uShadowViewProj;
out vec3 vNormal;
out vec2 vUv;
out vec3 vWorld;
out vec4 vShadowCoord;
out vec4 vColor;
out float vEmissive;
#ifdef MODERN
uniform mat4 uCurViewProj;    // milestone S.2 (see world.vert)
uniform mat4 uPrevViewProj;
out vec4 vCurClip;
out vec4 vPrevClip;
#endif

void main() {
    mat3 turn = Turn();
    vec4 world = vec4(turn * Pose(0) + iPlace.xyz, 1.0);
    vWorld = world.xyz;
    vNormal = turn * normalize(Pose(3) + vec3(1e-6));
    vUv = aUv;
    vShadowCoord = uShadowViewProj * world;
    vColor = iColor;
    vEmissive = iFrames.w;
    gl_Position = uViewProj * world;
#ifdef MODERN
    vCurClip = uCurViewProj * world;
    vec4 before = iPrevFrames.w < 0.5 ? world : vec4(TurnBy(iPrevPlace.w) * PrevPose(0) + iPrevPlace.xyz, 1.0);
    vPrevClip = uPrevViewProj * before;
#endif
}

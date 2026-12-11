#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;

uniform mat4 uViewProj;
uniform mat4 uModel;
uniform mat4 uShadowViewProj;

out vec3 vNormal;
out vec2 vUv;
out vec3 vWorld;
out vec4 vShadowCoord;
#ifdef MODERN
// milestone S.2: where this point was on the screen a frame ago (the velocity buffer of the temporal anti-aliasing);
// both without the frame's jitter
uniform mat4 uCurViewProj;
uniform mat4 uPrevViewProj;
uniform mat4 uPrevModel;
out vec4 vCurClip;
out vec4 vPrevClip;
#endif

void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    vWorld = world.xyz;
    vNormal = mat3(uModel) * aNormal;
    vUv = aUv;
    vShadowCoord = uShadowViewProj * world;
    gl_Position = uViewProj * world;
#ifdef MODERN
    vCurClip = uCurViewProj * world;
    vPrevClip = uPrevViewProj * (uPrevModel * vec4(aPosition, 1.0));
#endif
}

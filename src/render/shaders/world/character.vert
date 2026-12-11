#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
layout(location = 0) in vec3 aPositionA;
layout(location = 1) in vec3 aNormalA;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aPositionB;
layout(location = 4) in vec3 aNormalB;

uniform mat4 uViewProj;
uniform mat4 uModel;
uniform mat4 uShadowViewProj;
uniform float uLerp;            // 0 = key frame A, 1 = key frame B

out vec3 vNormal;
out vec2 vUv;
out vec3 vWorld;
out vec4 vShadowCoord;

void main() {
    vec4 world = uModel * vec4(mix(aPositionA, aPositionB, uLerp), 1.0);
    vWorld = world.xyz;
    vNormal = mat3(uModel) * normalize(mix(aNormalA, aNormalB, uLerp) + vec3(1e-6));
    vUv = aUv;
    vShadowCoord = uShadowViewProj * world;
    gl_Position = uViewProj * world;
}

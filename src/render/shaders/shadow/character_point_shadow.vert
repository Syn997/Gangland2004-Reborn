#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
layout(location = 0) in vec3 aPositionA;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aPositionB;
uniform mat4 uViewProj;
uniform mat4 uModel;
uniform float uLerp;
out vec2 vUv;
out vec3 vPointWorld;
void main() {
    vec4 world = uModel * vec4(mix(aPositionA, aPositionB, uLerp), 1.0);
    vUv = aUv;
    vPointWorld = world.xyz;
    gl_Position = uViewProj * world;
}

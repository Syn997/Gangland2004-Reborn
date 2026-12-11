#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
layout(location = 0) in vec3 aPositionA;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aPositionB;
uniform mat4 uViewProj;
uniform mat4 uModel;
uniform float uLerp;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uViewProj * uModel * vec4(mix(aPositionA, aPositionB, uLerp), 1.0);
}

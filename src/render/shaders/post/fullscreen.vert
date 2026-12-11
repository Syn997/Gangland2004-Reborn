#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
out vec2 vUv;
void main() {   // one triangle over the whole target
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}

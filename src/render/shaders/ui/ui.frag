#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
in vec4 vColor;
in float vCoverage;
uniform sampler2D uTexture;
out vec4 oColor;
void main() {
    vec4 t = texture(uTexture, vUv);
    if (vCoverage > 0.5) t = vec4(1.0, 1.0, 1.0, t.r);
    oColor = t * vColor;
}

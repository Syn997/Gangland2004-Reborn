#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
in vec4 vColor;
uniform sampler2D uTexture;
uniform float uLinear;      // milestone M.2: the modern look works in linear light
out vec4 oColor;
void main() {
    vec4 t = texture(uTexture, vUv);
    oColor = vec4(t.rgb * vColor.rgb, t.a * vColor.a);
    if (uLinear > 0.0) oColor.rgb = pow(max(oColor.rgb, vec3(0.0)), vec3(2.2)) * uLinear;
}

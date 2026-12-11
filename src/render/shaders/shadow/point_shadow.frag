#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
in vec3 vPointWorld;
uniform sampler2D uTexture;
uniform vec4 uLightPosition;   // xyz, its reach
void main() {
    if (texture(uTexture, vUv).a < 0.45) discard;
    float d = length(vPointWorld - uLightPosition.xyz);
    if (d < 0.7) discard;   // the lamp's own head and arm (the light sits inside them) do not hide it
    gl_FragDepth = clamp(d / uLightPosition.w, 0.0, 1.0);
}

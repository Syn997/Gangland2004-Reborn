#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
in float vFade;
uniform vec4 uColor;
uniform int uMode;
uniform float uLinear;      // milestone M.2: the modern look works in linear light
out vec4 oColor;
void main() {
    float a;
    if (uMode == 0) {   // a streak: brightest at its head (vUv.y 0), fading along its tail
        a = (1.0 - abs(vUv.x * 2.0 - 1.0)) * mix(1.0, 0.2, vUv.y);
    } else if (uMode == 2) {   // a flake: a soft round dot
        a = 1.0 - smoothstep(0.3, 1.0, length(vUv * 2.0 - 1.0));
    } else {            // a splash: the rim of a small crown
        float r = length(vec2(vUv.x * 2.0 - 1.0, vUv.y * 1.8));
        a = smoothstep(0.5, 0.8, r) * (1.0 - smoothstep(0.85, 1.0, r));
    }
    oColor = vec4(uColor.rgb, uColor.a * a * vFade);
    if (uLinear > 0.0) oColor.rgb = pow(max(oColor.rgb, vec3(0.0)), vec3(2.2)) * uLinear;
}

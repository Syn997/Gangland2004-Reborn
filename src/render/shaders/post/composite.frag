#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uAo;
uniform sampler2D uBloom;
uniform sampler2D uDepth;
uniform float uBloomStrength;
uniform vec4 uAoTexel;
out vec4 oColor;
void main() {
    vec3 color = texture(uScene, vUv).rgb;
    float ao = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            ao += texture(uAo, vUv + vec2(x, y) * uAoTexel.xy).r;
    ao /= 9.0;
    if (texture(uDepth, vUv).r >= 0.99999) ao = 1.0;
    vec3 glow = texture(uBloom, vUv).rgb * uBloomStrength;
    oColor = vec4(color * ao + glow, 1.0);
}

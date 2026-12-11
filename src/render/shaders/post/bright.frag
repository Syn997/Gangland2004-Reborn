#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
uniform sampler2D uScene;
uniform float uThreshold;
uniform vec4 uTexel;        // of the scene
out vec4 oColor;
void main() {
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            sum += texture(uScene, vUv + (vec2(x, y) - 0.5) * uTexel.xy * 2.0).rgb;
    vec3 c = sum * 0.25;
    float bright = max(c.r, max(c.g, c.b));
    float knee = clamp((bright - uThreshold) / 0.25, 0.0, 1.0);   // a soft start, no hard edge
    oColor = vec4(c * knee * knee, 1.0);
}

#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
uniform sampler2D uSource;
uniform vec4 uStep;         // one texel across or down
out vec4 oColor;
void main() {
    const float weight[5] = float[](0.227, 0.195, 0.122, 0.054, 0.016);
    vec3 sum = texture(uSource, vUv).rgb * weight[0];
    for (int i = 1; i < 5; ++i) {
        sum += texture(uSource, vUv + uStep.xy * float(i) * 1.5).rgb * weight[i];
        sum += texture(uSource, vUv - uStep.xy * float(i) * 1.5).rgb * weight[i];
    }
    oColor = vec4(sum, 1.0);
}

#version 400 core
// SPDX-License-Identifier: GPL-3.0-or-later
// AMD FidelityFX Super Resolution 1.0 - a GLSL port of ffx_fsr1.h (32-bit paths).
// Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved. MIT licence: src/licenses/fsr1.txt
uniform sampler2D uInput;   // the upscaled picture, same size as the target
uniform float uSharpness;   // FsrRcasCon: exp2(-stops)
out vec4 oColor;
const float kLimit = 0.25 - 1.0 / 16.0;
void main() {
    ivec2 sp = ivec2(gl_FragCoord.xy);
    vec3 b = texelFetch(uInput, sp + ivec2(0, -1), 0).rgb;
    vec3 d = texelFetch(uInput, sp + ivec2(-1, 0), 0).rgb;
    vec3 e = texelFetch(uInput, sp, 0).rgb;
    vec3 f = texelFetch(uInput, sp + ivec2(1, 0), 0).rgb;
    vec3 h = texelFetch(uInput, sp + ivec2(0, 1), 0).rgb;
    vec3 mn4 = min(min(min(b, d), f), h);
    vec3 mx4 = max(max(max(b, d), f), h);
    vec2 peakC = vec2(1.0, -4.0);
    vec3 hitMin = min(mn4, e) / (4.0 * mx4 + 1e-8);
    vec3 hitMax = (peakC.x - max(mx4, e)) / (4.0 * mn4 + peakC.y);
    vec3 lobeRGB = max(-hitMin, hitMax);
    float lobe = max(-kLimit, min(max(max(lobeRGB.r, lobeRGB.g), lobeRGB.b), 0.0)) * uSharpness;
    float rcpL = 1.0 / (4.0 * lobe + 1.0);
    oColor = vec4((lobe * b + lobe * d + lobe * h + lobe * f + e) * rcpL, 1.0);
}

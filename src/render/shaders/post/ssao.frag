#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
uniform sampler2D uDepth;
uniform vec4 uProjection;   // the camera's m[0], m[5], m[10], m[14]
uniform float uRadius;
uniform float uStrength;
out float oAo;

vec3 ViewAt(vec2 uv) {
    float ndcZ = texture(uDepth, uv).r * 2.0 - 1.0;
    float z = uProjection.w / (-ndcZ - uProjection.z);
    vec2 ndc = uv * 2.0 - 1.0;
    return vec3(ndc.x * -z / uProjection.x, ndc.y * -z / uProjection.y, z);
}

void main() {
    float depth = texture(uDepth, vUv).r;
    if (depth >= 0.99999) { oAo = 1.0; return; }
    vec3 p = ViewAt(vUv);
    vec3 n = normalize(cross(dFdx(p), dFdy(p)));
    if (dot(n, p) > 0.0) n = -n;
    const vec3 kernel[12] = vec3[](vec3(0.53, 0.10, 0.30), vec3(-0.40, 0.33, 0.21), vec3(0.08, -0.59, 0.44),
                                   vec3(-0.21, -0.17, 0.68), vec3(0.71, -0.32, 0.12), vec3(-0.66, -0.47, 0.25),
                                   vec3(0.24, 0.69, 0.35), vec3(-0.12, 0.42, 0.83), vec3(0.88, 0.25, 0.37),
                                   vec3(-0.81, 0.29, 0.51), vec3(0.35, -0.86, 0.29), vec3(-0.30, -0.82, 0.55));
    float angle = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2832;
    vec3 random = vec3(cos(angle), sin(angle), 0.0);
    vec3 t = normalize(random - n * dot(random, n));
    mat3 tbn = mat3(t, cross(n, t), n);
    float occlusion = 0.0;
    for (int i = 0; i < 12; ++i) {
        vec3 s = p + tbn * kernel[i] * uRadius;
        vec2 uv = vec2(uProjection.x * s.x / -s.z, uProjection.y * s.y / -s.z) * 0.5 + 0.5;
        if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) continue;
        float sceneZ = ViewAt(uv).z;
        float near = smoothstep(0.0, 1.0, uRadius / max(abs(p.z - sceneZ), 1e-4));
        occlusion += (sceneZ >= s.z + 0.03 ? 1.0 : 0.0) * near;
    }
    oAo = 1.0 - uStrength * occlusion / 12.0;
}

#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
uniform sampler2D uDepth;
uniform vec4 uProjection;   // the camera's m[0], m[5], m[10], m[14]
uniform float uRadius;      // metres
uniform vec4 uSize;         // of this (half size) target (x, y) and of the depth (z, w)
out float oAo;

float DepthAt(vec2 uv) {   // the nearest texel: filtered depths would make surfaces between an edge's two sides
    return texelFetch(uDepth, clamp(ivec2(uv * uSize.zw), ivec2(0), ivec2(uSize.zw) - 1), 0).r;
}

vec3 ViewAt(vec2 uv) {
    float ndcZ = DepthAt(uv) * 2.0 - 1.0;
    float z = uProjection.w / (-ndcZ - uProjection.z);
    vec2 ndc = uv * 2.0 - 1.0;
    return vec3(ndc.x * -z / uProjection.x, ndc.y * -z / uProjection.y, z);
}

const float kPi = 3.14159265;

void main() {
    if (DepthAt(vUv) >= 0.99999) { oAo = 1.0; return; }
    vec3 p = ViewAt(vUv);
    // the normal from the nearer neighbour on each axis (one depth texel away): across an edge the far side would
    // turn it
    vec2 texel = 1.0 / uSize.zw;
    vec3 l = ViewAt(vUv - vec2(texel.x, 0.0)), r = ViewAt(vUv + vec2(texel.x, 0.0));
    vec3 d = ViewAt(vUv - vec2(0.0, texel.y)), u = ViewAt(vUv + vec2(0.0, texel.y));
    vec3 dx = abs(r.z - p.z) < abs(p.z - l.z) ? r - p : p - l;
    vec3 dy = abs(u.z - p.z) < abs(p.z - d.z) ? u - p : p - d;
    vec3 n = normalize(cross(dx, dy));
    if (dot(n, p) > 0.0) n = -n;
    vec3 v = normalize(-p);
    // the radius on the screen (in uv): uRadius metres at this depth
    float screenRadius = uRadius * uProjection.y / -p.z * 0.5;
    if (screenRadius < 1.5 / uSize.y) { oAo = 1.0; return; }
    screenRadius = min(screenRadius, 0.15);
    // 4 x 4 noise: the slice turn and the step offset
    ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
    float noiseTurn = float((cell.x * 4 + cell.y * 7) & 15) / 16.0;
    float noiseStep = float(((cell.x + cell.y * 2) & 3) * 4 + ((cell.x * 3 + cell.y) & 3)) / 16.0;
    const int kSlices = 2;
    const int kSteps = 6;
    float visibility = 0.0;
    float aspect = uSize.x / uSize.y;
    for (int s = 0; s < kSlices; ++s) {
        float phi = (float(s) + noiseTurn) * kPi / float(kSlices);
        vec2 dir = vec2(cos(phi), sin(phi));
        vec3 dirView = vec3(dir, 0.0);
        vec3 ortho = dirView - dot(dirView, v) * v;
        vec3 axis = normalize(cross(ortho, v));
        vec3 np = n - axis * dot(n, axis);   // the normal in the slice
        float npLength = max(length(np), 1e-4);
        float cosN = clamp(dot(np, v) / npLength, -1.0, 1.0);
        float sgnN = sign(dot(ortho, np));   // as XeGTAO
        float angleN = sgnN * acos(cosN);
        float horizon[2];
        for (int side = 0; side < 2; ++side) {
            vec2 step = dir * (side == 0 ? 1.0 : -1.0) * vec2(1.0 / aspect, 1.0) * screenRadius / float(kSteps);
            float best = -1.0;
            for (int k = 0; k < kSteps; ++k) {
                vec2 uv = vUv + step * (float(k) + noiseStep + 0.5);
                if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) break;
                vec3 d = ViewAt(uv) - p;
                float len = length(d);
                float falloff = clamp(1.0 - len * len / (uRadius * uRadius), 0.0, 1.0);   // far ones count less
                float c = dot(d / max(len, 1e-4), v);
                best = max(best, mix(-1.0, c, falloff));
            }
            horizon[side] = best;
        }
        // horizon angles from the view direction, on the side of each step (side 0: +, side 1: -)
        float h0 = -acos(clamp(horizon[1], -1.0, 1.0));
        float h1 = acos(clamp(horizon[0], -1.0, 1.0));
        h0 = angleN + max(h0 - angleN, -kPi * 0.5);
        h1 = angleN + min(h1 - angleN, kPi * 0.5);
        float sinN = sin(angleN);
        float a0 = -cos(2.0 * h0 - angleN) + cosN + 2.0 * h0 * sinN;
        float a1 = -cos(2.0 * h1 - angleN) + cosN + 2.0 * h1 * sinN;
        visibility += npLength * 0.25 * (a0 + a1);
    }
    oAo = clamp(visibility / float(kSlices), 0.0, 1.0);
}

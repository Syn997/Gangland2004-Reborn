#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
uniform mat4 uViewProj;
uniform vec3 uEye;              // the camera
uniform vec3 uCentre;           // where it looks
uniform vec4 uBox;              // half width, height (metres), fall speed (m/s), streak length (metres)
uniform vec3 uWind;             // m/s
uniform float uTime;
uniform int uMode;
uniform sampler2D uRainMap;
uniform vec4 uRainArea;
uniform vec4 uRainState;
uniform sampler2D uExplored;
uniform vec4 uExploredScale;
out vec2 vUv;
out float vFade;

float Hash(uint x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return float(x >> 8) / 16777216.0;
}

float Top(vec2 xz) {   // the highest surface there
    if (uRainArea.z <= 0.0) return 0.0;
    vec2 uv = (xz - uRainArea.xy) * uRainArea.zw * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) return -1000.0;
    return uRainState.x - textureLod(uRainMap, uv, 0.0).r * uRainState.y;
}

void main() {
    int drop = gl_VertexID / 6, corner = gl_VertexID - drop * 6;
    const vec2 kCorner[6] = vec2[](vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 0.0), vec2(1.0, 1.0),
                                   vec2(0.0, 1.0));
    vec2 c = kCorner[corner];
    vUv = c;
    uint id = uint(drop) * 8u;
    float size = uBox.x * 2.0;
    vec2 base = uCentre.xz - uBox.x;
    vec3 a, b;
    float width;
    if (uMode == 0) {
        vec2 xz = base + mod(vec2(Hash(id), Hash(id + 1u)) * size - base, size);
        float height = uBox.y;
        float fallen = mod(uTime * uBox.z + Hash(id + 2u) * height, height);
        vec3 drift = vec3(uWind.x, 0.0, uWind.z) * (fallen / uBox.z);
        vec3 head = vec3(xz.x, uCentre.y + height * 0.7 - fallen, xz.y) + drift;
        vec2 edge = abs(xz - uCentre.xz) / uBox.x;
        vFade = smoothstep(0.0, 0.4, head.y - Top(head.xz)) * (1.0 - smoothstep(0.8, 1.0, max(edge.x, edge.y)));
        a = head;
        b = head - normalize(vec3(uWind.x, -uBox.z, uWind.z)) * uBox.w;
        width = max(0.02, length(head - uEye) * 0.0016);
    } else if (uMode == 2) {   // milestone G.11: a flake, falling slowly and swaying
        vec2 xz = base + mod(vec2(Hash(id), Hash(id + 1u)) * size - base, size);
        float height = uBox.y;
        float fallen = mod(uTime * uBox.z * (0.7 + 0.6 * Hash(id + 6u)) + Hash(id + 2u) * height, height);
        float t = uTime + Hash(id + 7u) * 20.0;
        vec3 sway = vec3(sin(t * 1.1), 0.0, cos(t * 0.8)) * 0.35;
        vec3 drift = vec3(uWind.x, 0.0, uWind.z) * (fallen / uBox.z) * 0.15;
        vec3 head = vec3(xz.x, uCentre.y + height * 0.7 - fallen, xz.y) + drift + sway;
        vec2 edge = abs(xz - uCentre.xz) / uBox.x;
        vFade = smoothstep(0.0, 0.3, head.y - Top(head.xz)) * (1.0 - smoothstep(0.8, 1.0, max(edge.x, edge.y)));
        float flake = uBox.w * (0.7 + 0.6 * Hash(id + 8u)) * max(1.0, length(head - uEye) * 0.012);
        a = head;
        b = head + vec3(0.0, flake, 0.0);
        width = flake;
    } else {
        float t = uTime * 2.0 + Hash(id + 3u);
        float cycle = floor(t), age = t - cycle;
        uint k = id + uint(cycle) * 0x9e3779b9u;
        vec2 xz = base + vec2(Hash(k + 4u), Hash(k + 5u)) * size;
        float top = Top(xz);
        vFade = (1.0 - age) * step(top, uCentre.y + 1.5) * step(-100.0, top);
        float s = 0.06 + 0.2 * sqrt(age);
        a = vec3(xz.x, top + 0.01, xz.y);
        b = a + vec3(0.0, s * 0.55, 0.0);
        width = s;
    }
    if (uExploredScale.x > 0.0) vFade *= textureLod(uExplored, a.xz * uExploredScale.xy, 0.0).r;
    if (vFade <= 0.0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
    vec3 side = normalize(cross(b - a, uEye - a)) * width * 0.5;
    gl_Position = uViewProj * vec4(mix(a, b, c.y) + side * (c.x * 2.0 - 1.0), 1.0);
}

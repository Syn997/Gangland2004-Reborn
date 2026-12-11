#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uAo;
uniform sampler2D uBloom;
uniform sampler2D uDepth;
uniform sampler2D uVolume;
uniform float uBloomStrength;
uniform float uVolumeOn;
uniform vec4 uAoTexel;
uniform mat4 uViewProj;
uniform mat4 uInvViewProj;
uniform vec3 uEye;
uniform float uExposure;
uniform int uGrade;
out vec4 oColor;

vec3 WorldAt(vec2 uv, float depth) {
    vec4 p = uInvViewProj * vec4(vec3(uv, depth) * 2.0 - 1.0, 1.0);
    return p.xyz / p.w;
}

vec3 Reflection(vec3 p, out float found) {
    found = 0.0;
    vec3 v = normalize(p - uEye);
    vec3 r = reflect(v, vec3(0.0, 1.0, 0.0));
    float t = 0.4;
    for (int i = 0; i < 40; ++i) {
        vec3 q = p + r * t;
        vec4 c = uViewProj * vec4(q, 1.0);
        vec3 s = c.xyz / c.w * 0.5 + 0.5;
        if (s.x < 0.0 || s.y < 0.0 || s.x > 1.0 || s.y > 1.0 || c.w <= 0.0) break;
        float sceneDepth = texture(uDepth, s.xy).r;
        if (sceneDepth < s.z - 0.00002) {
            vec3 hit = WorldAt(s.xy, sceneDepth);
            if (length(hit - q) < max(0.6, t * 0.12)) {   // close to the ray: a hit
                vec2 edge = min(s.xy, 1.0 - s.xy);
                found = smoothstep(0.0, 0.08, min(edge.x, edge.y)) * (1.0 - float(i) / 40.0);
                return texture(uScene, s.xy).rgb;
            }
        }
        t *= 1.12;
        t += 0.15;
    }
    return vec3(0.0);
}

vec3 Aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }

uniform vec4 uProjection;   // the camera's m[10], m[14] (linear depth for the occlusion filter)
uniform float uAoStrength;
float LinearDepth(float depth) { return uProjection.w / (-(depth * 2.0 - 1.0) - uProjection.z); }

void main() {
    vec4 scene = texture(uScene, vUv);
    float depth = texture(uDepth, vUv).r;
    vec3 color = scene.rgb;
    // Q.3: the occlusion (GTAO, half size) filtered 4 x 4 along the depth: no dark rims across an edge; then the
    // light it bounces back (Jimenez: the brighter the surface, the less a corner darkens)
    float ao = 1.0;
    if (depth < 0.99999) {
        float zc = LinearDepth(depth);
        float sum = 0.0, weights = 0.0;
        for (int y = -2; y < 2; ++y)
            for (int x = -2; x < 2; ++x) {
                vec2 uv = vUv + (vec2(x, y) + 0.5) * uAoTexel.xy;
                float dz = abs(LinearDepth(texture(uDepth, uv).r) - zc);
                float w = exp(-dz / (0.03 * zc + 0.05));
                sum += texture(uAo, uv).r * w;
                weights += w;
            }
        float vis = sum / max(weights, 1e-4);
        vec3 albedo = clamp(scene.rgb / max(uExposure, 0.1), 0.0, 1.0);
        vec3 a = 2.0404 * albedo - 0.3324, b = -4.7951 * albedo + 0.6417, c = 2.7552 * albedo + 0.6903;
        vec3 bounced = clamp(max(vec3(vis), ((vis * a + b) * vis + c) * vis), 0.0, 1.0);
        color *= mix(vec3(1.0), bounced, uAoStrength);
    }
    if (scene.a > 0.01 && depth < 0.99999) {
        float found;
        vec3 mirrored = Reflection(WorldAt(vUv, depth), found);
        color = mix(color, mirrored, clamp(scene.a * found, 0.0, 0.9));
    }
    if (uVolumeOn > 0.5) {
        vec4 air = texture(uVolume, vUv);
        color = color * air.a + air.rgb;
    }
    color += texture(uBloom, vUv).rgb * uBloomStrength;
    color *= uExposure;
    vec3 outColor;
    if (uGrade == 2) {
        float l = dot(color, vec3(0.2126, 0.7152, 0.0722));
        color = mix(vec3(l), color, 1.08);                                   // a little more colour
        color *= mix(vec3(0.93, 1.0, 1.07), vec3(1.06, 1.0, 0.92), smoothstep(0.05, 0.6, l));   // cool shadows, warm lights
        outColor = pow(Aces(color * 1.1), vec3(1.0 / 2.2));
        vec2 c = vUv - 0.5;
        outColor *= 1.0 - 0.28 * smoothstep(0.25, 0.75, dot(c, c) * 2.2);  // vignette
    } else {
        // the original's mood: its saturation (milestone Q.3: the soft light and the occlusion mute the colours a
        // little - +10 % matches the original's frames), linear up to 0.6, then a soft shoulder (bright lamps do not
        // clip), gamma 2.2
        float y = dot(color, vec3(0.2126, 0.7152, 0.0722));
        color = max(mix(vec3(y), color, 1.1), 0.0);
        float l = max(color.r, max(color.g, color.b));
        float shoulder = l < 0.6 ? l : 0.6 + 0.4 * (1.0 - exp(-(l - 0.6) / 0.4));
        color *= l > 0.0 ? shoulder / l : 0.0;
        outColor = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));
    }
    oColor = vec4(outColor, 1.0);
}

#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
uniform sampler2D uDepth;
uniform sampler2DShadow uShadowMap;
uniform mat4 uInvViewProj;
uniform mat4 uShadowViewProj;
uniform vec3 uEye;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;        // linear
uniform vec4 uMedium;          // even density per metre, ground fog density, its height (m per e), strength
uniform float uUseShadows;
uniform int uLightCount;
uniform vec4 uLightPosition[16];   // xyz, range
uniform vec4 uLightColor[16];      // linear rgb, quadratic
out vec4 oColor;

float Phase(float c, float g) { float g2 = g * g; return (1.0 - g2) / (12.566 * pow(1.0 + g2 - 2.0 * g * c, 1.5)); }
float Ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

void main() {
    float depth = texture(uDepth, vUv).r;
    vec4 p = uInvViewProj * vec4(vec3(vUv, depth) * 2.0 - 1.0, 1.0);
    vec3 end = p.xyz / p.w;
    vec3 ray = end - uEye;
    float len = length(ray);
    vec3 dir = ray / max(len, 1e-3);
    len = min(len, depth >= 0.99999 ? 120.0 : 160.0);
    const int kSteps = 24;
    float stepLen = len / float(kSteps);
    float jitter = Ign(gl_FragCoord.xy);
    float sunPhase = Phase(dot(dir, -uSunDirection), 0.55);
    vec3 gathered = vec3(0.0);
    float transmittance = 1.0;
    for (int i = 0; i < kSteps; ++i) {
        vec3 x = uEye + dir * ((float(i) + jitter) * stepLen);
        float density = (uMedium.x + uMedium.y * exp(-max(x.y, 0.0) / uMedium.z)) * uMedium.w;
        if (density <= 0.0) continue;
        float lit = 1.0;
        if (uUseShadows > 0.5) {
            vec4 s = uShadowViewProj * vec4(x, 1.0);
            vec3 q = s.xyz / s.w * 0.5 + 0.5;
            if (q.x > 0.0 && q.y > 0.0 && q.x < 1.0 && q.y < 1.0 && q.z < 1.0) lit = texture(uShadowMap, vec3(q.xy, q.z - 0.002));
        }
        vec3 inscatter = uSunColor * lit * sunPhase;
        for (int k = 0; k < uLightCount; ++k) {
            vec3 d = uLightPosition[k].xyz - x;
            float dd = dot(d, d), r = uLightPosition[k].w;
            if (dd > r * r) continue;
            inscatter += uLightColor[k].rgb * pow(1.0 / (1.0 + uLightColor[k].w * dd), 2.2) * (1.0 - sqrt(dd) / r) * 0.15;
        }
        float stepT = exp(-density * stepLen);
        gathered += transmittance * inscatter * (1.0 - stepT);
        transmittance *= stepT;
    }
    oColor = vec4(gathered, transmittance);
}

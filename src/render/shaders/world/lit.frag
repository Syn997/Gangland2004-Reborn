#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec3 vNormal;
in vec2 vUv;
in vec3 vWorld;
in vec4 vShadowCoord;

uniform sampler2D uTexture;
uniform sampler2DShadow uShadowMap;
uniform vec4 uColor;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uAmbient;
uniform vec3 uFogColor;
uniform vec3 uEye;
uniform float uFogDensity;
uniform float uUseShadows;
uniform float uSoftShadows;     // milestone G.6: 1 = the remastered look's soft shadow edges
uniform float uLodBias;         // milestone G.8: log2(render scale) while FSR upscales, so textures stay as sharp
uniform float uEmissive;
uniform float uCoverage;        // milestone Q.2: 1 = alpha-to-coverage (multisampled, original look): soft cut-out edges
#ifdef VULKAN
uniform float uSampleCount;   // milestone S.3: Vulkan GLSL has no gl_NumSamples, the Vulkan backend sets it
#endif
uniform float uAlphaRef;        // fragments with less alpha are discarded
uniform float uBlendMode;
uniform float uWater;           // 0 = no water, 1/2 = water layer of either flow direction
uniform float uTime;            // seconds
uniform sampler2D uExplored;    // the fog of war (Renderer::SetExploration): 0 = never seen
uniform vec4 uExploredScale;    // xy: world metres -> texture coordinates; 0 = no fog of war
uniform sampler2D uRainMap;     // milestone G.10: depth of the highest surface, seen from straight above
uniform vec4 uRainArea;         // its centre x, z and 1 / half its size x, z (z = 0: no map, all under the sky)
uniform vec4 uRainState;        // its top and depth range (metres), the wetness 0..1, the rain 0..1
uniform vec4 uGroundFog;        // density at the ground per metre, metres per e of thinning
uniform vec4 uSnow;             // milestone G.11: snow lying 0..1, falling 0..1, tracks on (1), -
uniform sampler2D uTrails;      // ... how deep it is trodden (footprints, tyre tracks), over the rain map's area
// the original's point lights (lamp posts, headlights, muzzle flashes, fires; Renderer::lights): position, colour,
// attenuation (constant, linear, quadratic) - Direct3D's 1 / (c + l d + q d^2), no shadows
const int kMaxLights = 32;
uniform int uLightCount;
uniform vec4 uLightPosition[kMaxLights];
uniform vec4 uLightColor[kMaxLights];
uniform vec4 uLightAttenuation[kMaxLights];
uniform float uInterior;            // 1: a room (Modern: no sky, no sun, its own light; both looks: no snow)
#ifdef MODERN
// milestone M.2, the modern light: everything below works in linear light (the picture is tone mapped at the end,
// post_process.cpp). The lights come from a list per screen tile (Renderer::BuildModernLights): 4 texels per light -
// position + range, colour + boxed, box min + constant, box max + quadratic (a boxed light only lights what is inside
// its box: a room's lamps stay in the room)
uniform samplerBuffer uLightList;
uniform usamplerBuffer uTileList;   // per tile: offset, count; then the light numbers
uniform vec4 uTileInfo;             // tile size (pixels), tiles across, -, -
uniform vec3 uRoomAmbient;          // linear
uniform float uMen;                 // 1: the men (under a roof they take the room's ambient: the review of S.5)
uniform vec3 uMenFill;              // the men's even night fill outdoors (linear; replaces Q.3.7's blue rim)
uniform vec3 uSkyTint;             // the sky's share of the ambient light (milestone Q.3: neutral)
uniform vec3 uWindowTint;          // milestone Q.3b: lit windows at night (warm amber), faded in with uNight
uniform vec4 uMaterial;             // milestone Q.3.5: roughness, F0, relief x, screen-space reflection (Renderer)
uniform float uOutdoorLight;        // milestone Q.3b: the sky and the moon dimmed at night, so the lamps win
uniform float uLightScale;          // the original's light values -> linear light
uniform float uBump;                // relief from the texture's brightness (0 = flat)
uniform float uNight;               // 0..1
#ifndef RAYTRACED   // (milestone S.5: traced instead)
uniform samplerCubeArrayShadow uPointShadows;   // milestone M.5: the casting lights' depth cubes
#endif
const float kPi = 3.14159265;
vec3 ToLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
float GgxD(float nh, float a) { float a2 = a * a; float d = nh * nh * (a2 - 1.0) + 1.0; return a2 / (kPi * d * d); }
// GGX with Schlick-Smith visibility; times pi so it matches the diffuse term that has no 1 / pi
vec3 Specular(vec3 n, vec3 v, vec3 l, float rough, vec3 f0) {
    vec3 h = normalize(v + l);
    float nl = max(dot(n, l), 0.0), nv = max(dot(n, v), 1e-3), nh = max(dot(n, h), 0.0), vh = max(dot(v, h), 0.0);
    float a = max(rough * rough, 0.002), k = a * 0.5;
    vec3 f = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
    return GgxD(nh, a) * f * (0.25 / ((nv * (1.0 - k) + k) * (nl * (1.0 - k) + k))) * nl * kPi;
}
float Luma(vec2 uv) { return dot(texture(uTexture, uv, uLodBias).rgb, vec3(0.3, 0.59, 0.11)); }
// the texture's brightness read as height: a bent normal from screen derivatives, no tangents needed
vec3 BumpNormal(vec3 n, vec2 uv) {
    vec3 dp1 = dFdx(vWorld), dp2 = dFdy(vWorld);
    vec2 duv1 = dFdx(uv), duv2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, n), dp1perp = cross(n, dp1);
    vec3 t = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 b = dp2perp * duv1.y + dp1perp * duv2.y;
    float m = max(dot(t, t), dot(b, b));
    float bump = uBump * uMaterial.z;
    if (m < 1e-12 || bump <= 0.0) return n;
    mat3 tbn = mat3(t * inversesqrt(m), b * inversesqrt(m), n);
    vec2 texel = 1.0 / vec2(textureSize(uTexture, 0));
    float gx = Luma(uv + vec2(texel.x, 0.0)) - Luma(uv - vec2(texel.x, 0.0));
    float gy = Luma(uv + vec2(0.0, texel.y)) - Luma(uv - vec2(0.0, texel.y));
    return normalize(tbn * normalize(vec3(-gx * bump, -gy * bump, 1.0)));
}
float Outdoors();
vec3 RayLampsAt(vec3 p, vec3 n);
float HazeAt(vec3 p, vec3 from);
float ExploredAt(vec3 p);
#include "world/raytrace.glsl"
// 1 where a room's lamp's box (its building's footprint) holds this point: inside a building, not under a tree or an
// awning outside it
float InRoom() {
    ivec2 tile = ivec2(gl_FragCoord.xy / uTileInfo.x);
    int t = tile.y * int(uTileInfo.y) + tile.x;
    int offset = int(texelFetch(uTileList, t * 2).r), count = int(texelFetch(uTileList, t * 2 + 1).r);
    for (int k = 0; k < count; ++k) {
        int i = int(texelFetch(uTileList, offset + k).r) * 4;
        if (mod(texelFetch(uLightList, i + 1).w, 2.0) < 0.5) continue;   // not boxed: no room's
        vec3 lo = texelFetch(uLightList, i + 2).xyz, hi = texelFetch(uLightList, i + 3).xyz;
        if (all(greaterThanEqual(vWorld, lo)) && all(lessThanEqual(vWorld, hi))) return 1.0;
    }
    return 0.0;
}
vec3 TileLights(vec3 n, vec3 v, vec3 albedo, float rough, inout vec3 spec) {
    vec3 sum = vec3(0.0);
    float indoors = -1.0;   // a room's lamps light only what is under a roof (the rain map), found when first needed
    ivec2 tile = ivec2(gl_FragCoord.xy / uTileInfo.x);
    int t = tile.y * int(uTileInfo.y) + tile.x;
    int offset = int(texelFetch(uTileList, t * 2).r), count = int(texelFetch(uTileList, t * 2 + 1).r);
    for (int k = 0; k < count; ++k) {
        int i = int(texelFetch(uTileList, offset + k).r) * 4;
        vec4 a = texelFetch(uLightList, i), c = texelFetch(uLightList, i + 1);
        vec4 lo = texelFetch(uLightList, i + 2), hi = texelFetch(uLightList, i + 3);
        bool boxed = mod(c.w, 2.0) > 0.5;          // c.w = boxed + 2 x (shadow slot + 1)
        int slot = int(c.w * 0.5) - 1;
        vec3 toLight = a.xyz - vWorld;
        float d = length(toLight);
        if (d > a.w) continue;
        if (boxed) {
            if (any(lessThan(vWorld, lo.xyz)) || any(greaterThan(vWorld, hi.xyz))) continue;
            if (indoors < 0.0) indoors = 1.0 - Outdoors();
            if (indoors < 0.02) continue;
        }
        vec3 l = toLight / max(d, 1e-3);
        float edge = (1.0 - smoothstep(0.7, 1.0, d / a.w)) * (boxed ? indoors : 1.0);   // no hard end at the range
#ifdef RAYTRACED
        if (slot >= 0 && edge > 0.0) edge *= RayLamp(n, a.xyz, d);   // milestone S.5: a ray to the lamp
#else
        if (slot >= 0 && edge > 0.0) {   // milestone M.5: what stands between the lamp and this point
            // pushed off the surface and biased by the slope: a cube texel covers more at a glancing angle (no acne
            // on the floor far from a room's lamp)
            float nl = clamp(dot(n, l), 0.05, 1.0);
            vec3 p = vWorld + n * (0.03 + 0.012 * d) - a.xyz;
            float bias = 0.04 + min(0.03 * d * sqrt(1.0 - nl * nl) / nl, 0.6);
            float ref = (length(p) - bias) / a.w;
            edge *= texture(uPointShadows, vec4(p, float(slot)), ref);
        }
#endif
        // the original's attenuation is a gamma-space amount: taken to linear light its pool is as wide as the original's
        // (a d^-4.4 fall-off: tight pools, a bright core), not a grey veil over the whole street
        vec3 radiance = c.rgb * edge * min(pow(1.0 / (lo.w + hi.w * d * d), 2.2), 4.0);
        sum += radiance * max(dot(n, l), 0.0);
        spec += radiance * Specular(n, v, l, rough, vec3(uMaterial.y));
    }
    return sum;
}
// milestone S.5c: the light of this pixel's tile's street lamps on a point a ray met (near: the lamps that reach it
// are mostly the same), without their shadows; the rooms' lamps are left to the rooms
vec3 RayLampsAt(vec3 p, vec3 n) {
    vec3 sum = vec3(0.0);
    ivec2 tile = ivec2(gl_FragCoord.xy / uTileInfo.x);
    int t = tile.y * int(uTileInfo.y) + tile.x;
    int offset = int(texelFetch(uTileList, t * 2).r), count = int(texelFetch(uTileList, t * 2 + 1).r);
    for (int k = 0; k < count; ++k) {
        int i = int(texelFetch(uTileList, offset + k).r) * 4;
        vec4 a = texelFetch(uLightList, i), c = texelFetch(uLightList, i + 1);
        if (mod(c.w, 2.0) > 0.5) continue;   // boxed: a room's
        vec4 lo = texelFetch(uLightList, i + 2), hi = texelFetch(uLightList, i + 3);
        vec3 toLight = a.xyz - p;
        float d = length(toLight);
        if (d > a.w) continue;
        float edge = 1.0 - smoothstep(0.7, 1.0, d / a.w);
        sum += c.rgb * edge * min(pow(1.0 / (lo.w + hi.w * d * d), 2.2), 4.0) * max(dot(n, toLight / max(d, 1e-3)), 0.0);
    }
    return sum;
}
#endif

layout(location = 0) out vec4 oColor;
#ifdef MODERN
// milestone S.2: how far this point moved on the screen since the last frame (texture coordinates, now - then); a
// second draw buffer only while the temporal anti-aliasing is on, masked in the blended passes
in vec4 vCurClip;
in vec4 vPrevClip;
layout(location = 1) out vec2 oVelocity;
#endif

vec3 PointLights(vec3 normal) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < uLightCount; ++i) {
        vec3 toLight = uLightPosition[i].xyz - vWorld;
        float d = length(toLight);
        vec3 att = uLightAttenuation[i].xyz;
        float strength = 1.0 / (att.x + att.y * d + att.z * d * d);
        sum += uLightColor[i].rgb * strength * max(dot(normal, toLight / max(d, 1e-3)), 0.0);
    }
    return sum;
}

// a little value noise for the puddles and the drifting fog
float Hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float Noise(vec2 p) {
    vec2 i = floor(p), f = fract(p), u = f * f * (3.0 - 2.0 * f);
    return mix(mix(Hash(i), Hash(i + vec2(1.0, 0.0)), u.x), mix(Hash(i + vec2(0.0, 1.0)), Hash(i + vec2(1.0)), u.x), u.y);
}

// 1 under the open sky, 0 under a roof (the rain map). G.11: four taps a little apart, shifted by a noise, so the
// edge of a roof's or a tree's shelter is soft instead of the map's squares
float OutdoorsAt(vec2 uv) {
    float top = uRainState.x - textureLod(uRainMap, uv, 0.0).r * uRainState.y;
    return smoothstep(-0.3, -0.08, vWorld.y - top);
}
float Outdoors() {
    if (uRainArea.z <= 0.0) return 1.0;
    vec2 uv = (vWorld.xz - uRainArea.xy) * uRainArea.zw * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) return 1.0;
    vec2 texel = 1.0 / vec2(textureSize(uRainMap, 0));
    vec2 jitter = (vec2(Noise(vWorld.xz * 3.0), Noise(vWorld.xz * 3.0 + 7.7)) - 0.5) * texel * 0.7;
    return 0.25 * (OutdoorsAt(uv + jitter + vec2(-0.7, -0.7) * texel) + OutdoorsAt(uv + jitter + vec2(0.7, -0.7) * texel) +
                   OutdoorsAt(uv + jitter + vec2(-0.7, 0.7) * texel) + OutdoorsAt(uv + jitter + vec2(0.7, 0.7) * texel));
}

// rings spreading over a puddle where drops fall: a bend of the normal (x, z)
vec2 Ripples(vec2 p) {
    vec2 sum = vec2(0.0);
    for (int layer = 0; layer < 2; ++layer) {
        vec2 q = p * 3.0 + float(layer) * vec2(0.37, 0.71);
        vec2 cell = floor(q);
        vec2 h = vec2(Hash(cell + float(layer) * 17.0), Hash(cell + 5.3 + float(layer) * 17.0));
        vec2 d = q - (cell + 0.3 + 0.4 * h);
        float r = length(d);
        float phase = fract(uTime * 1.3 + h.x * 7.0 + h.y * 3.0);
        float x = (r - phase * 0.42) * 14.0;
        sum += d / max(r, 1e-3) * sin(x) * exp(-x * x * 0.15) * (1.0 - phase);
    }
    return sum * 0.6;
}

// the lamps mirrored by a wet surface
vec3 PointShine(vec3 normal, vec3 view) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < uLightCount; ++i) {
        vec3 toLight = uLightPosition[i].xyz - vWorld;
        float d = length(toLight);
        vec3 att = uLightAttenuation[i].xyz;
        vec3 h = normalize(toLight / max(d, 1e-3) + view);
        sum += uLightColor[i].rgb / (att.x + att.y * d + att.z * d * d) * pow(max(dot(normal, h), 0.0), 24.0);
    }
    return sum;
}

// the haze between `from` and the point p: the even haze of the day plus the ground fog, which thins with height
// (its integral along the ray, exact for an exponential layer) and drifts slowly (milestone X.A.2: also between a
// reflection ray's start and what it meets)
float HazeAt(vec3 p, vec3 from) {
    float len = length(p - from);
    float amount = uFogDensity * len;
    if (uGroundFog.x > 0.0) {
        float h = uGroundFog.y;
        float e0 = exp(-max(from.y, 0.0) / h), e1 = exp(-max(p.y, 0.0) / h);
        float dy = p.y - from.y;
        float layer = abs(dy) < 0.05 ? len * e1 : len * h * (e0 - e1) / dy;
        // banks: two layers of noise drifting across each other - thick fog here, nearly clear air a street on
        // (one soft noise of +-30 % read as an even grey veil)
        // - read where the ray is half the layer's height above its end, so the wisps hang over the street, not on it
        vec2 q = p.xz;
        if (from.y > p.y + 0.5) q = mix(p.xz, from.xz, clamp((0.5 * h) / (from.y - p.y), 0.0, 1.0));
        float wide = Noise(q * 0.055 + vec2(uTime * 0.035, uTime * 0.02));
        float fine = Noise(q * 0.17 - vec2(uTime * 0.03, -uTime * 0.05));
        float banks = smoothstep(0.25, 0.8, wide * 0.65 + fine * 0.35);
        amount += uGroundFog.x * layer * (0.15 + 1.6 * banks);
    }
    return clamp(1.0 - exp(-amount), 0.0, 1.0);
}
// ... between the eye and this point
// (a room is out of the weather: only a breath of it through the open roof of a cut-away)
float Haze() {
    float air = uInterior > 0.5 ? 0.3 : 1.0;
#ifdef MODERN
    if (uMen > 0.5) air = mix(0.3, 1.0, Outdoors());   // the men in it, too
#endif
    return HazeAt(vWorld, uEye) * air;
}

// The original's fog of war: what your men have never seen is black. Glowing marks (markers, rings) stay.
float Explored() {
    if (uExploredScale.x <= 0.0 || uEmissive >= 0.5) return 1.0;
    return texture(uExplored, vWorld.xz * uExploredScale.xy).r;
}
// ... at the point p (milestone X.A.2: what a reflection ray meets; no derivatives there)
float ExploredAt(vec3 p) {
    if (uExploredScale.x <= 0.0) return 1.0;
    return textureLod(uExplored, p.xz * uExploredScale.xy, 0.0).r;
}

// `diffuse` = how directly the sun hits the surface; grazing light needs a larger depth bias
// against shadow acne (stripes), steep light a small one so contact shadows stay tight.
float ShadowFactor(float diffuse) {
    vec3 p = vShadowCoord.xyz / vShadowCoord.w * 0.5 + 0.5;
    if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0 || p.z > 1.0) return 1.0;
    vec2 texel = 1.0 / vec2(textureSize(uShadowMap, 0));
    float bias = mix(0.0045, 0.0012, diffuse);
    float lit = 0.0;
    if (uSoftShadows > 0.5) {
        // the remastered look: 16 taps on a disc of 2.5 texels, turned per pixel (no visible pattern)
        const vec2 disc[16] = vec2[](vec2(-0.94, -0.40), vec2(0.95, -0.77), vec2(-0.09, -0.93), vec2(0.34, 0.29),
                                     vec2(-0.92, 0.46), vec2(-0.82, -0.88), vec2(-0.38, 0.28), vec2(-0.24, -0.39),
                                     vec2(0.85, 0.47), vec2(0.27, -0.70), vec2(-0.27, 0.86), vec2(0.40, 0.92),
                                     vec2(0.97, 0.07), vec2(0.46, -0.31), vec2(-0.65, -0.05), vec2(0.04, 0.48));
        float angle = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2832;
        mat2 turn = mat2(cos(angle), sin(angle), -sin(angle), cos(angle));
        for (int i = 0; i < 16; ++i)
            lit += texture(uShadowMap, vec3(p.xy + turn * disc[i] * texel * 2.5, p.z - bias));
        return lit / 16.0;
    }
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            lit += texture(uShadowMap, vec3(p.xy + vec2(x, y) * texel, p.z - bias));
    return lit / 9.0;
}

// Water scrolls in world space (values from data/maps/tileobjects/water.ini: dudx/dvdz 0.2,
// dudt 0.01) with a slow wobble.
vec2 WaterUv() {
    float phase = uWater > 1.5 ? 1.7 : 0.0;
    float flow = uWater > 1.5 ? -1.0 : 1.0;
    vec2 wobble = vec2(sin(uTime * 0.5 + vWorld.x * 0.8 + phase), cos(uTime * 0.7 + vWorld.z * 0.9 + phase));
    return vWorld.xz * 0.2 + vec2(0.01) * uTime * flow + 0.025 * wobble;
}

void main() {
    bool water = uWater > 0.5;
#ifdef MODERN
    oVelocity = (vCurClip.xy / vCurClip.w - vPrevClip.xy / vPrevClip.w) * 0.5;
#endif
#ifdef MODERN
    vec3 bumped = BumpNormal(normalize(vNormal) * (gl_FrontFacing ? 1.0 : -1.0), vUv);   // before any discard
#endif
    vec4 tex = texture(uTexture, water ? WaterUv() : vUv, uLodBias);
    if (water) tex.a = 0.6;
    // cut-outs (leaves, fences, railings): with alpha-to-coverage the edge is spread over about a pixel - the coverage
    // is the alpha sharpened around the threshold - instead of a hard step
    float coverage = 1.0;
    float alphaWidth = max(fwidth(tex.a), 1e-4);
#ifdef MODERN
    gl_SampleMask[0] = -1;
#endif
    if (uCoverage > 0.5 && uBlendMode < 0.5) {
        coverage = clamp((tex.a - uAlphaRef) / alphaWidth + 0.5, 0.0, 1.0);
        if (coverage <= 0.0) discard;
#ifdef MODERN
        // milestone Q.3: the modern look's alpha carries the reflections, so the coverage goes straight into the
        // sample mask (dithered per pixel) instead of alpha-to-coverage
#ifdef VULKAN
        int samples = int(uSampleCount);
#else
        int samples = gl_NumSamples;
#endif
        int covered = clamp(int(coverage * float(samples) + fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))))), 0, samples);
        if (covered == 0) discard;
        gl_SampleMask[0] = (1 << covered) - 1;
#endif
    } else if (tex.a < uAlphaRef) discard;

    vec3 normal = normalize(vNormal);
    if (!gl_FrontFacing) normal = -normal;      // the data mixes winding orders
    // milestone G.10: wet under the open sky (not interiors, lit windows, glows or the water)
    float wet = 0.0, puddle = 0.0;
    vec3 shineNormal = normal;   // the wet surface's own normal, bent by the ripples in the puddles
    // cut-outs (leaves, fences): their texture's smallest mip has the clear parts in its alpha. They get no wet sheen:
    // tree crowns face the sky, and the night's dew mirrored the blue night fog on them as a flat navy glaze
    bool cutOut = uBlendMode < 0.5 && textureLod(uTexture, vUv, 16.0).a < 0.98;
    if (uRainState.z > 0.0 && uEmissive < 0.5 && !water && uBlendMode < 1.5 && !cutOut) {
        wet = uRainState.z * Outdoors();
        if (wet > 0.0) {
            float up = clamp(normal.y, 0.0, 1.0);
            float level = smoothstep(0.9, 0.98, normal.y);
            float n = Noise(vWorld.xz * 0.35) * 0.55 + Noise(vWorld.xz * 1.3 + 3.1) * 0.3 + Noise(vWorld.xz * 4.1) * 0.15;
            float edge = 0.7 - 0.1 * wet;
            puddle = level * smoothstep(edge, edge + 0.08, n) * smoothstep(0.3, 0.8, wet);
            tex.rgb *= 1.0 - wet * (0.12 + 0.25 * up) - puddle * 0.35;
            if (puddle > 0.0 && uRainState.w > 0.0) {
                vec2 r = Ripples(vWorld.xz) * uRainState.w * puddle * 0.15;
                shineNormal = normalize(normal + vec3(r.x, 0.0, r.y));
            }
            wet *= up;   // only what faces the sky shines
        }
    }
    // milestone G.11: snow on what faces the open sky - streets, roofs, sills; thin snow leaves patches; the tracks
    // show the trodden snow (greyer, with the ground through it)
    // (not in a room: its floors and furniture are cut-outs too, and lay white under the open roof of a cut-away)
    if (uSnow.x > 0.0 && uEmissive < 0.5 && !water && uBlendMode < 1.5 && uInterior < 0.5) {
        // cut-out leaves (tree crowns) stand under the open sky anyway: the rain map's texels would show as squares
        float lie = uSnow.x * (uAlphaRef > 0.05 ? 1.0 : Outdoors()) * smoothstep(0.35, 0.85, normal.y);
        if (lie > 0.0) {
            float n = Noise(vWorld.xz * 0.6) * 0.6 + Noise(vWorld.xz * 2.7 + 1.7) * 0.4;
            lie *= smoothstep(0.0, 0.3, n + uSnow.x - 0.6);
            float track = 0.0;
            if (uSnow.z > 0.5 && uRainArea.z > 0.0)
                track = textureLod(uTrails, (vWorld.xz - uRainArea.xy) * uRainArea.zw * 0.5 + 0.5, 0.0).r;
            vec3 snowColor = vec3(0.86, 0.88, 0.92) * (0.94 + 0.06 * Noise(vWorld.xz * 9.0));
            vec3 trodden = mix(snowColor * 0.66, tex.rgb * 0.75 + vec3(0.1), 0.4);
            tex.rgb = mix(tex.rgb, mix(snowColor, trodden, clamp(track * 1.3, 0.0, 1.0)), lie);
        }
    }
#ifdef MODERN
    {   // milestone M.2: the modern light (linear, tone mapped later)
        vec3 n = (water || uEmissive >= 0.5) ? normal : bumped;
        if (shineNormal != normal) n = normalize(n + shineNormal - normal);
        vec3 view = normalize(uEye - vWorld);
        vec3 albedo = ToLinear(tex.rgb * uColor.rgb);
        float rough = water ? 0.12 : mix(uMaterial.x, 0.08, clamp(max(puddle, wet * 0.75), 0.0, 1.0));
        float mirrorRough = rough;   // the surface's own (where the traced reflection fades out)
        {   // milestone Q.3: specular anti-aliasing - a normal that turns within the pixel (the relief of the cobbles, the
            // ripples) widens the highlight instead of sparkling in motion (Kaplanyan & Hoffman's filter)
            vec3 dx = dFdx(n), dy = dFdy(n);
            float variance = 0.25 * (dot(dx, dx) + dot(dy, dy));
            float a = rough * rough;
            rough = sqrt(sqrt(clamp(a * a + min(2.0 * variance, 0.18), 0.0, 1.0)));
        }
        vec3 spec = vec3(0.0), light;
        if (uInterior > 0.5) {   // a room: its ambient and its lamps
            light = uRoomAmbient;
        } else {                 // outdoors: the sky above, the street's bounce below, the sun or the moon
            vec3 amb = ToLinear(uAmbient) * uLightScale * uOutdoorLight;
            // in linear light the original's 50 / 50 of sky and sun gives pale shadows: less sky, more sun keeps its contrast
            vec3 sky = amb * uSkyTint, ground = amb * 0.34;
            light = mix(ground, sky, n.y * 0.5 + 0.5);
#ifdef RAYTRACED
            if (uRayBounce > 0.5 && uEmissive < 0.5) light = RayIndirect(normal, sky);   // milestone S.5c: traced
#endif
            // a man in a room stands in its even light as the floor around him does (the night sky's dim ambient
            // left him near black between the room's lamps): in a room's box and under its roof
            if (uMen > 0.5) {
                float room = InRoom();
                if (room > 0.0) light = mix(light, uRoomAmbient, room * (1.0 - Outdoors()));
                // at night a little neutral light all over, so they read in the dark streets without an outline
                light += uMenFill * Outdoors();
            }
            float nl = max(dot(n, -uSunDirection), 0.0);
#ifdef RAYTRACED
            float sunShadow = uUseShadows > 0.5 && nl > 0.0 ? RaySun(normal, -uSunDirection) : 1.0;   // milestone S.5
#else
            float sunShadow = uUseShadows > 0.5 && nl > 0.0 ? ShadowFactor(max(dot(normal, -uSunDirection), 0.0)) : 1.0;
#endif
            vec3 sun = ToLinear(uSunColor) * uLightScale * 1.6 * sunShadow * uOutdoorLight;
            light += sun * nl;
            spec += sun * Specular(n, view, -uSunDirection, rough, vec3(uMaterial.y));
        }
        vec3 lamps = TileLights(n, view, albedo, rough, spec);   // (milestone X.A.1: the reflection's ceiling)
        light += lamps;
        vec3 color = albedo * light + spec * (uBlendMode > 1.5 ? 0.0 : 1.0);
        if (uEmissive > 0.0) {   // lit windows glow (their light is in the bloom), markers keep their colour
            vec3 glow = albedo * (uEmissive < 0.95 ? (1.5 + 0.7 * uNight) * mix(vec3(1.0), uWindowTint, uNight) : vec3(1.0));
            color = mix(color, glow, uEmissive);
        }
        float reflectivity = 0.0;
        if (wet > 0.0 || puddle > 0.0) {   // the sky in the wet; the city's reflection comes in post (SSR)
            float gloss = max(wet * 0.45, puddle);
            float fresnel = 0.04 + 0.96 * pow(1.0 - max(dot(normal, view), 0.0), 5.0);
            reflectivity = clamp((fresnel * 0.8 + 0.25) * gloss, 0.0, 0.85);
            color = mix(color, ToLinear(uFogColor) * uLightScale * 0.6, clamp(fresnel * gloss * 0.8, 0.0, 0.4));
            // the sun mirrored far along the wet street (the remaster's broad shine, in linear light)
            float sunShine = uInterior > 0.5 ? 0.0 : pow(max(dot(shineNormal, normalize(view - uSunDirection)), 0.0), 60.0);
            color += ToLinear(uSunColor) * uLightScale * sunShine * gloss;
            // (the lamps' own mirror images are the GGX highlights of TileLights, sharp where the puddles are smooth -
            // milestone Q.3: the original look's broad PointShine on top of them burnt the puddles under a lamp white)
        }
#ifdef RAYTRACED
        // milestone S.5b: the reflections traced here, on every face and of what is off the screen too - car paint
        // and glass, wet streets and puddles (along the ripples), the water; the screen-space pass gets nothing to do
        float mirroredAlpha = uBlendMode > 0.5 ? tex.a * uColor.a : 0.0;
        vec3 rayTerm = vec3(0.0);   // milestone X.A.0: what the reflection added (--ray-debug 4), what it met (5)
        int rayHit = 0;
        if (uBlendMode < 1.5 && RayDebug() != 1) {
            float fresnel = 0.04 + 0.96 * pow(1.0 - max(dot(normal, view), 0.0), 5.0);
            if (uMaterial.w > 0.0 && !water) reflectivity = max(reflectivity, uMaterial.w * (0.25 + fresnel));
            if (water) reflectivity = 0.25 + 0.6 * fresnel;
            // milestone X.A.1: traced only where the surface is smooth enough to show a mirror - in full below a
            // roughness of 0.25, none above 0.5 (a damp street keeps the sky's sheen above and costs no ray); puddles,
            // water, car paint and glass still trace. A faint one is not worth a ray
            float amount = clamp(reflectivity, 0.0, 0.9) * (1.0 - smoothstep(0.25, 0.5, mirrorRough));
            // nor do cut-outs mirror (wet leaves facing the sky turned white with it)
            if (cutOut) amount = 0.0;
            if (amount >= 0.03) {
                vec3 r = reflect(-view, shineNormal);
                float above = dot(r, normal);   // a bent normal may send it under the surface: along it instead
                if (above < 0.02) r = normalize(r + normal * (0.02 - above));
                vec3 origin = vWorld + normal * (0.02 + 0.0005 * length(vWorld - uEye));
                vec3 glow;
                // milestone X.A.3: along the mirror direction itself - a cone spread by a random number per pixel and
                // frame scattered a lamp head (smaller than the cone) into dots that the smoothing over time could not
                // gather (the lamps nearly gone from the wet street, the lit windows beige smudges with a dotted rim)
                vec4 seen = RayReflect(origin, r, 400.0, 0xFFu, glow);
                rayHit = gRayHit;
                // one ray brings no more than the scene's light: rare bright hits among dark ones are what the smoothing
                // over time evens out worst (the sky and the lamps here set the ceiling). Milestone X.A.3: not what gives
                // its own light - the lamp heads, lit windows, neon and the additive glows on the way: their brightness
                // is their texture's, as on the screen; at night they mirror kRayGlowGain times as strongly, as bright in
                // the wet as the screen-space reflection shows them (by day a sign is no brighter than the street)
                float ceiling = kRayCeilingAmbient * dot(ToLinear(uAmbient) * uLightScale, kLuminance) +
                                kRayCeilingLamps * dot(lamps, kLuminance);
                float glowWeight = min(amount * mix(1.0, kRayGlowGain, uNight), 0.9);
                // a miss keeps the sky the wet surfaces already mix in above (X.A.1 tried the sky at `amount`: the
                // rainy day's streets came out half again as bright, the night's blue - see the milestone X guide)
                if (seen.a > 0.0) {
                    bool glowing = RayHitGlows(rayHit);
                    vec3 mirrored = glowing ? seen.rgb : seen.rgb * min(1.0, ceiling / max(dot(seen.rgb, kLuminance), 1e-4));
                    float weight = glowing ? glowWeight : amount;
                    color = mix(color, mirrored, weight);
                    mirroredAlpha = uBlendMode > 0.5 ? max(mirroredAlpha, weight) : 0.0;
                    rayTerm = mirrored * weight;
                }
                color += glow * glowWeight;   // the glows in front of it (or against the sky)
                rayTerm += glow * glowWeight;
            }
        }
#else
        if (uMaterial.w > 0.0 && !water) {   // glossy car paint and glass mirror the street (upward faces: the SSR plane)
            float fresnel = 0.04 + 0.96 * pow(1.0 - max(dot(normal, view), 0.0), 5.0);
            reflectivity = max(reflectivity, uMaterial.w * (0.25 + fresnel) * smoothstep(0.6, 0.9, normal.y));
        }
#endif
#ifdef RAYTRACED
        if (RayDebug() >= 4) {   // milestone X.A.0: the reflection alone, or what its ray met; additive glows add nothing
            oColor = uBlendMode > 1.5 ? vec4(0.0)
                   : vec4(RayDebug() == 4 ? rayTerm : RayDebugColor(rayHit), uBlendMode > 0.5 ? 1.0 : 0.0);
            return;
        }
#endif
        float fog = Haze();
        float seen = Explored();
        if (uBlendMode > 1.5) {
            oColor = vec4(ToLinear(tex.rgb * uColor.rgb) * 1.6 * (1.0 - fog) * seen, tex.a * uColor.a);
            return;
        }
        // the haze mixed as the original mixes it (in its gamma space), or a thin fog would bury the dark roofs
        vec3 hazeColor = ToLinear(uFogColor) * uLightScale * 0.75;
        color = pow(mix(pow(max(color, vec3(0.0)), vec3(1.0 / 2.2)), pow(hazeColor, vec3(1.0 / 2.2)), fog), vec3(2.2)) * seen;
        // opaque: the alpha carries how much the surface mirrors (SSR); blended ones keep their alpha
#ifdef RAYTRACED
        oColor = vec4(color, mirroredAlpha);   // (mirrored already: no screen-space reflection)
#else
        oColor = vec4(color, uBlendMode > 0.5 ? tex.a * uColor.a : reflectivity);
#endif
        return;
    }
#endif
    float diffuse = max(dot(normal, -uSunDirection), 0.0);
    float shadow = uUseShadows > 0.5 && diffuse > 0.0 ? ShadowFactor(diffuse) : 1.0;
    vec3 lamps = uEmissive < 1.0 ? PointLights(normal) : vec3(0.0);
    // milestone Q.2: the original's world comes out 1.25 x what Direct3D's plain sum would give (measured against
    // gangland.exe at 4:3: shade, facades turned from the sun, sunlit pavement and trees; and the unlit too - rooms,
    // lit windows and neon signs at 1.25 x their texture), while its menus and splash pictures do not - Classic
    // scales its world the same way
    const float kOriginalLightGain = 1.25;
    vec3 light = mix(uAmbient + uSunColor * diffuse * shadow + lamps, vec3(1.0), uEmissive) * kOriginalLightGain;
    vec3 color = tex.rgb * uColor.rgb * light;
    if (wet > 0.0 || puddle > 0.0) {   // the sky, the sun and the lamps in the wet
        // a dark mirror: a little of the grey sky (more at a glancing view), the sun and the lamps as highlights
        vec3 view = normalize(uEye - vWorld);
        float gloss = max(wet * 0.4, puddle);
        float fresnel = 0.04 + 0.96 * pow(1.0 - max(dot(normal, view), 0.0), 5.0);
        color = mix(color, uFogColor * 0.7, clamp(fresnel * gloss * 1.5 + puddle * 0.12, 0.0, 0.5));
        color += uSunColor * shadow * pow(max(dot(shineNormal, normalize(view - uSunDirection)), 0.0), 60.0) * gloss;
        color += PointShine(shineNormal, view) * gloss * 2.5;
    }

    float fog = Haze();
    float seen = Explored();
    if (uBlendMode > 1.5) {                     // additive: fade out in the haze instead of tinting
        oColor = vec4(tex.rgb * uColor.rgb * (1.0 - fog) * seen, tex.a * uColor.a);
        return;
    }
    oColor = vec4(mix(color, uFogColor, fog) * seen, uBlendMode > 0.5 ? tex.a * uColor.a : coverage);
}

// render/shader_sources.cpp - see shader_sources.h
#include "render/shader_sources.h"

#include <memory>
#include <string>
#include <vector>

namespace reborn::shaders {

const char* const kWorldVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;

uniform mat4 uViewProj;
uniform mat4 uModel;
uniform mat4 uShadowViewProj;

out vec3 vNormal;
out vec2 vUv;
out vec3 vWorld;
out vec4 vShadowCoord;

void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    vWorld = world.xyz;
    vNormal = mat3(uModel) * aNormal;
    vUv = aUv;
    vShadowCoord = uShadowViewProj * world;
    gl_Position = uViewProj * world;
}
)GLSL";

const char* const kCharacterVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPositionA;
layout(location = 1) in vec3 aNormalA;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aPositionB;
layout(location = 4) in vec3 aNormalB;

uniform mat4 uViewProj;
uniform mat4 uModel;
uniform mat4 uShadowViewProj;
uniform float uLerp;            // 0 = key frame A, 1 = key frame B

out vec3 vNormal;
out vec2 vUv;
out vec3 vWorld;
out vec4 vShadowCoord;

void main() {
    vec4 world = uModel * vec4(mix(aPositionA, aPositionB, uLerp), 1.0);
    vWorld = world.xyz;
    vNormal = mat3(uModel) * normalize(mix(aNormalA, aNormalB, uLerp) + vec3(1e-6));
    vUv = aUv;
    vShadowCoord = uShadowViewProj * world;
    gl_Position = uViewProj * world;
}
)GLSL";

// Sun + ambient lighting, 3x3 PCF shadows, exponential haze, animated water and the three blend
// modes (uBlendMode: 0 opaque, 1 alpha, 2 additive).
// Milestone G.10, the weather: ground fog (thick at the street, thin at the roofs) and wet surfaces - what is under
// the open sky (the rain map: the highest surface everywhere, seen from above) gets darker and shines with the sky,
// the sun and the lamps; flat places collect puddles, rings run over them while it rains.
const char* const kLitFragment = R"GLSL(
#version 330 core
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
#ifdef MODERN
// milestone M.2, the modern light: everything below works in linear light (the picture is tone mapped at the end,
// post_process.cpp). The lights come from a list per screen tile (Renderer::BuildModernLights): 4 texels per light -
// position + range, colour + boxed, box min + constant, box max + quadratic (a boxed light only lights what is inside
// its box: a room's lamps stay in the room)
uniform samplerBuffer uLightList;
uniform usamplerBuffer uTileList;   // per tile: offset, count; then the light numbers
uniform vec4 uTileInfo;             // tile size (pixels), tiles across, -, -
uniform float uInterior;            // 1: a room (no sky, no sun: its own light)
uniform vec3 uRoomAmbient;          // linear
uniform vec3 uSkyTint;             // the sky's share of the ambient light (milestone Q.3: neutral)
uniform vec3 uWindowTint;          // milestone Q.3b: lit windows at night (warm amber), faded in with uNight
uniform vec3 uRim;                  // milestone Q.3.7: the night sky's rim on the men (linear; 0 for the world)
uniform vec4 uMaterial;             // milestone Q.3.5: roughness, F0, relief x, screen-space reflection (Renderer)
uniform float uOutdoorLight;        // milestone Q.3b: the sky and the moon dimmed at night, so the lamps win
uniform float uLightScale;          // the original's light values -> linear light
uniform float uBump;                // relief from the texture's brightness (0 = flat)
uniform float uNight;               // 0..1
uniform samplerCubeArrayShadow uPointShadows;   // milestone M.5: the casting lights' depth cubes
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
        if (slot >= 0 && edge > 0.0) {   // milestone M.5: what stands between the lamp and this point
            // pushed off the surface and biased by the slope: a cube texel covers more at a glancing angle (no acne
            // on the floor far from a room's lamp)
            float nl = clamp(dot(n, l), 0.05, 1.0);
            vec3 p = vWorld + n * (0.03 + 0.012 * d) - a.xyz;
            float bias = 0.04 + min(0.03 * d * sqrt(1.0 - nl * nl) / nl, 0.6);
            float ref = (length(p) - bias) / a.w;
            edge *= texture(uPointShadows, vec4(p, float(slot)), ref);
        }
        // the original's attenuation is a gamma-space amount: taken to linear light its pool is as wide as the original's
        // (a d^-4.4 fall-off: tight pools, a bright core), not a grey veil over the whole street
        vec3 radiance = c.rgb * edge * min(pow(1.0 / (lo.w + hi.w * d * d), 2.2), 4.0);
        sum += radiance * max(dot(n, l), 0.0);
        spec += radiance * Specular(n, v, l, rough, vec3(uMaterial.y));
    }
    return sum;
}
#endif

out vec4 oColor;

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

// the haze between the eye and this point: the even haze of the day plus the ground fog, which thins with height
// (its integral along the ray, exact for an exponential layer) and drifts slowly
float Haze() {
    float len = length(vWorld - uEye);
    float amount = uFogDensity * len;
    if (uGroundFog.x > 0.0) {
        float h = uGroundFog.y;
        float e0 = exp(-max(uEye.y, 0.0) / h), e1 = exp(-max(vWorld.y, 0.0) / h);
        float dy = vWorld.y - uEye.y;
        float layer = abs(dy) < 0.05 ? len * e1 : len * h * (e0 - e1) / dy;
        float drift = 0.7 + 0.6 * Noise(vWorld.xz * 0.025 + vec2(uTime * 0.012, uTime * 0.007));
        amount += uGroundFog.x * layer * drift;
    }
    return clamp(1.0 - exp(-amount), 0.0, 1.0);
}

// The original's fog of war: what your men have never seen is black. Glowing marks (markers, rings) stay.
float Explored() {
    if (uExploredScale.x <= 0.0 || uEmissive >= 0.5) return 1.0;
    return texture(uExplored, vWorld.xz * uExploredScale.xy).r;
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
        int samples = gl_NumSamples;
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
    if (uRainState.z > 0.0 && uEmissive < 0.5 && !water && uBlendMode < 1.5) {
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
    if (uSnow.x > 0.0 && uEmissive < 0.5 && !water && uBlendMode < 1.5) {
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
            float nl = max(dot(n, -uSunDirection), 0.0);
            float sunShadow = uUseShadows > 0.5 && nl > 0.0 ? ShadowFactor(max(dot(normal, -uSunDirection), 0.0)) : 1.0;
            vec3 sun = ToLinear(uSunColor) * uLightScale * 1.6 * sunShadow * uOutdoorLight;
            light += sun * nl;
            spec += sun * Specular(n, view, -uSunDirection, rough, vec3(uMaterial.y));
        }
        light += TileLights(n, view, albedo, rough, spec);
        vec3 color = albedo * light + spec * (uBlendMode > 1.5 ? 0.0 : 1.0);
        if (uInterior < 0.5 && uRim.b > 0.0) {   // edges turned from the eye catch the sky: men stand out of the dark
            float edge = pow(1.0 - max(dot(normal, view), 0.0), 3.0) * (0.6 + 0.4 * max(normal.y, 0.0));
            color += uRim * edge * (albedo + 0.08) * Outdoors();
        }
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
        if (uMaterial.w > 0.0 && !water) {   // glossy car paint and glass mirror the street (upward faces: the SSR plane)
            float fresnel = 0.04 + 0.96 * pow(1.0 - max(dot(normal, view), 0.0), 5.0);
            reflectivity = max(reflectivity, uMaterial.w * (0.25 + fresnel) * smoothstep(0.6, 0.9, normal.y));
        }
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
        oColor = vec4(color, uBlendMode > 0.5 ? tex.a * uColor.a : reflectivity);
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
)GLSL";

const char* const kShadowVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aUv;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uViewProj * uModel * vec4(aPosition, 1.0);
}
)GLSL";

const char* const kCharacterShadowVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPositionA;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aPositionB;
uniform mat4 uViewProj;
uniform mat4 uModel;
uniform float uLerp;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uViewProj * uModel * vec4(mix(aPositionA, aPositionB, uLerp), 1.0);
}
)GLSL";

// ---- milestone G.3: people in batches
#define REBORN_CROWD_COMMON R"GLSL(
#version 330 core
layout(location = 2) in vec2 aUv;
layout(location = 5) in vec4 iPlace;    // xyz position, w yaw (radians, Mat4::RotateY)
layout(location = 6) in vec4 iFrames;   // key frame A and B in the type's buffer, lerp A -> B, glow
layout(location = 7) in vec4 iColor;
layout(location = 8) in vec4 iBlend;    // milestone Q.4: the old animation in a crossfade - key frame C, D, lerp, its weight
uniform mat4 uViewProj;
uniform samplerBuffer uFrames;
uniform int uVertexCount;

vec3 Fetch(int frame, int offset) {
    int i = (frame * uVertexCount + gl_VertexID) * 6 + offset;
    return vec3(texelFetch(uFrames, i).r, texelFetch(uFrames, i + 1).r, texelFetch(uFrames, i + 2).r);
}

// the pose: the animation's two key frames, and while it fades in, the old one's two (all at display rate)
vec3 Pose(int offset) {
    vec3 p = mix(Fetch(int(iFrames.x + 0.5), offset), Fetch(int(iFrames.y + 0.5), offset), iFrames.z);
    if (iBlend.w > 0.0)
        p = mix(p, mix(Fetch(int(iBlend.x + 0.5), offset), Fetch(int(iBlend.y + 0.5), offset), iBlend.z), iBlend.w);
    return p;
}

mat3 Turn() {   // = Mat4::RotateY(yaw): columns (c, 0, -s), (0, 1, 0), (s, 0, c)
    float c = cos(iPlace.w), s = sin(iPlace.w);
    return mat3(c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c);
}
)GLSL"

const char* const kCrowdVertex = REBORN_CROWD_COMMON R"GLSL(
uniform mat4 uShadowViewProj;
out vec3 vNormal;
out vec2 vUv;
out vec3 vWorld;
out vec4 vShadowCoord;
out vec4 vColor;
out float vEmissive;

void main() {
    mat3 turn = Turn();
    vec4 world = vec4(turn * Pose(0) + iPlace.xyz, 1.0);
    vWorld = world.xyz;
    vNormal = turn * normalize(Pose(3) + vec3(1e-6));
    vUv = aUv;
    vShadowCoord = uShadowViewProj * world;
    vColor = iColor;
    vEmissive = iFrames.w;
    gl_Position = uViewProj * world;
}
)GLSL";

const char* const kCrowdShadowVertex = REBORN_CROWD_COMMON R"GLSL(
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uViewProj * vec4(Turn() * Pose(0) + iPlace.xyz, 1.0);
}
)GLSL";
const char* const kCrowdPointShadowVertex = REBORN_CROWD_COMMON R"GLSL(
out vec2 vUv;
out vec3 vPointWorld;
void main() {
    vUv = aUv;
    vPointWorld = Turn() * Pose(0) + iPlace.xyz;
    gl_Position = uViewProj * vec4(vPointWorld, 1.0);
}
)GLSL";

#undef REBORN_CROWD_COMMON

const char* Modern(const char* source) {
    static std::vector<std::unique_ptr<std::string>> made;   // kept for the program's life (sources are const char*)
    std::string s = source;
    const std::string from = "#version 330 core";
    const size_t at = s.find(from);
    if (at != std::string::npos) s.replace(at, from.size(), "#version 450 core\n#define MODERN 1");
    made.push_back(std::make_unique<std::string>(std::move(s)));
    return made.back()->c_str();
}

// ---- milestone M.5: shadows of the lamps and the rooms' lamps. Each casting light gets a cube of depth (a layer of a
// cube map array); its six faces are drawn with these, storing the distance to the light / its reach.
const char* const kPointShadowVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aUv;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec2 vUv;
out vec3 vPointWorld;
void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    vUv = aUv;
    vPointWorld = world.xyz;
    gl_Position = uViewProj * world;
}
)GLSL";

const char* const kCharacterPointShadowVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPositionA;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec3 aPositionB;
uniform mat4 uViewProj;
uniform mat4 uModel;
uniform float uLerp;
out vec2 vUv;
out vec3 vPointWorld;
void main() {
    vec4 world = uModel * vec4(mix(aPositionA, aPositionB, uLerp), 1.0);
    vUv = aUv;
    vPointWorld = world.xyz;
    gl_Position = uViewProj * world;
}
)GLSL";


const char* const kPointShadowFragment = R"GLSL(
#version 330 core
in vec2 vUv;
in vec3 vPointWorld;
uniform sampler2D uTexture;
uniform vec4 uLightPosition;   // xyz, its reach
void main() {
    if (texture(uTexture, vUv).a < 0.45) discard;
    float d = length(vPointWorld - uLightPosition.xyz);
    if (d < 0.7) discard;   // the lamp's own head and arm (the light sits inside them) do not hide it
    gl_FragDepth = clamp(d / uLightPosition.w, 0.0, 1.0);
}
)GLSL";

const char* InstancedLitFragment() {
    static const std::string source = [] {
        std::string s = kLitFragment;
        auto swap = [&s](const std::string& from, const std::string& to) {
            const size_t at = s.find(from);
            if (at != std::string::npos) s.replace(at, from.size(), to);
        };
        swap("uniform vec4 uColor;", "in vec4 vColor;\n#define uColor vColor");
        swap("uniform float uEmissive;", "in float vEmissive;\n#define uEmissive vEmissive");
        return s;
    }();
    return source.c_str();
}

// ---- milestone G.6: the remastered look's passes (render/post_process.cpp)
const char* const kFullscreenVertex = R"GLSL(
#version 330 core
out vec2 vUv;
void main() {   // one triangle over the whole target
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

// Ambient occlusion from depth only: the view-space point is rebuilt from the depth, its normal from the
// neighbours; 12 points of a half sphere around it (turned per pixel) are tested against the depth there.
const char* const kSsaoFragment = R"GLSL(
#version 330 core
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
)GLSL";

// Q.3: ground-truth ambient occlusion (Jimenez et al. 2016, "Practical Realtime Strategies for Accurate Indirect
// Occlusion") for the modern look, at half size: per pixel two slices through the view direction, turned by a 4 x 4
// noise; along each slice the highest horizon on both sides within the radius (6 steps a side), clamped to the
// half sphere around the surface's normal, and the visible part of the half sphere integrated cosine-weighted.
// The visibility goes out as it is; the composite filters it along the depth and adds the multi-bounce light.
const char* const kGtaoFragment = R"GLSL(
#version 330 core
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
)GLSL";

// What is brighter than the scene's whites, at a quarter size (4 taps each, so nothing flickers).
const char* const kBrightFragment = R"GLSL(
#version 330 core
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
)GLSL";

const char* const kBlurFragment = R"GLSL(
#version 330 core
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
)GLSL";

// The scene x its occlusion (softened over 3 x 3 half-size texels) + the glow. The original's colours otherwise.
const char* const kCompositeFragment = R"GLSL(
#version 330 core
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
)GLSL";

// ---- milestone M.2 / M.4: the modern look's passes
// Light in the air (half size): along each view ray 24 steps through the haze and the ground fog; at each the sun
// where the shadow map lets it through (shafts between the houses on a foggy morning) and the lamps near it (halos at
// night, in rain and fog). RGB the light gathered, A how much of what lies behind still shows.
const char* const kVolumeFragment = R"GLSL(
#version 330 core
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
)GLSL";

// The modern look's composite: occlusion, reflections in the wet (screen space: the scene's alpha says how much a
// surface mirrors; only upward faces - streets, puddles), the light in the air, bloom, then exposure and the tone
// curve: uGrade 1 keeps the original's mood (a soft shoulder, no grade), 2 a film look (ACES, warm lights and cool
// shadows, a little more saturation, a vignette).
const char* const kCompositeModernFragment = R"GLSL(
#version 330 core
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
)GLSL";

// ---- milestone G.8: FSR 1 (AMD FidelityFX Super Resolution 1.0, ffx_fsr1.h, MIT licence - Copyright (c) 2021
// Advanced Micro Devices, Inc.; docs/third_party_fsr1.txt). A GLSL port of FsrEasuF / FsrRcasF (32-bit). The
// constants come from FsrEasuCon / FsrRcasCon (computed in post_process.cpp), as floats.
const char* const kFsrEasuFragment = R"GLSL(
#version 400 core
uniform sampler2D uInput;   // the low resolution picture (linear filtering not needed: gathered)
uniform vec4 uCon0, uCon1, uCon2, uCon3;
out vec4 oColor;

vec4 GatherR(vec2 p) { return textureGather(uInput, p, 0); }
vec4 GatherG(vec2 p) { return textureGather(uInput, p, 1); }
vec4 GatherB(vec2 p) { return textureGather(uInput, p, 2); }

void Tap(inout vec3 aC, inout float aW, vec2 off, vec2 dir, vec2 len, float lob, float clp, vec3 c) {
    vec2 v = vec2(off.x * dir.x + off.y * dir.y, off.x * -dir.y + off.y * dir.x) * len;
    float d2 = min(v.x * v.x + v.y * v.y, clp);
    float wB = 2.0 / 5.0 * d2 - 1.0;
    float wA = lob * d2 - 1.0;
    wB *= wB;
    wA *= wA;
    wB = 25.0 / 16.0 * wB - (25.0 / 16.0 - 1.0);
    float w = wB * wA;
    aC += c * w;
    aW += w;
}

void Set(inout vec2 dir, inout float len, float w, float lA, float lB, float lC, float lD, float lE) {
    float dc = lD - lC, cb = lC - lB;
    float lenX = 1.0 / max(max(abs(dc), abs(cb)), 1e-8);
    float dirX = lD - lB;
    dir.x += dirX * w;
    lenX = clamp(abs(dirX) * lenX, 0.0, 1.0);
    len += lenX * lenX * w;
    float ec = lE - lC, ca = lC - lA;
    float lenY = 1.0 / max(max(abs(ec), abs(ca)), 1e-8);
    float dirY = lE - lA;
    dir.y += dirY * w;
    lenY = clamp(abs(dirY) * lenY, 0.0, 1.0);
    len += lenY * lenY * w;
}

void main() {
    vec2 pp = floor(gl_FragCoord.xy) * uCon0.xy + uCon0.zw;
    vec2 fp = floor(pp);
    pp -= fp;
    vec2 p0 = fp * uCon1.xy + uCon1.zw;
    vec2 p1 = p0 + uCon2.xy;
    vec2 p2 = p0 + uCon2.zw;
    vec2 p3 = p0 + uCon3.xy;
    vec4 bczzR = GatherR(p0), bczzG = GatherG(p0), bczzB = GatherB(p0);
    vec4 ijfeR = GatherR(p1), ijfeG = GatherG(p1), ijfeB = GatherB(p1);
    vec4 klhgR = GatherR(p2), klhgG = GatherG(p2), klhgB = GatherB(p2);
    vec4 zzonR = GatherR(p3), zzonG = GatherG(p3), zzonB = GatherB(p3);
    vec4 bczzL = bczzB * 0.5 + (bczzR * 0.5 + bczzG);
    vec4 ijfeL = ijfeB * 0.5 + (ijfeR * 0.5 + ijfeG);
    vec4 klhgL = klhgB * 0.5 + (klhgR * 0.5 + klhgG);
    vec4 zzonL = zzonB * 0.5 + (zzonR * 0.5 + zzonG);
    float bL = bczzL.x, cL = bczzL.y, iL = ijfeL.x, jL = ijfeL.y, fL = ijfeL.z, eL = ijfeL.w;
    float kL = klhgL.x, lL = klhgL.y, hL = klhgL.z, gL = klhgL.w, oL = zzonL.z, nL = zzonL.w;
    vec2 dir = vec2(0.0);
    float len = 0.0;
    Set(dir, len, (1.0 - pp.x) * (1.0 - pp.y), bL, eL, fL, gL, jL);
    Set(dir, len, pp.x * (1.0 - pp.y), cL, fL, gL, hL, kL);
    Set(dir, len, (1.0 - pp.x) * pp.y, fL, iL, jL, kL, nL);
    Set(dir, len, pp.x * pp.y, gL, jL, kL, lL, oL);
    vec2 dir2 = dir * dir;
    float dirR = dir2.x + dir2.y;
    bool zero = dirR < 1.0 / 32768.0;
    dirR = zero ? 1.0 : inversesqrt(dirR);
    dir.x = zero ? 1.0 : dir.x;
    dir *= dirR;
    len = len * 0.5;
    len *= len;
    float stretch = (dir.x * dir.x + dir.y * dir.y) / max(abs(dir.x), abs(dir.y));
    vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
    float clp = 1.0 / lob;
    vec3 min4 = min(min(min(vec3(ijfeR.z, ijfeG.z, ijfeB.z), vec3(klhgR.w, klhgG.w, klhgB.w)),
                        vec3(ijfeR.y, ijfeG.y, ijfeB.y)), vec3(klhgR.x, klhgG.x, klhgB.x));
    vec3 max4 = max(max(max(vec3(ijfeR.z, ijfeG.z, ijfeB.z), vec3(klhgR.w, klhgG.w, klhgB.w)),
                        vec3(ijfeR.y, ijfeG.y, ijfeB.y)), vec3(klhgR.x, klhgG.x, klhgB.x));
    vec3 aC = vec3(0.0);
    float aW = 0.0;
    Tap(aC, aW, vec2(0.0, -1.0) - pp, dir, len2, lob, clp, vec3(bczzR.x, bczzG.x, bczzB.x));
    Tap(aC, aW, vec2(1.0, -1.0) - pp, dir, len2, lob, clp, vec3(bczzR.y, bczzG.y, bczzB.y));
    Tap(aC, aW, vec2(-1.0, 1.0) - pp, dir, len2, lob, clp, vec3(ijfeR.x, ijfeG.x, ijfeB.x));
    Tap(aC, aW, vec2(0.0, 1.0) - pp, dir, len2, lob, clp, vec3(ijfeR.y, ijfeG.y, ijfeB.y));
    Tap(aC, aW, vec2(0.0, 0.0) - pp, dir, len2, lob, clp, vec3(ijfeR.z, ijfeG.z, ijfeB.z));
    Tap(aC, aW, vec2(-1.0, 0.0) - pp, dir, len2, lob, clp, vec3(ijfeR.w, ijfeG.w, ijfeB.w));
    Tap(aC, aW, vec2(1.0, 1.0) - pp, dir, len2, lob, clp, vec3(klhgR.x, klhgG.x, klhgB.x));
    Tap(aC, aW, vec2(2.0, 1.0) - pp, dir, len2, lob, clp, vec3(klhgR.y, klhgG.y, klhgB.y));
    Tap(aC, aW, vec2(2.0, 0.0) - pp, dir, len2, lob, clp, vec3(klhgR.z, klhgG.z, klhgB.z));
    Tap(aC, aW, vec2(1.0, 0.0) - pp, dir, len2, lob, clp, vec3(klhgR.w, klhgG.w, klhgB.w));
    Tap(aC, aW, vec2(1.0, 2.0) - pp, dir, len2, lob, clp, vec3(zzonR.z, zzonG.z, zzonB.z));
    Tap(aC, aW, vec2(0.0, 2.0) - pp, dir, len2, lob, clp, vec3(zzonR.w, zzonG.w, zzonB.w));
    oColor = vec4(min(max4, max(min4, aC / aW)), 1.0);
}
)GLSL";

const char* const kFsrRcasFragment = R"GLSL(
#version 400 core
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
)GLSL";

// Alpha-tested so fences, trees and railings cast shaped shadows.
const char* const kShadowFragment = R"GLSL(
#version 330 core
in vec2 vUv;
uniform sampler2D uTexture;
void main() {
    if (texture(uTexture, vUv).a < 0.45) discard;
}
)GLSL";

const char* const kSpriteVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
uniform mat4 uViewProj;
out vec2 vUv;
out vec4 vColor;
void main() {
    vUv = aUv;
    vColor = aColor;
    gl_Position = uViewProj * vec4(aPosition, 1.0);
}
)GLSL";

const char* const kSpriteFragment = R"GLSL(
#version 330 core
in vec2 vUv;
in vec4 vColor;
uniform sampler2D uTexture;
uniform float uLinear;      // milestone M.2: the modern look works in linear light
out vec4 oColor;
void main() {
    vec4 t = texture(uTexture, vUv);
    oColor = vec4(t.rgb * vColor.rgb, t.a * vColor.a);
    if (uLinear > 0.0) oColor.rgb = pow(max(oColor.rgb, vec3(0.0)), vec3(2.2)) * uLinear;
}
)GLSL";

// ---- milestone G.10: rain. No vertex data: drop i is made from its number (6 vertices each). uMode 0: streaks
// falling through a box around what the camera looks at, fixed in the world (the box wraps around as the camera
// moves), stopped at the highest surface below them (the rain map: roofs, awnings, the street); 1: splashes on the
// street, a new place every half second.
const char* const kRainVertex = R"GLSL(
#version 330 core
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
)GLSL";

const char* const kRainFragment = R"GLSL(
#version 330 core
in vec2 vUv;
in float vFade;
uniform vec4 uColor;
uniform int uMode;
uniform float uLinear;      // milestone M.2: the modern look works in linear light
out vec4 oColor;
void main() {
    float a;
    if (uMode == 0) {   // a streak: brightest at its head (vUv.y 0), fading along its tail
        a = (1.0 - abs(vUv.x * 2.0 - 1.0)) * mix(1.0, 0.2, vUv.y);
    } else if (uMode == 2) {   // a flake: a soft round dot
        a = 1.0 - smoothstep(0.3, 1.0, length(vUv * 2.0 - 1.0));
    } else {            // a splash: the rim of a small crown
        float r = length(vec2(vUv.x * 2.0 - 1.0, vUv.y * 1.8));
        a = smoothstep(0.5, 0.8, r) * (1.0 - smoothstep(0.85, 1.0, r));
    }
    oColor = vec4(uColor.rgb, uColor.a * a * vFade);
    if (uLinear > 0.0) oColor.rgb = pow(max(oColor.rgb, vec3(0.0)), vec3(2.2)) * uLinear;
}
)GLSL";

}  // namespace reborn::shaders

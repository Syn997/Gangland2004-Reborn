// SPDX-License-Identifier: GPL-3.0-or-later
// milestone S.5: shadows by ray queries against the scene (render/backend/vk/vk_raytracing.h: set 1). Only in the
// Vulkan programs made with shaders::RayTraced; the others keep their shadow maps.
#ifdef RAYTRACED
layout(set = 1, binding = 0) uniform accelerationStructureEXT uRayScene;
// per geometry three uvec4: its texture coordinates' address, its first index's address; its texture's slot, the
// floats between two vertices, the uv's place in a vertex, flags (1: no texture, 2: glass, 4: a see-through item's
// glass, 8: a cut-out, tested against its texture's alpha); its positions' address, the floats between two of them,
// the batch's opacity (float bits)
layout(set = 1, binding = 1, std430) readonly buffer RayGeometries { uvec4 uRayGeometry[]; };
layout(set = 1, binding = 2) uniform sampler2D uRayTextures[];
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RayFloats { float v[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RayIndices { uint i[]; };
uniform float uRayFrame;     // counts the frames: each frame's rays take other points of the sun and the lamps
uniform float uRaySamples;   // rays per pixel for the sun (1 while the picture is smoothed over time)
uniform float uRayBounce;    // milestone S.5c: 1 = the ambient light traced (RayIndirect)
uniform float uSunSize;      // the sun's disc as seen: its radius in radians (the softness of the edges)
// milestone X.A.0 (--ray-debug N): 1 no reflection rays, 2 the lamps unshadowed, 3 the sun unshadowed, 4 only the
// reflection (black elsewhere), 5 what the reflection ray met as a colour (RayDebugColor)
uniform float uRayDebug;
int RayDebug() { return int(uRayDebug + 0.5); }
// milestone X.A.1: the most one reflection ray may bring (luminance): so many times the scene's ambient light plus the
// lamps' light where the ray starts (tuned on the night shots: 4 x left a lamp in a puddle a grey smudge)
const float kRayCeilingAmbient = 12.0, kRayCeilingLamps = 1.0;
// milestone X.A.3: how much more strongly a wet surface mirrors at night what gives its own light (RayHitGlows)
const float kRayGlowGain = 2.5;
const vec3 kLuminance = vec3(0.2126, 0.7152, 0.0722);
// what the last RayReflect met (for --ray-debug 5): 0 nothing traced, 1 a miss, 2 an opaque surface, 3 a solid item's
// glass, 4 a see-through item, 5 a lit window, 6 a lit lamp, 7 untextured, 8 an unlit item (a neon sign)
int gRayHit = 0;
bool RayHitGlows(int hit) { return hit == 5 || hit == 6 || hit == 8; }   // milestone X.A.3: it gives its own light
vec3 RayDebugColor(int hit) {
    const vec3 colors[9] = vec3[](vec3(0.0), vec3(0.08), vec3(0.0, 0.6, 0.0), vec3(0.0, 0.2, 1.0), vec3(0.0, 0.8, 0.8),
                                  vec3(1.0, 0.8, 0.0), vec3(1.0, 0.0, 0.0), vec3(1.0, 0.0, 1.0), vec3(1.0, 1.0, 1.0));
    return colors[clamp(hit, 0, 8)];
}
const uint kRayWorld = 1u, kRayLamps = 2u, kRayMen = 4u, kRayGlass = 8u;   // the instance masks (vk::RayScene)
const uint kRayShadow = kRayWorld | kRayLamps | kRayMen;   // what casts the sun's shadow

// the record of the triangle a ray is offered (not yet committed)
uint RayCandidateRecord(rayQueryEXT q) {
    return uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) + rayQueryGetIntersectionGeometryIndexEXT(q, false));
}
// its texture at the point the ray is offered
vec4 RayCandidateTexel(rayQueryEXT q) {
    uint g = RayCandidateRecord(q);
    uvec4 a = uRayGeometry[g * 3u], b = uRayGeometry[g * 3u + 1u];
    RayIndices indices = RayIndices(a.zw);
    RayFloats vertices = RayFloats(a.xy);
    uint triangle = uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, false)) * 3u;
    vec2 uv = vec2(0.0);
    vec2 bc = rayQueryGetIntersectionBarycentricsEXT(q, false);
    float weight[3] = float[](1.0 - bc.x - bc.y, bc.x, bc.y);
    for (uint k = 0u; k < 3u; ++k) {
        uint at = indices.i[triangle + k] * b.y + b.z;
        uv += vec2(vertices.v[at], vertices.v[at + 1u]) * weight[k];
    }
    return textureLod(uRayTextures[nonuniformEXT(b.x)], uv, 0.0);
}
// a cut-out (leaves, fences, railings) lets the ray through where its texture is clear, as the shadow maps' discard
bool RayBlocked(rayQueryEXT q) {
    return RayCandidateTexel(q).a >= 0.45;
}

// 1 when nothing the mask sees stands between origin and origin + dir * far
float RayVisible(vec3 origin, vec3 dir, float far, uint mask) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, uRayScene, gl_RayFlagsTerminateOnFirstHitEXT, mask, origin, 0.0, dir, far);
    while (rayQueryProceedEXT(q))
        if (RayBlocked(q)) rayQueryConfirmIntersectionEXT(q);
    return rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}

// two numbers in 0..1 per pixel, ray and frame: interleaved gradient noise and an integer hash of the pixel, moved
// along the R2 sequence. Milestone X.A.1: the second number was the same noise moved by (47, 13) - not independent of
// the first, the two drew the noise's woven pattern into the reflections; a hash has no pattern of its own
vec2 RayRandom(int ray) {
    vec2 p = gl_FragCoord.xy;
    uvec2 pixel = uvec2(p);
    uint h = pixel.x * 0x8da6b343u ^ pixel.y * 0xd8163841u;   // (Teschner's spatial hash primes, then a mixer)
    h = (h ^ (h >> 16)) * 0x7feb352du;
    h = (h ^ (h >> 15)) * 0x846ca68bu;
    h ^= h >> 16;
    vec2 n = vec2(fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))), float(h >> 8) * (1.0 / 16777216.0));
    return fract(n + (uRayFrame + float(ray) * 7.0) * vec2(0.7548777, 0.5698403));
}

// a direction within `radius` radians of dir, spread evenly over the disc
vec3 RayCone(vec3 dir, float radius, vec2 u) {
    vec3 t = normalize(cross(abs(dir.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), dir));
    vec3 b = cross(dir, t);
    float r = radius * sqrt(u.x), a = 6.2831853 * u.y;
    return normalize(dir + (t * cos(a) + b * sin(a)) * r);
}

// the sun seen from this point: a share of its disc (soft edges that widen with the distance to the caster). One
// ray at a new point of the disc each frame while the picture is smoothed over time; else several spread over the
// disc as a spiral (Vogel's), turned per pixel, so the edges are smooth without a pattern
float RaySun(vec3 normal, vec3 toSun) {
    if (RayDebug() == 3) return 1.0;
    vec3 origin = vWorld + normal * (0.015 + 0.0006 * length(vWorld - uEye));
    int count = max(1, int(uRaySamples + 0.5));
    float turn = RayRandom(0).x;
    float lit = 0.0;
    if (count == 1) {
        // smoothed over time: two rays to opposite sides of the disc (turned per pixel and frame); where they agree, as
        // nearly everywhere, that is the answer. In a half shadow six more: one ray alone left a dotted pattern where
        // the history cannot smooth it (a walking man's shadow, his own side turned from the sun)
        lit = RayVisible(origin, RayCone(toSun, uSunSize, vec2(0.6, turn)), 2000.0, kRayShadow);
        float other = RayVisible(origin, RayCone(toSun, uSunSize, vec2(0.6, fract(turn + 0.5))), 2000.0, kRayShadow);
        if (lit == other) return lit;
        lit += other;
        for (int i = 0; i < 6; ++i) {
            vec2 u = vec2((float(i) + 0.5) / 6.0, fract(float(i) * 0.381966 + turn + 0.25));
            lit += RayVisible(origin, RayCone(toSun, uSunSize, u), 2000.0, kRayShadow);
        }
        return lit / 8.0;
    }
    for (int i = 0; i < count; ++i) {
        vec2 u = vec2((float(i) + 0.5) / float(count), fract(float(i) * 0.381966 + turn));   // golden angle steps
        lit += RayVisible(origin, RayCone(toSun, uSunSize, u), 2000.0, kRayShadow);
    }
    return lit / float(count);
}

// milestone S.5b: what a reflection ray sees - the nearest surface, shaded simply: its texture, the sky and the
// street's light, the sun (with a ray of its own), the glow of lit windows and lamps; (0, 0, 0, 0) when it leaves
// the city (the sky the wet surfaces already mix in)
// an additive glow the ray passes (a lamp's halo, a fire): its light, as the additive pass draws it
vec3 RayGlow(rayQueryEXT q) {
    vec4 tex = RayCandidateTexel(q);
    return ToLinear(tex.rgb) * tex.a * 1.6;
}

// milestone X.A.2: what the glass panes the last RayReflect passed before what it met let through (on a miss: of the
// sky), per colour
vec3 gRayPass = vec3(1.0);

vec4 RayReflect(vec3 origin, vec3 dir, float far, uint mask, out vec3 glow) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, uRayScene, gl_RayFlagsNoneEXT, mask, origin, 0.0, dir, far);
    // the glows met on the way, kept until the nearest surface is known (they come in no order); so are the glass panes
    // (milestone X.A.2: see-through, they do not end the ray but tint what lies behind them by their colour and opacity)
    vec4 glows[4] = vec4[](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
    vec4 panes[4] = vec4[](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
    int glowCount = 0, paneCount = 0;
    while (rayQueryProceedEXT(q)) {
        uint instanceFlags = rayQueryGetIntersectionInstanceShaderBindingTableRecordOffsetEXT(q, false);
        if (instanceFlags == 4u) {
            if (glowCount < 4) glows[glowCount++] = vec4(RayGlow(q), rayQueryGetIntersectionTEXT(q, false));
            continue;
        }
        uint g = RayCandidateRecord(q);
        if ((uRayGeometry[g * 3u + 1u].w & 2u) != 0u) {   // glass: lit windows and lamps end the ray as solid
            if (instanceFlags == 1u || instanceFlags == 2u) rayQueryConfirmIntersectionEXT(q);
            else if (instanceFlags == 3u) {   // a see-through neon sign: its tubes, not the clear between them
                if (RayBlocked(q)) rayQueryConfirmIntersectionEXT(q);
            } else if (paneCount < 4) {
                vec4 tex = RayCandidateTexel(q);
                float opacity = clamp(tex.a * uintBitsToFloat(uRayGeometry[g * 3u + 2u].w), 0.0, 1.0);
                panes[paneCount++] = vec4(mix(vec3(1.0), ToLinear(tex.rgb), opacity), rayQueryGetIntersectionTEXT(q, false));
            }
            continue;
        }
        if (RayBlocked(q)) rayQueryConfirmIntersectionEXT(q);
    }
    bool found = rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT;
    float nearest = found ? rayQueryGetIntersectionTEXT(q, true) : far;
    glow = vec3(0.0);
    for (int i = 0; i < glowCount; ++i)
        if (glows[i].w < nearest) glow += glows[i].rgb;
    gRayPass = vec3(1.0);
    for (int i = 0; i < paneCount; ++i)
        if (panes[i].w < nearest) gRayPass *= panes[i].rgb;
    gRayHit = 1;
    if (!found) return vec4(0.0);
    uint g = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, true) + rayQueryGetIntersectionGeometryIndexEXT(q, true));
    uvec4 a = uRayGeometry[g * 3u], b = uRayGeometry[g * 3u + 1u], c = uRayGeometry[g * 3u + 2u];
    RayIndices indices = RayIndices(a.zw);
    RayFloats vertices = RayFloats(a.xy), positions = RayFloats(c.xy);
    uint triangle = uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, true)) * 3u;
    vec2 bc = rayQueryGetIntersectionBarycentricsEXT(q, true);
    float weight[3] = float[](1.0 - bc.x - bc.y, bc.x, bc.y);
    vec2 uv = vec2(0.0);
    vec3 corner[3];
    for (uint k = 0u; k < 3u; ++k) {
        uint index = indices.i[triangle + k];
        uint at = index * b.y + b.z;
        uv += vec2(vertices.v[at], vertices.v[at + 1u]) * weight[k];
        uint p = index * c.z;
        corner[k] = vec3(positions.v[p], positions.v[p + 1u], positions.v[p + 2u]);
    }
    mat4x3 toWorld = rayQueryGetIntersectionObjectToWorldEXT(q, true);
    vec3 n = normalize(mat3(toWorld) * cross(corner[1] - corner[0], corner[2] - corner[0]));
    if (dot(n, dir) > 0.0) n = -n;
    float t = rayQueryGetIntersectionTEXT(q, true);
    vec3 hit = origin + dir * t;
    // a coarser mip the farther the hit (a mirrored texture shrinks with the distance)
    vec3 albedo = (b.w & 1u) != 0u ? vec3(0.2)
                : ToLinear(textureLod(uRayTextures[nonuniformEXT(b.x)], uv, clamp(log2(max(t, 1.0)) - 1.0, 0.0, 6.0)).rgb);
    uint flags = rayQueryGetIntersectionInstanceShaderBindingTableRecordOffsetEXT(q, true);
    gRayHit = flags == 1u ? 5 : flags == 2u ? 6 : flags == 3u ? 8
            : (b.w & 4u) != 0u ? 4 : (b.w & 2u) != 0u ? 3 : (b.w & 1u) != 0u ? 7 : 2;
    // milestone X.A.2: lit like the world - the haze between it and the mirror (mixed as the primary shading mixes it,
    // in its gamma space) and the fog of war where it stands
    vec3 hazeColor = ToLinear(uFogColor) * uLightScale * 0.75;
    float haze = HazeAt(hit, origin), explored = ExploredAt(hit);
    // lit windows and lit lamp heads glow as DrawStaticItems draws them (their emissive mix, near enough), the neon
    // signs at their texture's colour (milestone X.A.3: in the haze too, as the primary shading draws them)
    if (flags >= 1u && flags <= 3u) {
        vec3 glowing = flags == 3u ? albedo : albedo * (1.5 + 0.7 * uNight) * mix(vec3(1.0), uWindowTint, uNight);
        glowing = pow(mix(pow(glowing, vec3(1.0 / 2.2)), pow(hazeColor, vec3(1.0 / 2.2)), haze), vec3(2.2)) * explored;
        return vec4(glowing * gRayPass, 1.0);
    }
    vec3 amb = ToLinear(uAmbient) * uLightScale * uOutdoorLight;
    vec3 light = mix(amb * 0.34, amb * uSkyTint, n.y * 0.5 + 0.5);
    float nl = max(dot(n, -uSunDirection), 0.0);
    if (nl > 0.0)
        light += ToLinear(uSunColor) * uLightScale * 1.6 * uOutdoorLight * nl *
                 RayVisible(hit + n * 0.03, -uSunDirection, 2000.0, kRayShadow);
    light += RayLampsAt(hit, n);   // milestone S.5c: the street lamps' light on it too
    vec3 shaded = pow(mix(pow(max(albedo * light, vec3(0.0)), vec3(1.0 / 2.2)), pow(hazeColor, vec3(1.0 / 2.2)), haze),
                      vec3(2.2)) * explored;
    return vec4(shaded * gRayPass, 1.0);
}

// milestone S.5c: the light that comes to this point from all around (one bounce): rays spread as the surface takes
// light in (cosine-weighted about its normal); what one meets gives back its light as a reflection ray sees it (the
// sun with its shadow, the street lamps, the sky, the glows), what leaves within 60 m brings the sky's. One ray per
// pixel a frame: only while the picture is smoothed over time (uRayBounce), which averages them
vec3 RayIndirect(vec3 normal, vec3 sky) {
    vec3 origin = vWorld + normal * (0.02 + 0.0005 * length(vWorld - uEye));
    vec3 t = normalize(cross(abs(normal.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), normal));
    vec3 b = cross(normal, t);
    vec2 u = RayRandom(13);
    float r = sqrt(u.x), a = 6.2831853 * u.y;
    vec3 dir = normalize((t * cos(a) + b * sin(a)) * r + normal * sqrt(max(0.0, 1.0 - u.x)));
    vec3 glow;
    vec4 seen = RayReflect(origin, dir, 60.0, 0xFFu, glow);
    return (seen.a > 0.0 ? seen.rgb : sky * gRayPass) + glow;
}

// milestone X.A.4: where a lamp post's light sits above the post's foot (scene_items.cpp, mLamps)
const float kLampHeight = 3.8;
// 1 when nothing but the lamp's own post stands between origin and origin + dir * far. Milestone X.A.4: the post's
// top and fitting, a few decimetres under the light, hid part of the light's 12 cm from its pool (most of all from
// the metre or two round the foot): a half shadow, which the two-ray shortcut in RayLamp drew as a speckle of lit
// and dark pixels. The lamp's own post and head hide nothing of its light (as the point shadow pass leaves them out,
// DrawStaticItems): every triangle comes as a candidate (gl_RayFlagsNoOpaqueEXT), those of an instance whose post foot
// is under this lamp are passed over, the cut-outs are tested against their texture, the rest end the ray
float RayVisibleLamp(vec3 origin, vec3 dir, float far, vec3 lamp) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, uRayScene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsNoOpaqueEXT, kRayWorld | kRayMen,
                          origin, 0.0, dir, far);
    while (rayQueryProceedEXT(q)) {
        vec3 light = rayQueryGetIntersectionObjectToWorldEXT(q, false) * vec4(0.0, kLampHeight, 0.0, 1.0);
        if (dot(light - lamp, light - lamp) < 1e-4) continue;   // this lamp's own post (within a centimetre)
        if ((uRayGeometry[RayCandidateRecord(q) * 3u + 1u].w & 8u) == 0u || RayBlocked(q)) rayQueryConfirmIntersectionEXT(q);
    }
    return rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}

// a lamp of radius 12 cm seen from this point (its own switched head is left out: kRayLamps, its post too:
// RayVisibleLamp). The ray ends half a metre short of it: the light sits inside its fitting (a post's crossbar, a
// wall lamp's bracket), which would otherwise hide it from part of its own pool
// (while the picture is smoothed over time two rays to opposite points of it, two more where they disagree; else four)
float RayLampRay(vec3 origin, vec3 lamp, vec2 u) {
    float z = 1.0 - 2.0 * u.x, r = sqrt(max(0.0, 1.0 - z * z)), a = 6.2831853 * u.y;
    vec3 to = lamp + vec3(r * cos(a), z, r * sin(a)) * 0.12 - origin;
    float len = length(to);
    return RayVisibleLamp(origin, to / max(len, 1e-4), max(len - 0.5, 0.0), lamp);
}
float RayLamp(vec3 normal, vec3 lamp, float d) {
    if (RayDebug() == 2) return 1.0;
    vec3 origin = vWorld + normal * (0.02 + 0.003 * d);
    if (uRaySamples > 1.5) {
        float lit = 0.0;
        for (int i = 0; i < 4; ++i) lit += RayLampRay(origin, lamp, RayRandom(5 + i));
        return lit * 0.25;
    }
    vec2 u = RayRandom(5);
    float lit = RayLampRay(origin, lamp, u), other = RayLampRay(origin, lamp, vec2(1.0 - u.x, fract(u.y + 0.5)));
    if (lit == other) return lit;
    return (lit + other + RayLampRay(origin, lamp, RayRandom(6)) + RayLampRay(origin, lamp, RayRandom(7))) * 0.25;
}
#endif

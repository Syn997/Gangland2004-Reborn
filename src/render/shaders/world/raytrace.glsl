// SPDX-License-Identifier: GPL-3.0-or-later
// milestone S.5: shadows by ray queries against the scene (render/backend/vk/vk_raytracing.h: set 1). Only in the
// Vulkan programs made with shaders::RayTraced; the others keep their shadow maps.
#ifdef RAYTRACED
layout(set = 1, binding = 0) uniform accelerationStructureEXT uRayScene;
// per geometry three uvec4: its texture coordinates' address, its first index's address; its texture's slot, the
// floats between two vertices, the uv's place in a vertex, flags (1: no texture); its positions' address, the floats
// between two of them, -
layout(set = 1, binding = 1, std430) readonly buffer RayGeometries { uvec4 uRayGeometry[]; };
layout(set = 1, binding = 2) uniform sampler2D uRayTextures[];
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RayFloats { float v[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RayIndices { uint i[]; };
uniform float uRayFrame;     // counts the frames: each frame's rays take other points of the sun and the lamps
uniform float uRaySamples;   // rays per pixel for the sun (1 while the picture is smoothed over time)
uniform float uRayBounce;    // milestone S.5c: 1 = the ambient light traced (RayIndirect)
uniform float uSunSize;      // the sun's disc as seen: its radius in radians (the softness of the edges)
const uint kRayWorld = 1u, kRayLamps = 2u, kRayMen = 4u, kRayGlass = 8u;   // the instance masks (vk::RayScene)
const uint kRayShadow = kRayWorld | kRayLamps | kRayMen;   // what casts the sun's shadow

// a cut-out (leaves, fences, railings) lets the ray through where its texture is clear, as the shadow maps' discard
bool RayBlocked(rayQueryEXT q) {
    uint g = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) + rayQueryGetIntersectionGeometryIndexEXT(q, false));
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
    return textureLod(uRayTextures[nonuniformEXT(b.x)], uv, 0.0).a >= 0.45;
}

// 1 when nothing the mask sees stands between origin and origin + dir * far
float RayVisible(vec3 origin, vec3 dir, float far, uint mask) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, uRayScene, gl_RayFlagsTerminateOnFirstHitEXT, mask, origin, 0.0, dir, far);
    while (rayQueryProceedEXT(q))
        if (RayBlocked(q)) rayQueryConfirmIntersectionEXT(q);
    return rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}

// two numbers in 0..1 per pixel, ray and frame: interleaved gradient noise moved along the R2 sequence
vec2 RayRandom(int ray) {
    vec2 p = gl_FragCoord.xy;
    vec2 n = vec2(fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))),
                  fract(52.9829189 * fract(dot(p + vec2(47.0, 13.0), vec2(0.06711056, 0.00583715)))));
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
    uint g = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) + rayQueryGetIntersectionGeometryIndexEXT(q, false));
    uvec4 a = uRayGeometry[g * 3u], b = uRayGeometry[g * 3u + 1u];
    RayIndices indices = RayIndices(a.zw);
    RayFloats vertices = RayFloats(a.xy);
    uint triangle = uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, false)) * 3u;
    vec2 bc = rayQueryGetIntersectionBarycentricsEXT(q, false);
    float weight[3] = float[](1.0 - bc.x - bc.y, bc.x, bc.y);
    vec2 uv = vec2(0.0);
    for (uint k = 0u; k < 3u; ++k) {
        uint at = indices.i[triangle + k] * b.y + b.z;
        uv += vec2(vertices.v[at], vertices.v[at + 1u]) * weight[k];
    }
    vec4 tex = textureLod(uRayTextures[nonuniformEXT(b.x)], uv, 0.0);
    return ToLinear(tex.rgb) * tex.a * 1.6;
}

vec4 RayReflect(vec3 origin, vec3 dir, float far, uint mask, out vec3 glow) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, uRayScene, gl_RayFlagsNoneEXT, mask, origin, 0.0, dir, far);
    // the glows met on the way, kept until the nearest surface is known (they come in no order)
    vec4 glows[4] = vec4[](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));
    int glowCount = 0;
    while (rayQueryProceedEXT(q)) {
        if (rayQueryGetIntersectionInstanceShaderBindingTableRecordOffsetEXT(q, false) == 4u) {
            if (glowCount < 4) glows[glowCount++] = vec4(RayGlow(q), rayQueryGetIntersectionTEXT(q, false));
            continue;
        }
        if (RayBlocked(q)) rayQueryConfirmIntersectionEXT(q);
    }
    bool found = rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT;
    float nearest = found ? rayQueryGetIntersectionTEXT(q, true) : far;
    glow = vec3(0.0);
    for (int i = 0; i < glowCount; ++i)
        if (glows[i].w < nearest) glow += glows[i].rgb;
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
    // lit windows and lit lamp heads glow as DrawStaticItems draws them (their emissive mix, near enough)
    if (flags == 1u || flags == 2u) return vec4(albedo * (1.5 + 0.7 * uNight) * mix(vec3(1.0), uWindowTint, uNight), 1.0);
    vec3 amb = ToLinear(uAmbient) * uLightScale * uOutdoorLight;
    vec3 light = mix(amb * 0.34, amb * uSkyTint, n.y * 0.5 + 0.5);
    float nl = max(dot(n, -uSunDirection), 0.0);
    if (nl > 0.0)
        light += ToLinear(uSunColor) * uLightScale * 1.6 * uOutdoorLight * nl *
                 RayVisible(hit + n * 0.03, -uSunDirection, 2000.0, kRayShadow);
    light += RayLampsAt(hit, n);   // milestone S.5c: the street lamps' light on it too
    return vec4(albedo * light, 1.0);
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
    return (seen.a > 0.0 ? seen.rgb : sky) + glow;
}

// a lamp of radius 12 cm seen from this point (its own switched head is left out: kRayLamps). The ray ends half a
// metre short of it: the light sits inside its fitting (a post's crossbar, a wall lamp's bracket), which would
// otherwise hide it from part of its own pool
// (while the picture is smoothed over time two rays to opposite points of it, two more where they disagree; else four)
float RayLampRay(vec3 origin, vec3 lamp, vec2 u) {
    float z = 1.0 - 2.0 * u.x, r = sqrt(max(0.0, 1.0 - z * z)), a = 6.2831853 * u.y;
    vec3 to = lamp + vec3(r * cos(a), z, r * sin(a)) * 0.12 - origin;
    float len = length(to);
    return RayVisible(origin, to / max(len, 1e-4), max(len - 0.5, 0.0), kRayWorld | kRayMen);
}
float RayLamp(vec3 normal, vec3 lamp, float d) {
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

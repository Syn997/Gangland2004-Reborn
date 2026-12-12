// SPDX-License-Identifier: GPL-3.0-or-later
// milestone S.5: shadows by ray queries against the scene (render/backend/vk/vk_raytracing.h: set 1). Only in the
// Vulkan programs made with shaders::RayTraced; the others keep their shadow maps.
#ifdef RAYTRACED
layout(set = 1, binding = 0) uniform accelerationStructureEXT uRayScene;
// per geometry two uvec4: its texture coordinates' address, its first index's address; its texture's slot, the
// floats between two vertices, the uv's place in a vertex, -
layout(set = 1, binding = 1, std430) readonly buffer RayGeometries { uvec4 uRayGeometry[]; };
layout(set = 1, binding = 2) uniform sampler2D uRayTextures[];
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RayFloats { float v[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RayIndices { uint i[]; };
uniform float uRayFrame;     // counts the frames: each frame's rays take other points of the sun and the lamps
uniform float uRaySamples;   // rays per pixel for the sun (1 while the picture is smoothed over time)
uniform float uSunSize;      // the sun's disc as seen: its radius in radians (the softness of the edges)
const uint kRayWorld = 1u, kRayLamps = 2u, kRayMen = 4u;   // the instance masks (vk::RayScene)

// a cut-out (leaves, fences, railings) lets the ray through where its texture is clear, as the shadow maps' discard
bool RayBlocked(rayQueryEXT q) {
    uint g = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) + rayQueryGetIntersectionGeometryIndexEXT(q, false));
    uvec4 a = uRayGeometry[g * 2u], b = uRayGeometry[g * 2u + 1u];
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
    if (count == 1) return RayVisible(origin, RayCone(toSun, uSunSize, RayRandom(0)), 2000.0, 0xFFu);
    float turn = RayRandom(0).x;
    float lit = 0.0;
    for (int i = 0; i < count; ++i) {
        vec2 u = vec2((float(i) + 0.5) / float(count), fract(float(i) * 0.381966 + turn));   // golden angle steps
        lit += RayVisible(origin, RayCone(toSun, uSunSize, u), 2000.0, 0xFFu);
    }
    return lit / float(count);
}

// a lamp of radius 12 cm seen from this point (its own switched head is left out: kRayLamps). The ray ends half a
// metre short of it: the light sits inside its fitting (a post's crossbar, a wall lamp's bracket), which would
// otherwise hide it from part of its own pool
// (one ray while the picture is smoothed over time, else four)
float RayLamp(vec3 normal, vec3 lamp, float d) {
    vec3 origin = vWorld + normal * (0.02 + 0.003 * d);
    int count = uRaySamples > 1.5 ? 4 : 1;
    float lit = 0.0;
    for (int i = 0; i < count; ++i) {
        vec2 u = RayRandom(5 + i);
        float z = 1.0 - 2.0 * u.x, r = sqrt(max(0.0, 1.0 - z * z)), a = 6.2831853 * u.y;
        vec3 to = lamp + vec3(r * cos(a), z, r * sin(a)) * 0.12 - origin;
        float len = length(to);
        lit += RayVisible(origin, to / max(len, 1e-4), max(len - 0.5, 0.0), kRayWorld | kRayMen);
    }
    return lit / float(count);
}
#endif

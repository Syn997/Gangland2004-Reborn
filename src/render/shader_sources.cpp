// render/shader_sources.cpp - see shader_sources.h
#include "render/shader_sources.h"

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
uniform float uEmissive;
uniform float uAlphaRef;        // fragments with less alpha are discarded
uniform float uBlendMode;
uniform float uWater;           // 0 = no water, 1/2 = water layer of either flow direction
uniform float uTime;            // seconds
uniform sampler2D uExplored;    // the fog of war (Renderer::SetExploration): 0 = never seen
uniform vec4 uExploredScale;    // xy: world metres -> texture coordinates; 0 = no fog of war

out vec4 oColor;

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
    vec4 tex = texture(uTexture, water ? WaterUv() : vUv);
    if (water) tex.a = 0.6;
    if (tex.a < uAlphaRef) discard;

    vec3 normal = normalize(vNormal);
    if (!gl_FrontFacing) normal = -normal;      // the data mixes winding orders
    float diffuse = max(dot(normal, -uSunDirection), 0.0);
    float shadow = uUseShadows > 0.5 && diffuse > 0.0 ? ShadowFactor(diffuse) : 1.0;
    vec3 light = mix(uAmbient + uSunColor * diffuse * shadow, vec3(1.0), uEmissive);
    vec3 color = tex.rgb * uColor.rgb * light;

    float fog = clamp(1.0 - exp(-uFogDensity * length(vWorld - uEye)), 0.0, 1.0);
    float seen = Explored();
    if (uBlendMode > 1.5) {                     // additive: fade out in the haze instead of tinting
        oColor = vec4(tex.rgb * uColor.rgb * (1.0 - fog) * seen, tex.a * uColor.a);
        return;
    }
    oColor = vec4(mix(color, uFogColor, fog) * seen, uBlendMode > 0.5 ? tex.a * uColor.a : 1.0);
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
out vec4 oColor;
void main() {
    vec4 t = texture(uTexture, vUv);
    oColor = vec4(t.rgb * vColor.rgb, t.a * vColor.a);
}
)GLSL";

}  // namespace reborn::shaders

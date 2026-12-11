#include "world/crowd_common.glsl"
out vec2 vUv;
out vec3 vPointWorld;
void main() {
    vUv = aUv;
    vPointWorld = Turn() * Pose(0) + iPlace.xyz;
    gl_Position = uViewProj * vec4(vPointWorld, 1.0);
}

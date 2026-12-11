#include "world/crowd_common.glsl"
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uViewProj * vec4(Turn() * Pose(0) + iPlace.xyz, 1.0);
}

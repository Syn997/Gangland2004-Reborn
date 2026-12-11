#include "world/crowd_common.glsl"
// SPDX-License-Identifier: GPL-3.0-or-later
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uViewProj * vec4(Turn() * Pose(0) + iPlace.xyz, 1.0);
}

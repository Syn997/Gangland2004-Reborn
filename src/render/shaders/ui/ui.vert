#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
layout(location = 0) in vec2 aPosition;   // window pixels, origin top left
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
layout(location = 3) in float aCoverage;  // 1 = single-channel font atlas: red is the alpha
uniform vec2 uScreen;
out vec2 vUv;
out vec4 vColor;
out float vCoverage;
void main() {
    vUv = aUv;
    vColor = aColor;
    vCoverage = aCoverage;
    gl_Position = vec4(aPosition.x / uScreen.x * 2.0 - 1.0, 1.0 - aPosition.y / uScreen.y * 2.0, 0.0, 1.0);
}

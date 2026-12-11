#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
in vec2 vUv;
uniform sampler2D uTexture;
void main() {
    if (texture(uTexture, vUv).a < 0.45) discard;
}

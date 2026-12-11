#version 330 core
in vec2 vUv;
uniform sampler2D uTexture;
void main() {
    if (texture(uTexture, vUv).a < 0.45) discard;
}

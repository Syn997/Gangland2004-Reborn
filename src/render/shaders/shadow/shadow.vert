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

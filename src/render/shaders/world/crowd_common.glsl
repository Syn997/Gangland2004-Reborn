#version 330 core
// SPDX-License-Identifier: GPL-3.0-or-later
layout(location = 2) in vec2 aUv;
layout(location = 5) in vec4 iPlace;    // xyz position, w yaw (radians, Mat4::RotateY)
layout(location = 6) in vec4 iFrames;   // key frame A and B in the type's buffer, lerp A -> B, glow
layout(location = 7) in vec4 iColor;
layout(location = 8) in vec4 iBlend;    // milestone Q.4: the old animation in a crossfade - key frame C, D, lerp, its weight
layout(location = 9) in vec4 iPrevPlace;    // milestone S.2: a frame ago - position and yaw ...
layout(location = 10) in vec4 iPrevFrames;  // ... key frame A, B, lerp; w 0 = no earlier frame (as now)
uniform mat4 uViewProj;
uniform samplerBuffer uFrames;
uniform int uVertexCount;

vec3 Fetch(int frame, int offset) {
    int i = (frame * uVertexCount + gl_VertexID) * 6 + offset;
    return vec3(texelFetch(uFrames, i).r, texelFetch(uFrames, i + 1).r, texelFetch(uFrames, i + 2).r);
}

// the pose: the animation's two key frames, and while it fades in, the old one's two (all at display rate)
vec3 Pose(int offset) {
    vec3 p = mix(Fetch(int(iFrames.x + 0.5), offset), Fetch(int(iFrames.y + 0.5), offset), iFrames.z);
    if (iBlend.w > 0.0)
        p = mix(p, mix(Fetch(int(iBlend.x + 0.5), offset), Fetch(int(iBlend.y + 0.5), offset), iBlend.z), iBlend.w);
    return p;
}

// the pose a frame ago (the crossfade as now)
vec3 PrevPose(int offset) {
    if (iPrevFrames.w < 0.5) return Pose(offset);
    vec3 p = mix(Fetch(int(iPrevFrames.x + 0.5), offset), Fetch(int(iPrevFrames.y + 0.5), offset), iPrevFrames.z);
    if (iBlend.w > 0.0)
        p = mix(p, mix(Fetch(int(iBlend.x + 0.5), offset), Fetch(int(iBlend.y + 0.5), offset), iBlend.z), iBlend.w);
    return p;
}

mat3 TurnBy(float yaw) {   // = Mat4::RotateY(yaw): columns (c, 0, -s), (0, 1, 0), (s, 0, c)
    float c = cos(yaw), s = sin(yaw);
    return mat3(c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c);
}

mat3 Turn() {   // = Mat4::RotateY(yaw): columns (c, 0, -s), (0, 1, 0), (s, 0, c)
    float c = cos(iPlace.w), s = sin(iPlace.w);
    return mat3(c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c);
}

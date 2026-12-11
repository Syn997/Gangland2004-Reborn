#version 400 core
// SPDX-License-Identifier: GPL-3.0-or-later
// Milestone S.2: temporal anti-aliasing (the modern look). Every frame the camera is moved by less than a pixel (a
// Halton sequence, Renderer::Draw); this pass blends the new picture into the history of the earlier ones:
//   * the history is fetched where this point was a frame ago - the velocity buffer (the world's shaders write it),
//     taken from the nearest of the 3 x 3 neighbours, so edges carry their own motion
//   * it is fetched with a Catmull-Rom filter (sharper than bilinear: no blur building up while the camera moves)
//   * it is clipped to the colours around this pixel now (YCoCg, mean +- the standard deviation): what was there
//     before but is gone now - a man walked away, a door opened - cannot leave a ghost
//   * about a tenth of the new frame goes in; more where the history is far off or new (just off the screen)
// The pictures are the composite's (tone mapped, gamma), so the blend weighs as the eye does.
in vec2 vUv;
uniform sampler2D uCurrent;    // this frame, composited
uniform sampler2D uHistory;    // the last frame's result
uniform sampler2D uVelocity;   // now - then, texture coordinates
uniform sampler2D uDepth;      // this frame's
uniform vec4 uTexel;           // 1 / width, 1 / height, width, height
uniform float uReset;          // 1: no history (first frame, a new level, the size changed)
out vec4 oColor;

vec3 ToYCoCg(vec3 c) {
    return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)), dot(c, vec3(-0.25, 0.5, -0.25)));
}
vec3 FromYCoCg(vec3 c) { return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }

// Catmull-Rom from 5 bilinear taps (the corners of the 4 x 4 do not matter much)
vec3 History(vec2 uv) {
    vec2 position = uv * uTexel.zw;
    vec2 centre = floor(position - 0.5) + 0.5;
    vec2 f = position - centre;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 tc0 = (centre - 1.0) * uTexel.xy, tc3 = (centre + 2.0) * uTexel.xy;
    vec2 tc12 = (centre + w2 / w12) * uTexel.xy;
    vec3 c = texture(uHistory, vec2(tc12.x, tc0.y)).rgb * (w12.x * w0.y) +
             texture(uHistory, vec2(tc0.x, tc12.y)).rgb * (w0.x * w12.y) +
             texture(uHistory, vec2(tc12.x, tc12.y)).rgb * (w12.x * w12.y) +
             texture(uHistory, vec2(tc3.x, tc12.y)).rgb * (w3.x * w12.y) +
             texture(uHistory, vec2(tc12.x, tc3.y)).rgb * (w12.x * w3.y);
    float weight = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(c / weight, vec3(0.0));
}

// pulls the history towards the box's centre until it is inside (Playdead / Salvi)
vec3 ClipToBox(vec3 history, vec3 lo, vec3 hi) {
    vec3 centre = 0.5 * (hi + lo), extent = 0.5 * (hi - lo) + 1e-4;
    vec3 offset = history - centre;
    vec3 units = abs(offset / extent);
    float most = max(units.x, max(units.y, units.z));
    return most > 1.0 ? centre + offset / most : history;
}

void main() {
    vec3 current = texture(uCurrent, vUv).rgb;
    if (uReset > 0.5) {
        oColor = vec4(current, 1.0);
        return;
    }
    // the neighbourhood now: its colours (for the clip) and its nearest point (for the motion)
    vec3 m1 = vec3(0.0), m2 = vec3(0.0);
    float nearest = 2.0;
    vec2 nearestUv = vUv;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 uv = vUv + vec2(x, y) * uTexel.xy;
            vec3 c = ToYCoCg(texture(uCurrent, uv).rgb);
            m1 += c;
            m2 += c * c;
            float d = texture(uDepth, uv).r;
            if (d < nearest) {
                nearest = d;
                nearestUv = uv;
            }
        }
    vec3 mean = m1 / 9.0;
    vec3 deviation = sqrt(max(m2 / 9.0 - mean * mean, 0.0));
    vec2 velocity = texture(uVelocity, nearestUv).rg;
    vec2 before = vUv - velocity;
    if (any(lessThan(before, vec2(0.0))) || any(greaterThan(before, vec2(1.0)))) {
        oColor = vec4(current, 1.0);   // came into view this frame
        return;
    }
    vec3 history = ToYCoCg(History(before));
    // a moving picture keeps a tighter box (less smearing), a still one a wider one (less flicker)
    float moving = clamp(length(velocity * uTexel.zw) * 0.5, 0.0, 1.0);
    float gamma = mix(1.25, 0.85, moving);
    vec3 clipped = ClipToBox(history, mean - deviation * gamma, mean + deviation * gamma);
    // the new frame's share: a tenth; more while moving (a sharper picture) and where the history had to be clipped far
    float clipDistance = length(clipped - history) / max(mean.x, 0.05);
    float share = clamp(0.1 + 0.15 * moving + 0.5 * clipDistance, 0.1, 1.0);
    // luminance weights (Karis): a bright pixel blinking in and out does not flicker
    vec3 now = ToYCoCg(current);
    float wNow = share / (1.0 + now.x), wThen = (1.0 - share) / (1.0 + clipped.x);
    vec3 result = (now * wNow + clipped * wThen) / (wNow + wThen);
    oColor = vec4(max(FromYCoCg(result), vec3(0.0)), 1.0);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// render/scene/scene_types.cpp - see scene_types.h
#include "render/scene/scene_types.h"

#include <algorithm>
#include <cmath>

namespace reborn {

MorphSample SampleMorph(const MorphAnimation& anim, float animTime) {
    MorphSample sample;
    const std::vector<float>& times = anim.keyTimes;
    const size_t frameCount = times.size();
    if (frameCount < 2) return sample;

    // normalised time within the animation (looping wraps, one-shots hold the last frame)
    float t = animTime / std::max(0.01f, anim.duration);
    t = anim.looping ? t - std::floor(t) : std::clamp(t, 0.f, 1.f);

    sample.frameA = frameCount - 1;
    for (size_t i = 0; i + 1 < frameCount; ++i)
        if (t >= times[i] && t < times[i + 1]) {
            sample.frameA = i;
            break;
        }
    sample.frameB = sample.frameA + 1 < frameCount ? sample.frameA + 1 : (anim.looping ? 0 : sample.frameA);
    const float ta = times[sample.frameA], tb = sample.frameB > sample.frameA ? times[sample.frameB] : 1.f;
    sample.lerp = tb > ta ? std::clamp((t - ta) / (tb - ta), 0.f, 1.f) : 0.f;
    return sample;
}

}  // namespace reborn

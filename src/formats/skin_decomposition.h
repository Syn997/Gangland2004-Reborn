// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  formats/skin_decomposition.h - Bones and weights recovered from vertex animation (milestone V.1)
// =====================================================================================================
//  The original's people are vertex animated (formats/vta_animation.h): every key frame stores every
//  position, there are no bones. The animations were made with a skeleton and baked, so a skeleton can
//  be computed back: rigid bones (one rotation and translation per bone and key frame) and weights (each
//  position follows up to 4 bones, summing to 1) such that skinning the rest pose reproduces every key
//  frame. This is "smooth skinning decomposition with rigid bones" (Le & Deng, SIGGRAPH Asia 2012):
//
//      1. start: k-means over the positions' paths, then rigid k-means (each position to the bone whose
//         rigid motion predicts it best); a rigid fit (Kabsch, 3 x 3 Jacobi SVD) per bone and frame
//      2. alternate: weights (per position the best of up to 4 among its nearest bones, non-negative,
//         sum 1), bones (per bone and frame the weighted rigid fit of what the others leave) and the rest
//         pose (a position the model has elsewhere than the animations' rig had it is moved)
//      3. while the error is above the target, split the bone with the largest error and repeat 2
//      4. a hierarchy for the export: the minimum spanning tree over how rigidly two bones' joint holds
//
//  Steps 1 - 3 run on every `frameStep`-th frame; the bones of all frames are solved once at the end.
//  Deterministic (fixed seeds, no threads that change the result). No engine dependencies.
//
//      RecoveredSkin skin;
//      DecomposeSkin(rest, positions, keyFrames, SkinOptions(), skin);
//      // pose of bone b in frame f: skin.poses[f * skin.bones.size() + b]
// =====================================================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace reborn {

struct SkinBone {
    int parent = -1;                  // -1: the root
    float restPosition[3] = {0, 0, 0};   // joint (with the parent; the root: its centre), model space, rest pose
};

/// Rigid transform of one bone in one key frame: rest-pose model space to the frame's model space.
struct SkinPose {
    float rotation[4] = {0, 0, 0, 1};   // quaternion x, y, z, w
    float translation[3] = {0, 0, 0};
};

struct SkinOptions {
    int bones = 24;                // to start with
    int maxBones = 64;
    float targetRms = 0.004f;      // metres; more bones are added while the error is above
    float targetMax = 0.025f;      // ... or the worst position in the worst sampled frame is further off
    int frameStep = 4;             // steps 1 - 3 on every n-th frame
    int maxRounds = 20;            // of step 2
    uint32_t seed = 12345;
    /// Groups of positions that move rigidly with a bone of their own (weight 1), e.g. the hand sockets; their bones
    /// come first (bone g = group g) and move nothing else.
    std::vector<std::vector<uint32_t>> rigidGroups;
};

struct RecoveredSkin {
    /// The rest pose the bones fit (positions x 3): the given one, except where a position was not where the
    /// animations' rig had it (then moved; up to 18 cm in the original's models). Skin this one.
    std::vector<float> rest;
    std::vector<SkinBone> bones;
    std::vector<uint8_t> boneIndex;    // positions x 4
    std::vector<float> boneWeight;     // positions x 4, sum 1 (unused slots weight 0)
    std::vector<SkinPose> poses;       // key frames x bones (in the order the frames were given)
    std::vector<int> groupBone;        // the bone of each of SkinOptions::rigidGroups (0, 1, ...)
    float rmsError = 0, maxError = 0;  // metres, over every position and key frame
    size_t worstPosition = 0;          // where maxError is
    std::vector<float> positionRms;    // per position, over all frames (metres)
    std::vector<float> positionMax;    // per position, its worst frame (metres)
};

/// `rest`: positions x 3 floats; `keyFrames`: each positions x 3 floats. False if there is nothing to fit.
bool DecomposeSkin(const float* rest, size_t positions, const std::vector<const float*>& keyFrames,
                   const SkinOptions& options, RecoveredSkin& out);

/// Skins `rest` (positions x 3, normally skin.rest) with the skin's pose of key frame `frame`, into `out`.
void ApplySkin(const RecoveredSkin& skin, const float* rest, size_t positions, size_t frame, float* out);

/// The rigid transform that best moves `rest` onto `target` (both positions x 3; only `indices` are used): Kabsch.
SkinPose FitRigidPose(const float* rest, const float* target, const uint32_t* indices, size_t count);

/// 3 x 4 matrix (row-major rotation | translation) of a pose.
void SkinPoseMatrix(const SkinPose& pose, float out[12]);

}  // namespace reborn

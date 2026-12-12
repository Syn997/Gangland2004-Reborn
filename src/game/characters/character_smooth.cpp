// SPDX-License-Identifier: GPL-3.0-or-later
// game/characters/character_smooth.cpp - see character_smooth.h
#include "game/characters/character_smooth.h"

#include "formats/mmo_model.h"
#include "formats/vta_animation.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace reborn {

namespace {

/// How often the control points are corrected so that the step puts the model's vertices back where the file has
/// them. The step keeps at least 0.44 of any shape of the mesh, so each round leaves at most 0.56 of the error.
constexpr int kFitRounds = 6;

struct BuildEdge {
    uint32_t a = 0, b = 0;            // stored positions, a < b
    uint32_t opposite[2] = {0, 0};    // the third corner of its first two triangles
    int faces = 0;
};

}  // namespace

bool MeshSmoother::Build(const MmoLayer& rest, const CloneMap& clones, const std::vector<bool>& fixedMaterial,
                         bool subdivide) {
    *this = MeshSmoother();
    const size_t vertexCount = rest.vertices.size();
    if (clones.ExpandedCount() != vertexCount) return false;
    mUnique = clones.counts.size();
    mPositionOf.reserve(vertexCount * 4);
    for (size_t unique = 0; unique < mUnique; ++unique)
        for (int c = 0; c < clones.counts[unique]; ++c) mPositionOf.push_back((uint32_t)unique);
    mUvs.reserve(vertexCount * 8);
    for (const MmoVertex& v : rest.vertices) mUvs.insert(mUvs.end(), {v.uv[0], v.uv[1]});
    mVertexRules.assign(mUnique, VertexRule());

    // triangles that are split: not of a fixed material, three different positions
    auto splits = [&](const MmoFace& f) {
        if (!subdivide) return false;
        if (f.material < fixedMaterial.size() && fixedMaterial[f.material]) return false;
        for (uint16_t index : f.index)
            if (index >= vertexCount) return false;
        const uint32_t p[3] = {mPositionOf[f.index[0]], mPositionOf[f.index[1]], mPositionOf[f.index[2]]};
        return p[0] != p[1] && p[1] != p[2] && p[0] != p[2];
    };

    // --- the edges of the split triangles, by position
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> edgeOf;
    std::vector<BuildEdge> edges;
    for (const MmoFace& f : rest.faces) {
        if (!splits(f)) continue;
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = mPositionOf[f.index[k]], b = mPositionOf[f.index[(k + 1) % 3]];
            const uint32_t third = mPositionOf[f.index[(k + 2) % 3]];
            const auto key = std::make_pair(std::min(a, b), std::max(a, b));
            auto it = edgeOf.find(key);
            if (it == edgeOf.end()) {
                it = edgeOf.emplace(key, (uint32_t)edges.size()).first;
                edges.push_back({key.first, key.second, {third, third}, 0});
            }
            BuildEdge& e = edges[it->second];
            if (e.faces < 2) e.opposite[e.faces] = third;
            ++e.faces;
        }
    }
    mEdges.reserve(edges.size());
    for (const BuildEdge& e : edges) mEdges.push_back({e.a, e.b, e.opposite[0], e.opposite[1], e.faces == 2});

    // --- where the control points go: inside a surface towards the ring around them, on a crease (two sharp
    //     edges) along it, anything else stays
    std::vector<std::vector<uint32_t>> ring(mUnique), sharp(mUnique);
    for (const BuildEdge& e : edges) {
        ring[e.a].push_back(e.b);
        ring[e.b].push_back(e.a);
        if (e.faces != 2) {
            sharp[e.a].push_back(e.b);
            sharp[e.b].push_back(e.a);
        }
    }
    for (size_t u = 0; u < mUnique; ++u) {
        VertexRule& rule = mVertexRules[u];
        const std::vector<uint32_t>* neighbours = nullptr;
        if (sharp[u].empty() && ring[u].size() >= 3) {
            const float n = (float)ring[u].size();
            rule.other = ring[u].size() == 3 ? 3.f / 16.f : 3.f / (8.f * n);   // Warren's weights
            rule.self = 1.f - n * rule.other;
            neighbours = &ring[u];
        } else if (sharp[u].size() == 2) {
            rule.self = 0.75f;
            rule.other = 0.125f;
            neighbours = &sharp[u];
        }
        if (!neighbours) continue;
        rule.firstNeighbour = (uint32_t)mNeighbours.size();
        rule.neighbours = (uint32_t)neighbours->size();
        mNeighbours.insert(mNeighbours.end(), neighbours->begin(), neighbours->end());
    }

    // --- the triangles: a split one becomes four, with a new vertex per edge and pair of model vertices (the
    //     two sides of a seam in the texture get their own, at the same position)
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> middleOf;
    auto middle = [&](uint32_t a, uint32_t b) {
        const auto key = std::make_pair(std::min(a, b), std::max(a, b));
        auto it = middleOf.find(key);
        if (it != middleOf.end()) return it->second;
        const uint32_t pa = mPositionOf[a], pb = mPositionOf[b];
        const uint32_t index = (uint32_t)mPositionOf.size();
        mPositionOf.push_back((uint32_t)mUnique + edgeOf.at(std::make_pair(std::min(pa, pb), std::max(pa, pb))));
        mUvs.push_back((mUvs[a * 2] + mUvs[b * 2]) * 0.5f);
        mUvs.push_back((mUvs[a * 2 + 1] + mUvs[b * 2 + 1]) * 0.5f);
        middleOf.emplace(key, index);
        return index;
    };
    mFaces.reserve(rest.faces.size() * 4);
    for (const MmoFace& f : rest.faces) {
        const uint32_t a = f.index[0], b = f.index[1], c = f.index[2];
        if (a >= vertexCount || b >= vertexCount || c >= vertexCount) continue;
        if (!splits(f)) {
            mFaces.push_back({f.material, {a, b, c}});
            continue;
        }
        const uint32_t ab = middle(a, b), bc = middle(b, c), ca = middle(c, a);
        mFaces.push_back({f.material, {a, ab, ca}});
        mFaces.push_back({f.material, {ab, b, bc}});
        mFaces.push_back({f.material, {ca, bc, c}});
        mFaces.push_back({f.material, {ab, bc, ca}});
    }
    return true;
}

void MeshSmoother::Apply(const float* unique, float* positions, float* normals) const {
    const size_t pointCount = mUnique + mEdges.size();
    std::vector<float> points(pointCount * 3);   // the stored positions, then the edges' new points

    if (mEdges.empty()) {
        std::copy(unique, unique + mUnique * 3, points.begin());
    } else {
        // the step of one control point
        auto stepped = [&](const std::vector<float>& control, size_t u, float out[3]) {
            const VertexRule& rule = mVertexRules[u];
            float sum[3] = {0, 0, 0};
            for (uint32_t i = 0; i < rule.neighbours; ++i) {
                const float* n = &control[mNeighbours[rule.firstNeighbour + i] * 3];
                sum[0] += n[0], sum[1] += n[1], sum[2] += n[2];
            }
            for (int k = 0; k < 3; ++k) out[k] = rule.self * control[u * 3 + k] + rule.other * sum[k];
        };
        // control points whose step gives the stored positions
        std::vector<float> control(unique, unique + mUnique * 3), next(mUnique * 3);
        float p[3];
        for (int round = 0; round < kFitRounds; ++round) {
            for (size_t u = 0; u < mUnique; ++u) {
                stepped(control, u, p);
                for (int k = 0; k < 3; ++k) next[u * 3 + k] = control[u * 3 + k] + unique[u * 3 + k] - p[k];
            }
            control.swap(next);
        }
        for (size_t u = 0; u < mUnique; ++u) stepped(control, u, &points[u * 3]);
        for (size_t e = 0; e < mEdges.size(); ++e) {
            const EdgeRule& edge = mEdges[e];
            const float* a = &control[edge.a * 3];
            const float* b = &control[edge.b * 3];
            float* out = &points[(mUnique + e) * 3];
            if (edge.smooth) {
                const float* c = &control[edge.c * 3];
                const float* d = &control[edge.d * 3];
                for (int k = 0; k < 3; ++k) out[k] = 0.375f * (a[k] + b[k]) + 0.125f * (c[k] + d[k]);
            } else {
                for (int k = 0; k < 3; ++k) out[k] = 0.5f * (a[k] + b[k]);
            }
        }
    }

    // normals: the triangles' (their size counts) summed per point
    std::vector<float> pointNormals(pointCount * 3, 0.f);
    for (const Face& f : mFaces) {
        const uint32_t i[3] = {mPositionOf[f.index[0]], mPositionOf[f.index[1]], mPositionOf[f.index[2]]};
        const float* a = &points[i[0] * 3];
        const float* b = &points[i[1] * 3];
        const float* c = &points[i[2] * 3];
        const float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const float e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        for (uint32_t point : i)
            for (int k = 0; k < 3; ++k) pointNormals[point * 3 + k] += n[k];
    }
    for (size_t point = 0; point < pointCount; ++point) {
        float* n = &pointNormals[point * 3];
        const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (length > 1e-12f)
            for (int k = 0; k < 3; ++k) n[k] /= length;
    }
    for (size_t v = 0; v < mPositionOf.size(); ++v) {
        std::copy_n(&points[mPositionOf[v] * 3], 3, positions + v * 3);
        std::copy_n(&pointNormals[mPositionOf[v] * 3], 3, normals + v * 3);
    }
}

}  // namespace reborn

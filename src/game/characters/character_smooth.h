// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/characters/character_smooth.h - Rounder character meshes: one step of subdivision when loading
// =====================================================================================================
//  The original's people have 300 - 850 vertices: caps, shoulders and arms show their corners on a
//  modern screen. They are vertex animated (formats/vta_animation.h), so a finer mesh needs every key
//  frame made finer too. MeshSmoother does that: it is built once from the model (which vertices share
//  a position, which triangles meet) and then turns the stored positions of any key frame into the
//  positions and normals of a mesh with four times the triangles.
//
//  The surface is a Loop subdivision surface that passes through the model's own vertices: a plain
//  Loop step pulls every vertex towards its neighbours (a six-sided arm gets a sixth thinner), so the
//  step runs on control points moved outwards until the model's vertices land where the file has them.
//  Edges with one triangle or more than two (open borders, two-sided flaps) and edges where the model
//  has a sharp angle (a briefcase, a brim) stay creases; triangles of fixed materials (the hand sockets,
//  character_library.h) are neither split nor moved.
//
//  The model's vertices keep their indices; the new ones (one per edge and pair of texture
//  coordinates) follow them. With `subdivide` off it gives the model as it is, with the same normals.
//
//      MeshSmoother smoother;
//      smoother.Build(rest, clones, fixedMaterial, true);
//      smoother.Apply(frame.positions.data(), positions.data(), normals.data());
// =====================================================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace reborn {

struct CloneMap;
struct MmoLayer;

class MeshSmoother {
public:
    struct Face {
        uint32_t material;
        uint32_t index[3];
    };

    /// `fixedMaterial[m]`: triangles of material m stay as they are. False if the clone map does not fit the model.
    bool Build(const MmoLayer& rest, const CloneMap& clones, const std::vector<bool>& fixedMaterial, bool subdivide);

    size_t VertexCount() const { return mPositionOf.size(); }
    /// Stored positions a key frame must have (the clone map's).
    size_t UniqueCount() const { return mUnique; }
    const std::vector<float>& Uvs() const { return mUvs; }       // 2 floats a vertex
    const std::vector<Face>& Faces() const { return mFaces; }

    /// One key frame: `unique` = UniqueCount() x 3 floats as stored; `positions` and `normals` get
    /// VertexCount() x 3 floats (normals smooth over everything that shares a position, as the original's).
    void Apply(const float* unique, float* positions, float* normals) const;

private:
    /// Where a control point goes in the step: self x itself + other x the sum of its neighbours.
    struct VertexRule {
        float self = 1, other = 0;
        uint32_t firstNeighbour = 0, neighbours = 0;   // in mNeighbours
    };
    /// The new point on an edge a-b: on a smooth one 3/8 (a + b) + 1/8 (c + d) (c, d: the third corners of its
    /// two triangles), on a crease the middle.
    struct EdgeRule {
        uint32_t a = 0, b = 0, c = 0, d = 0;
        bool smooth = false;
    };

    size_t mUnique = 0;
    std::vector<VertexRule> mVertexRules;   // per stored position
    std::vector<uint32_t> mNeighbours;
    std::vector<EdgeRule> mEdges;
    std::vector<uint32_t> mPositionOf;      // per vertex: a stored position, or mUnique + an edge
    std::vector<float> mUvs;
    std::vector<Face> mFaces;
};

}  // namespace reborn

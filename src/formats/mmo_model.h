// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  formats/mmo_model.h - MMO model files ("MMO1"), used for everything static in the game
// =====================================================================================================
//  An MMO is a list of materials plus named layers of triangles. Layer names carry meaning:
//  "object" is the visible mesh, "collision", "path", "shadow" ... are gameplay helpers, buildings
//  have "wall0".."wall19" facade variants, cars "day"/"night"/"frontwheelleft" ... (docs/formats.md).
//
//  The file stores no normals; like the original loader we sum the face normals of every vertex.
//
//      MmoModel model;
//      std::string error;
//      if (model.Parse(bytes.data(), bytes.size(), &error))
//          if (const MmoLayer* mesh = model.FindLayer("object")) ...
// =====================================================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

struct MmoMaterial {
    std::string name;
    float diffuse[3] = {1, 1, 1};
    float alpha = 1.f;
    float unknown[5] = {};    // stored by the file, meaning not yet known
    std::string texture;      // as stored (ends in ".tga"); the game ships ".dds" with the same name
};

struct MmoVertex {
    float pos[3];
    float normal[3];          // computed when loading
    float uv[2];
};

struct MmoFace {
    uint32_t material;        // index into MmoModel::materials
    uint16_t index[3];        // vertex indices within the layer
};

struct MmoLayer {
    std::string name;
    std::vector<MmoVertex> vertices;
    std::vector<MmoFace> faces;
};

struct MmoModel {
    std::vector<MmoMaterial> materials;
    std::vector<MmoLayer> layers;
    float boundsMin[3] = {0, 0, 0};
    float boundsMax[3] = {0, 0, 0};

    bool Parse(const uint8_t* data, size_t size, std::string* error = nullptr);
    const MmoLayer* FindLayer(const std::string& name) const;
};

/// True for layers that hold gameplay data (collision, walk paths, shadow volumes, editor markers ...)
/// rather than visible geometry.
bool IsHelperLayer(const std::string& layerName);

}  // namespace reborn

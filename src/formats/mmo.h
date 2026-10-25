// Gangland Reborn - MMO model format ("MMO1"), see docs/formats.md
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gl
{

    struct MmoMaterial
    {
        std::string name;
        float diffuse[3] = {1, 1, 1};
        float alpha = 1.f;
        float extra[5] = {}; // stored but not yet interpreted
        std::string texture; // as stored (".tga"); textures ship as .dds
    };

    struct MmoVertex
    {
        float pos[3];
        float normal[3]; // computed at load time from faces
        float uv[2];
    };

    struct MmoFace
    {
        uint32_t material;
        uint16_t idx[3];
    };

    struct MmoLayer
    {
        std::string name; // "object", "shadow", "collision 0", "wall5", ...
        std::vector<MmoVertex> verts;
        std::vector<MmoFace> faces;
    };

    struct MmoModel
    {
        std::vector<MmoMaterial> materials;
        std::vector<MmoLayer> layers;
        float bmin[3] = {0, 0, 0}, bmax[3] = {0, 0, 0};

        bool Parse(const uint8_t *data, size_t size, std::string *err = nullptr);
        const MmoLayer *FindLayer(const std::string &name) const;
    };

    // Layers that carry gameplay data rather than visible geometry.
    bool MmoLayerIsHelper(const std::string &layerName);

} // namespace gl

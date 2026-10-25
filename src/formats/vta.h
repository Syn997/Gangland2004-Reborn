// Gangland Reborn - VTA vertex animation (characters), see docs/formats.md
//   f32 scale
//   frames until EOF: { u32 frameNumber; f32 time (0..1); u32 n; n x i16 x,y,z (* scale) }
// Positions are de-duplicated: the model's clone file (.mmc: u32 n; n x u8 count) says how many
// consecutive model vertices share each animated position.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gl
{

    struct VtaFrame
    {
        uint32_t number = 0;
        float time = 0;
        std::vector<float> pos; // n * 3 (unique positions)
    };

    struct VtaAnim
    {
        float scale = 1;
        std::vector<VtaFrame> frames;
        bool Parse(const uint8_t *data, size_t size);
    };

    struct CloneMap
    {
        std::vector<uint8_t> counts; // per unique position
        bool Parse(const uint8_t *data, size_t size);
        size_t ExpandedCount() const
        {
            size_t n = 0;
            for (auto c : counts)
                n += c;
            return n;
        }
    };

} // namespace gl

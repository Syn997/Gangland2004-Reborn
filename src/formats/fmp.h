// Gangland Reborn - FMP tile map ("FWMP"), see docs/formats.md
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gl
{

    struct FmpObject
    {                         // object placed on a street tile (ground tile or accessory)
        int32_t id = -1;      // global tile-object id: (catalogue * 1000) + ini section number
        float dx = 0, dz = 0; // offset from tile centre (metres)
        float rot = 0;        // yaw (radians)
    };

    struct FmpAttachment
    { // object attached to a building (signs, fire stairs, ...)
        int32_t id = -1;
        float params[4] = {};  // editor placement values
        float matrix[16] = {}; // world transform (column-major, translation in [12..14])
    };

    struct FmpTile
    {
        int32_t cls = 0; // 0 = street tile, 1 = building tile
        int32_t tx = 0, ty = 0;
        int32_t rotation = 0;             // quarter turns (building tiles)
        float x = 0, z = 0;               // world centre of tile (x, z), metres
        float height = 0;                 // ground height (y)
        int32_t ownerX = -1, ownerY = -1; // building tiles: anchor tile of the building (-1 = this is the anchor)
        struct Helper
        {
            int32_t a, b, c;
        };
        std::vector<Helper> helpers;
        int32_t extra = 0;

        // street tile
        std::vector<FmpObject> objects;

        // building tile (anchor only carries the building)
        int32_t bparams[4] = {}; // editor values (meaning partly known)
        float topOffset = 0;     // height where the generated upper floors start (m)
        int32_t buildingId = -1; // section in maps/tileobjects/buildings.ini
        int32_t top[7] = {};     // TopGenerator settings (top wall id, floors, roof, windows, stairs, ...)
        std::vector<FmpAttachment> attachments;
        uint16_t tail[5] = {};
    };

    struct FmpHelperLayer
    { // StartingPosition, ChiefOfPolice, ... (kept raw for now)
        std::string name;
        std::vector<uint8_t> raw;
    };

    struct FmpMap
    {
        std::string iniPath; // editor-side ini the map was built with
        int32_t width = 0, height = 0;
        std::vector<FmpTile> tiles;      // row-major, index = ty * width + tx
        std::vector<uint8_t> helperData; // trailing helper section (start positions etc.), raw

        bool Parse(const uint8_t *data, size_t size, std::string *err = nullptr);
        const FmpTile *At(int tx, int ty) const
        {
            if (tx < 0 || ty < 0 || tx >= width || ty >= height)
                return nullptr;
            return &tiles[(size_t)ty * width + tx];
        }
    };

} // namespace gl

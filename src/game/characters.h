// Gangland Reborn - character types (data/characters/**/character.ini) with their animations.
#pragma once
#include "core/mathx.h"
#include "render/gl.h"
#include "render/resources.h"
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gl
{

    struct CharAnimState
    {
        std::string name, file;
        GLuint vbo = 0;           // frames x vertices x {pos[3], normal[3]}
        std::vector<float> times; // normalised key times (0..1)
        std::vector<int> numbers; // original frame numbers
        float fps = 25.f;
        int startFrame = 0;
        bool looping = true;
        float Duration() const { return numbers.empty() ? 1.f : std::max(1, numbers.back()) / std::max(1.f, fps); }
    };

    struct CharBatch
    {
        uint32_t first, count;
        int material;
    };

    class CharacterType
    {
    public:
        std::string id, name, dir;
        int numTextures = 1, numPoorTextures = 0;
        GLuint vao = 0, uvVbo = 0, ibo = 0;
        size_t vertexCount = 0;
        std::vector<CharBatch> batches;
        std::vector<std::string> materialTextures; // as stored in the model
        std::vector<bool> materialHidden;          // sockets etc.
        std::map<std::string, CharAnimState> states;
        float height = 1.8f;

        bool Load(const std::string &id, const std::string &name, const std::string &dir);
        const CharAnimState *State(const std::string &s) const;
        // texture for material m in skin variant v (-1 = base texture); poor = poor clothing set
        std::string SkinTexture(int material, int variant, bool poor) const;
    };

    class CharacterLibrary
    {
    public:
        bool Init();                               // reads data/characters/characters.ini
        CharacterType *Get(const std::string &id); // loads on first use, e.g. "CIVILIAN_FEMALE", "HERO"
        std::vector<std::string> Ids() const;

    private:
        std::map<std::string, std::pair<std::string, std::string>> mIndex; // id -> (name, dir)
        std::map<std::string, std::unique_ptr<CharacterType>> mTypes;
    };

    CharacterLibrary &GetCharacters();

    // One character to draw this frame.
    struct CharacterDraw
    {
        CharacterType *type = nullptr;
        const CharAnimState *state = nullptr;
        float animTime = 0; // seconds into the state
        Vec3 pos;
        float yaw = 0; // radians, 0 = facing +X
        int skin = 0;
        bool poor = false;
        Vec3 tint{1, 1, 1};
        float highlight = 0; // selection glow
    };

} // namespace gl

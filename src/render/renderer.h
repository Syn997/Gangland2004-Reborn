// Gangland Reborn - world renderer (forward lighting, sun shadow map, day/night)
#pragma once
#include "game/characters.h"
#include "game/level.h"
#include "render/camera.h"
#include "render/resources.h"
#include <memory>
#include <vector>

namespace gl
{

    struct RenderSettings
    {
        float hour = 12.f;
        bool shadows = true;
        bool showHelpers = false;
        bool showInteriors = false; // the original only opens buildings when units are inside
        float time = 0.f;           // seconds, drives water animation
    };

    // A model drawn with its own transform this frame (vehicles, props, weapons).
    struct DynamicDraw
    {
        const GpuModel *model = nullptr;
        std::vector<const GpuLayer *> layers;
        Mat4 world = Mat4::Identity();
        int blend = 0; // 0 opaque, 1 alpha, 2 additive
        float emissive = 0;
        Vec3 tint{1, 1, 1};
    };

    class Renderer
    {
    public:
        // filled by the game mode every frame
        std::vector<CharacterDraw> characters;
        std::vector<DynamicDraw> dynamics;

        bool Init();
        void SetLevel(const Level *level); // resolves models/textures for all instances
        void Draw(const RtsCamera &cam, int width, int height, const RenderSettings &s);
        size_t DrawCalls() const { return mDrawCalls; }
        TextureCache &Textures() { return *mTex; }
        ModelCache &Models() { return *mModels; }

    private:
        struct Item
        {
            const GpuModel *model;
            std::vector<const GpuLayer *> layers;
            Mat4 world;
            bool nightOnly, dayOnly;
            int blend;
            Vec3 centre;
        };
        void BuildItems(const RenderSettings &s);
        void DrawItems(bool shadowPass, bool night, GLint locModel, GLint locColor, bool alphaPass);

        std::unique_ptr<TextureCache> mTex;
        std::unique_ptr<ModelCache> mModels;
        const Level *mLevel = nullptr;
        std::vector<Item> mItems;
        bool mItemsInteriors = true, mItemsHelpers = false;
        void DrawCharacters(bool shadowPass, GLuint prog);
        void DrawDynamics(bool shadowPass, bool night, GLuint prog, int blend);
        GLuint mProg = 0, mShadowProg = 0, mCharProg = 0, mCharShadowProg = 0;
        GLuint mShadowFbo = 0, mShadowTex = 0;
        int mShadowSize = 4096;
        size_t mDrawCalls = 0;
    };

} // namespace gl

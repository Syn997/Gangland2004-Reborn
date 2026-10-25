// Gangland Reborn - 2D UI: images from the game's user_interface archive, MMF bitmap fonts,
// simple immediate-mode widgets on a 1024x768 virtual canvas (like the original menus).
#pragma once
#include "render/gl.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gl
{

    struct UiImage
    {
        GLuint tex = 0;
        int w = 0, h = 0;
    };

    struct UiFont
    {
        struct Glyph
        {
            float u0, v0, u1, v1, advance;
        };
        GLuint tex = 0;
        int texW = 0, texH = 0;
        float size = 0;
        Glyph glyphs[256];
        bool Load(const std::string &vfsPath);
    };

    struct UiColor
    {
        float r = 1, g = 1, b = 1, a = 1;
    };

    class Ui
    {
    public:
        static constexpr float kW = 1024.f, kH = 768.f;
        bool Init();
        void Begin(int windowW, int windowH, int mouseX, int mouseY, bool mouseDown, bool mouseClicked);
        void End();

        const UiImage *Image(const std::string &vfsPath);
        // colour from one image, alpha from the luminance of another (the game's logo + glow mask)
        const UiImage *ImageMasked(const std::string &colorPath, const std::string &maskPath);
        void SetAdditive(bool on);
        UiFont *Font(const std::string &face, int size); // face e.g. "impact"; picks nearest available size

        // drawing in virtual coordinates
        void Rect(float x, float y, float w, float h, UiColor c);
        void Draw(const UiImage *img, float x, float y, float w, float h, UiColor c = {}, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1);
        float TextWidth(UiFont *f, const std::string &s, float scale = 1.f);
        void Text(UiFont *f, const std::string &s, float x, float y, UiColor c, float scale = 1.f);
        void TextCentered(UiFont *f, const std::string &s, float cx, float y, UiColor c, float scale = 1.f);
        // word-wrapped text block, returns height used
        float TextBox(UiFont *f, const std::string &s, float x, float y, float w, UiColor c, float scale = 1.f);

        // widgets
        bool Button(const std::string &label, float x, float y, float w, float h, bool enabled = true);
        bool ListItem(const std::string &label, float x, float y, float w, float h, bool selected);

        float MouseX() const { return mMx; }
        float MouseY() const { return mMy; }
        bool Hover(float x, float y, float w, float h) const { return mMx >= x && mMx < x + w && mMy >= y && mMy < y + h; }
        void DrawCursor();

        // letterbox rectangle of the virtual canvas inside the window (pixels)
        float OffX() const { return mOffX; }
        float OffY() const { return mOffY; }
        float Scale() const { return mScale; }

    private:
        void Quad(GLuint tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, UiColor c, bool alphaTex);
        GLuint mProg = 0, mVao = 0, mVbo = 0, mWhite = 0;
        std::unordered_map<std::string, std::unique_ptr<UiImage>> mImages;
        std::unordered_map<std::string, std::unique_ptr<UiFont>> mFonts;
        int mWinW = 0, mWinH = 0;
        float mScale = 1, mOffX = 0, mOffY = 0, mMx = 0, mMy = 0;
        bool mDown = false, mClicked = false;
    };

} // namespace gl

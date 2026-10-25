// =====================================================================================================
//  ui/ui.h - 2D drawing and immediate-mode widgets for menus and the HUD
// =====================================================================================================
//  The original menus are laid out on a 1024 x 768 canvas. Reborn keeps that: every coordinate in
//  this API is in canvas units, and the canvas is scaled (letterboxed) into the window. Wider windows
//  show extra space left and right (VisibleLeft() < 0).
//
//  Artwork and fonts come from the game itself:
//      images  data/user_interface/**.png / .tga / .dds
//      fonts   data/fonts/ansi/<face>/<size>.mmf   (Font("impact", 19) picks the closest size)
//
//  Immediate mode: widgets are functions that draw and return whether they were clicked.
//
//      ui.Begin(window, mouse);
//      if (ui.Button("START", 690, 680, 200, 48)) StartGame();
//      ui.Text(ui.Font("impact", 19), "Hello", 20, 20, kGold);
//      ui.End();
// =====================================================================================================
#pragma once

#include "render/gl_api.h"
#include "render/shader.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace reborn {

struct UiColor {
    float r = 1, g = 1, b = 1, a = 1;
};

struct UiImage {
    GLuint texture = 0;
    int width = 0, height = 0;
};

struct UiFont {
    struct Glyph {
        float u0, v0, u1, v1;
        float advance;
    };
    GLuint texture = 0;          // single-channel coverage atlas
    int atlasWidth = 0, atlasHeight = 0;
    float size = 0;              // line height in pixels
    Glyph glyphs[256] = {};
};

/// Mouse state for one frame, in window pixels.
struct UiInput {
    int mouseX = 0, mouseY = 0;
    bool mouseDown = false;      // left button held
    bool clicked = false;        // left button pressed this frame
};

/// Asset paths of the widget look (all from the original game).
struct UiTheme {
    std::string buttonNormal = "data/user_interface/preplay/main_button_normal.png";
    std::string buttonHover = "data/user_interface/preplay/main_button_over.png";
    std::string buttonPressed = "data/user_interface/preplay/main_button_clicked.png";
    std::string cursor = "data/user_interface/cursor_default.png";
    std::string widgetFont = "impact";
    int widgetFontSize = 19;
};

class Ui {
public:
    static constexpr float kCanvasWidth = 1024.f, kCanvasHeight = 768.f;

    Ui() = default;
    ~Ui();
    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;

    bool Init();
    UiTheme& Theme() { return mTheme; }

    /// Starts 2D drawing into a window of drawable size width x height.
    void Begin(int drawableWidth, int drawableHeight, const UiInput& input);
    void End();

    // --- resources (cached; null if missing)
    const UiImage* Image(const std::string& vfsPath);
    /// Colour from one image, alpha from the brightness of another (the game's logo + glow mask).
    const UiImage* ImageMasked(const std::string& colorPath, const std::string& maskPath);
    UiFont* Font(const std::string& face, int size);

    // --- drawing (canvas units)
    void SetAdditive(bool additive);
    void Rect(float x, float y, float w, float h, UiColor color);
    void Draw(const UiImage* image, float x, float y, float w, float h, UiColor color = {},
              float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1);
    float TextWidth(const UiFont* font, const std::string& text, float scale = 1.f) const;
    void Text(const UiFont* font, const std::string& text, float x, float y, UiColor color, float scale = 1.f);
    void TextCentered(const UiFont* font, const std::string& text, float centreX, float y, UiColor color,
                      float scale = 1.f);
    /// Word-wrapped text; returns the height used.
    float TextBox(const UiFont* font, const std::string& text, float x, float y, float width, UiColor color,
                  float scale = 1.f);
    void DrawCursor();

    // --- widgets
    bool Button(const std::string& label, float x, float y, float w, float h, bool enabled = true);
    bool ListItem(const std::string& label, float x, float y, float w, float h, bool selected);

    // --- input in canvas units
    float MouseX() const { return mMouseX; }
    float MouseY() const { return mMouseY; }
    bool Hover(float x, float y, float w, float h) const {
        return mMouseX >= x && mMouseX < x + w && mMouseY >= y && mMouseY < y + h;
    }

    // --- canvas placement inside the window
    float Scale() const { return mScale; }
    float OffsetX() const { return mOffsetX; }
    float OffsetY() const { return mOffsetY; }
    /// Canvas x of the window's left edge (negative on wide screens) and the full visible width.
    float VisibleLeft() const { return -mOffsetX / mScale; }
    float VisibleWidth() const { return kCanvasWidth + 2 * mOffsetX / mScale; }
    float VisibleTop() const { return -mOffsetY / mScale; }
    float VisibleHeight() const { return kCanvasHeight + 2 * mOffsetY / mScale; }
    /// Window drawable pixels <-> canvas units.
    float ToCanvasX(float pixelX) const { return (pixelX - mOffsetX) / mScale; }
    float ToCanvasY(float pixelY) const { return (pixelY - mOffsetY) / mScale; }
    float ToPixelX(float canvasX) const { return canvasX * mScale + mOffsetX; }
    float ToPixelY(float canvasY) const { return canvasY * mScale + mOffsetY; }

private:
    void Quad(GLuint texture, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
              UiColor color, bool coverageTexture);
    std::unique_ptr<UiFont> LoadFont(const std::string& vfsPath);

    UiTheme mTheme;
    ShaderProgram mProgram;
    GLuint mVao = 0, mVbo = 0, mWhite = 0;
    std::unordered_map<std::string, std::unique_ptr<UiImage>> mImages;
    std::unordered_map<std::string, std::unique_ptr<UiFont>> mFonts;
    float mScale = 1, mOffsetX = 0, mOffsetY = 0;
    float mMouseX = 0, mMouseY = 0;
    bool mMouseDown = false, mClicked = false;
};

}  // namespace reborn

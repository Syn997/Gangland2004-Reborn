// ui/ui.cpp - see ui.h
#include "ui/ui.h"

#include "core/log.h"
#include "core/vfs.h"
#include "formats/dds_image.h"
#include "formats/mmf_font.h"

#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <vector>

namespace reborn {

namespace {

const char* const kUiVertex = R"GLSL(
#version 330 core
layout(location = 0) in vec2 aPosition;   // window pixels, origin top left
layout(location = 1) in vec2 aUv;
uniform vec2 uScreen;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = vec4(aPosition.x / uScreen.x * 2.0 - 1.0, 1.0 - aPosition.y / uScreen.y * 2.0, 0.0, 1.0);
}
)GLSL";

const char* const kUiFragment = R"GLSL(
#version 330 core
in vec2 vUv;
uniform sampler2D uTexture;
uniform vec4 uColor;
uniform float uCoverage;    // 1 = single-channel font atlas: red is the alpha
out vec4 oColor;
void main() {
    vec4 t = texture(uTexture, vUv);
    if (uCoverage > 0.5) t = vec4(1.0, 1.0, 1.0, t.r);
    oColor = t * uColor;
}
)GLSL";

GLuint UploadRgba(const uint8_t* rgba, int width, int height) {
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

/// Decodes PNG/TGA (stb_image) or DDS into RGBA8.
bool DecodeImage(const std::vector<uint8_t>& bytes, std::vector<uint8_t>& rgba, int& width, int& height) {
    if (bytes.size() > 4 && std::memcmp(bytes.data(), "DDS ", 4) == 0) {
        DdsImage dds;
        if (!dds.Parse(bytes.data(), bytes.size()) || dds.format == DdsImage::Format::RGBA8) return false;
        width = (int)dds.width;
        height = (int)dds.height;
        rgba.resize((size_t)width * height * 4);
        DecodeDxt(dds.format, dds.width, dds.height, dds.levels[0].data, rgba.data());
        return true;
    }
    int channels = 0;
    uint8_t* pixels = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &width, &height, &channels, 4);
    if (!pixels) return false;
    rgba.assign(pixels, pixels + (size_t)width * height * 4);
    stbi_image_free(pixels);
    return true;
}

}  // namespace

Ui::~Ui() {
    for (auto& entry : mImages)
        if (entry.second) glDeleteTextures(1, &entry.second->texture);
    for (auto& entry : mFonts)
        if (entry.second) glDeleteTextures(1, &entry.second->texture);
    if (mWhite) glDeleteTextures(1, &mWhite);
    if (mVbo) glDeleteBuffers(1, &mVbo);
    if (mVao) glDeleteVertexArrays(1, &mVao);
}

bool Ui::Init() {
    if (!mProgram.Build("ui", kUiVertex, kUiFragment)) return false;

    glGenVertexArrays(1, &mVao);
    glBindVertexArray(mVao);
    glGenBuffers(1, &mVbo);
    glBindBuffer(GL_ARRAY_BUFFER, mVbo);
    glBufferData(GL_ARRAY_BUFFER, 6 * 4 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (const void*)(2 * sizeof(float)));
    glBindVertexArray(0);

    const uint8_t white[4] = {255, 255, 255, 255};
    mWhite = UploadRgba(white, 1, 1);
    return true;
}

// ----------------------------------------------------------------------------------------- resources

const UiImage* Ui::Image(const std::string& path) {
    const std::string key = Vfs::Normalize(path);
    auto it = mImages.find(key);
    if (it != mImages.end()) return it->second.get();

    std::unique_ptr<UiImage> image;
    std::vector<uint8_t> bytes, rgba;
    int width = 0, height = 0;
    if (GetVfs().Read(key, bytes) && DecodeImage(bytes, rgba, width, height)) {
        image = std::make_unique<UiImage>();
        image->width = width;
        image->height = height;
        image->texture = UploadRgba(rgba.data(), width, height);
    } else {
        LogWarn("ui image not found: %s", key.c_str());
    }
    return mImages.emplace(key, std::move(image)).first->second.get();
}

const UiImage* Ui::ImageMasked(const std::string& colorPath, const std::string& maskPath) {
    const std::string key = Vfs::Normalize(colorPath) + "|" + Vfs::Normalize(maskPath);
    auto it = mImages.find(key);
    if (it != mImages.end()) return it->second.get();

    std::unique_ptr<UiImage> image;
    std::vector<uint8_t> colorBytes, maskBytes, color, mask;
    int w = 0, h = 0, mw = 0, mh = 0;
    if (GetVfs().Read(colorPath, colorBytes) && GetVfs().Read(maskPath, maskBytes) &&
        DecodeImage(colorBytes, color, w, h) && DecodeImage(maskBytes, mask, mw, mh) && w == mw && h == mh) {
        for (int i = 0; i < w * h; ++i) {
            const int luminance = (mask[i * 4] * 30 + mask[i * 4 + 1] * 59 + mask[i * 4 + 2] * 11) / 100;
            color[i * 4 + 3] = (uint8_t)std::min(255, luminance * 2);
        }
        image = std::make_unique<UiImage>();
        image->width = w;
        image->height = h;
        image->texture = UploadRgba(color.data(), w, h);
    } else {
        LogWarn("ui image pair not found: %s", key.c_str());
    }
    return mImages.emplace(key, std::move(image)).first->second.get();
}

std::unique_ptr<UiFont> Ui::LoadFont(const std::string& vfsPath) {
    std::vector<uint8_t> bytes;
    MmfFont mmf;
    if (!GetVfs().Read(vfsPath, bytes) || !mmf.Parse(bytes.data(), bytes.size())) return nullptr;

    auto font = std::make_unique<UiFont>();
    font->atlasWidth = (int)mmf.atlasWidth;
    font->atlasHeight = (int)mmf.atlasHeight;
    font->size = mmf.size;
    for (int i = 0; i < 256; ++i) {
        const MmfFont::Glyph& g = mmf.glyphs[i];
        font->glyphs[i] = {g.u0, g.v0, g.u1, g.v1, g.advance};
    }
    glGenTextures(1, &font->texture);
    glBindTexture(GL_TEXTURE_2D, font->texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, font->atlasWidth, font->atlasHeight, 0, GL_RED, GL_UNSIGNED_BYTE,
                 mmf.atlas.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return font;
}

UiFont* Ui::Font(const std::string& face, int size) {
    const std::string key = face + "/" + std::to_string(size);
    auto it = mFonts.find(key);
    if (it != mFonts.end()) return it->second.get();

    // the game ships a few sizes per face: pick the closest
    const std::string directory = "data/fonts/ansi/" + face + "/";
    int best = -1;
    for (const std::string& file : GetVfs().List(directory)) {
        const int available = std::atoi(file.c_str() + directory.size());
        if (available > 0 && (best < 0 || std::abs(available - size) < std::abs(best - size))) best = available;
    }
    std::unique_ptr<UiFont> font;
    if (best > 0) font = LoadFont(directory + std::to_string(best) + ".mmf");
    if (!font) LogWarn("font not found: %s", key.c_str());
    return mFonts.emplace(key, std::move(font)).first->second.get();
}

// ----------------------------------------------------------------------------------------- frame

void Ui::Begin(int drawableWidth, int drawableHeight, const UiInput& input) {
    mScale = std::min(drawableWidth / kCanvasWidth, drawableHeight / kCanvasHeight);
    mOffsetX = (drawableWidth - kCanvasWidth * mScale) * 0.5f;
    mOffsetY = (drawableHeight - kCanvasHeight * mScale) * 0.5f;
    mMouseX = ToCanvasX((float)input.mouseX);
    mMouseY = ToCanvasY((float)input.mouseY);
    mMouseDown = input.mouseDown;
    mClicked = input.clicked;

    glViewport(0, 0, drawableWidth, drawableHeight);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    mProgram.Use();
    glUniform2f(mProgram.Location("uScreen"), (float)drawableWidth, (float)drawableHeight);
    mProgram.Set("uTexture", 0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(mVao);
    glBindBuffer(GL_ARRAY_BUFFER, mVbo);
}

void Ui::End() {
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

void Ui::SetAdditive(bool additive) {
    glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
}

void Ui::Quad(GLuint texture, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
              UiColor c, bool coverageTexture) {
    const float X = ToPixelX(x), Y = ToPixelY(y), W = w * mScale, H = h * mScale;
    const float vertices[24] = {X, Y, u0, v0,     X + W, Y, u1, v0,     X + W, Y + H, u1, v1,
                                X, Y, u0, v0,     X + W, Y + H, u1, v1, X, Y + H, u0, v1};
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_DYNAMIC_DRAW);
    glBindTexture(GL_TEXTURE_2D, texture);
    mProgram.Set("uColor", c.r, c.g, c.b, c.a);
    mProgram.Set("uCoverage", coverageTexture ? 1.f : 0.f);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void Ui::Rect(float x, float y, float w, float h, UiColor color) {
    Quad(mWhite, x, y, w, h, 0, 0, 1, 1, color, false);
}

void Ui::Draw(const UiImage* image, float x, float y, float w, float h, UiColor color, float u0, float v0,
              float u1, float v1) {
    if (!image) {   // visible placeholder instead of nothing
        Rect(x, y, w, h, {0.2f, 0.2f, 0.2f, color.a});
        return;
    }
    Quad(image->texture, x, y, w, h, u0, v0, u1, v1, color, false);
}

// ----------------------------------------------------------------------------------------- text

float Ui::TextWidth(const UiFont* font, const std::string& text, float scale) const {
    if (!font) return 0;
    float width = 0;
    for (unsigned char ch : text) width += font->glyphs[ch].advance * scale;
    return width;
}

void Ui::Text(const UiFont* font, const std::string& text, float x, float y, UiColor color, float scale) {
    if (!font) return;
    for (unsigned char ch : text) {
        const UiFont::Glyph& g = font->glyphs[ch];
        if (ch != ' ') {
            const float w = (g.u1 - g.u0) * font->atlasWidth * scale;
            const float h = (g.v1 - g.v0) * font->atlasHeight * scale;
            Quad(font->texture, x, y, w, h, g.u0, g.v0, g.u1, g.v1, color, true);
        }
        x += g.advance * scale;
    }
}

void Ui::TextCentered(const UiFont* font, const std::string& text, float centreX, float y, UiColor color,
                      float scale) {
    Text(font, text, centreX - TextWidth(font, text, scale) * 0.5f, y, color, scale);
}

float Ui::TextBox(const UiFont* font, const std::string& text, float x, float y, float width, UiColor color,
                  float scale) {
    if (!font) return 0;
    const float lineHeight = font->size * 1.25f * scale;
    float cursorY = y;
    std::istringstream words(text);
    std::string word, line;
    auto flush = [&] {
        if (line.empty()) return;
        Text(font, line, x, cursorY, color, scale);
        cursorY += lineHeight;
        line.clear();
    };
    while (words >> word) {
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && TextWidth(font, candidate, scale) > width) {
            flush();
            line = word;
        } else {
            line = candidate;
        }
    }
    flush();
    return cursorY - y;
}

void Ui::DrawCursor() {
    if (const UiImage* cursor = Image(mTheme.cursor))
        Draw(cursor, mMouseX, mMouseY, (float)cursor->width, (float)cursor->height);
}

// ----------------------------------------------------------------------------------------- widgets

bool Ui::Button(const std::string& label, float x, float y, float w, float h, bool enabled) {
    const bool hover = enabled && Hover(x, y, w, h);
    const std::string& art = !hover ? mTheme.buttonNormal : mMouseDown ? mTheme.buttonPressed : mTheme.buttonHover;
    Draw(Image(art), x, y, w, h, enabled ? UiColor{} : UiColor{1, 1, 1, 0.45f});

    if (const UiFont* font = Font(mTheme.widgetFont, mTheme.widgetFontSize)) {
        const float scale = h / 40.f;   // the artwork is designed for 40 px high buttons
        const UiColor color = !enabled ? UiColor{0.6f, 0.6f, 0.6f, 0.6f}
                              : hover  ? UiColor{1.f, 0.85f, 0.35f, 1}
                                       : UiColor{0.95f, 0.95f, 0.9f, 1};
        TextCentered(font, label, x + w * 0.5f, y + (h - font->size * 1.2f * scale) * 0.5f, color, scale);
    }
    return hover && mClicked;
}

bool Ui::ListItem(const std::string& label, float x, float y, float w, float h, bool selected) {
    const bool hover = Hover(x, y, w, h);
    if (selected) Rect(x, y, w, h, {0.55f, 0.12f, 0.05f, 0.75f});
    else if (hover) Rect(x, y, w, h, {1, 1, 1, 0.08f});
    if (const UiFont* font = Font(mTheme.widgetFont, mTheme.widgetFontSize)) {
        const UiColor color = selected ? UiColor{1, 0.9f, 0.6f, 1} : UiColor{0.9f, 0.9f, 0.88f, 1};
        Text(font, label, x + 10, y + (h - font->size * 1.15f) * 0.5f, color);
    }
    return hover && mClicked;
}

}  // namespace reborn

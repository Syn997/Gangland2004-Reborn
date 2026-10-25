#include "ui/ui.h"
#include "core/log.h"
#include "core/vfs.h"
#include "formats/dds.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STB_IMAGE_IMPLEMENTATION
#include "../../third_party/stb/stb_image.h"

namespace gl
{

    static const char *kUiVS = R"(#version 330 core
layout(location=0) in vec2 aPos; layout(location=1) in vec2 aUV;
uniform vec2 uScreen; out vec2 vUV;
void main() { vUV = aUV; gl_Position = vec4(aPos.x / uScreen.x * 2.0 - 1.0, 1.0 - aPos.y / uScreen.y * 2.0, 0.0, 1.0); })";
    static const char *kUiFS = R"(#version 330 core
in vec2 vUV; uniform sampler2D uTex; uniform vec4 uColor; uniform float uAlphaTex; out vec4 o;
void main() { vec4 t = texture(uTex, vUV); if (uAlphaTex > 0.5) t = vec4(1.0, 1.0, 1.0, t.r); o = t * uColor; })";

    static GLuint Sh(GLenum t, const char *s)
    {
        GLuint h = glCreateShader(t);
        glShaderSource(h, 1, &s, nullptr);
        glCompileShader(h);
        GLint ok;
        glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
        if (!ok)
        {
            char l[1024];
            glGetShaderInfoLog(h, 1024, nullptr, l);
            LogError("ui shader: %s", l);
        }
        return h;
    }

    bool Ui::Init()
    {
        mProg = glCreateProgram();
        GLuint v = Sh(GL_VERTEX_SHADER, kUiVS), f = Sh(GL_FRAGMENT_SHADER, kUiFS);
        glAttachShader(mProg, v);
        glAttachShader(mProg, f);
        glLinkProgram(mProg);
        glDeleteShader(v);
        glDeleteShader(f);
        glGenVertexArrays(1, &mVao);
        glBindVertexArray(mVao);
        glGenBuffers(1, &mVbo);
        glBindBuffer(GL_ARRAY_BUFFER, mVbo);
        glBufferData(GL_ARRAY_BUFFER, 6 * 4 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, (void *)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (void *)8);
        glBindVertexArray(0);
        uint8_t px[4] = {255, 255, 255, 255};
        glGenTextures(1, &mWhite);
        glBindTexture(GL_TEXTURE_2D, mWhite);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        return mProg != 0;
    }

    static GLuint Upload(const uint8_t *rgba, int w, int h)
    {
        GLuint t;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return t;
    }

    const UiImage *Ui::Image(const std::string &path)
    {
        std::string k = Vfs::Normalize(path);
        auto it = mImages.find(k);
        if (it != mImages.end())
            return it->second.get();
        std::vector<uint8_t> buf;
        std::unique_ptr<UiImage> img;
        if (GetVfs().Read(k, buf))
        {
            if (buf.size() > 4 && memcmp(buf.data(), "DDS ", 4) == 0)
            {
                DdsImage d;
                if (d.Parse(buf.data(), buf.size()) && d.format != DdsImage::RGBA8)
                {
                    std::vector<uint8_t> rgba((size_t)d.width * d.height * 4);
                    DecodeDxt(d.format, d.width, d.height, d.levels[0].data, rgba.data());
                    img = std::make_unique<UiImage>();
                    img->w = (int)d.width;
                    img->h = (int)d.height;
                    img->tex = Upload(rgba.data(), img->w, img->h);
                }
            }
            else
            {
                int w, h, n;
                uint8_t *px = stbi_load_from_memory(buf.data(), (int)buf.size(), &w, &h, &n, 4);
                if (px)
                {
                    img = std::make_unique<UiImage>();
                    img->w = w;
                    img->h = h;
                    img->tex = Upload(px, w, h);
                    stbi_image_free(px);
                }
            }
        }
        if (!img)
            LogWarn("ui image not found: %s", k.c_str());
        const UiImage *r = img.get();
        mImages[k] = std::move(img);
        return r;
    }

    const UiImage *Ui::ImageMasked(const std::string &colorPath, const std::string &maskPath)
    {
        std::string k = Vfs::Normalize(colorPath) + "|" + Vfs::Normalize(maskPath);
        auto it = mImages.find(k);
        if (it != mImages.end())
            return it->second.get();
        std::vector<uint8_t> a, b;
        std::unique_ptr<UiImage> img;
        int w, h, n, w2, h2;
        if (GetVfs().Read(colorPath, a) && GetVfs().Read(maskPath, b))
        {
            uint8_t *c = stbi_load_from_memory(a.data(), (int)a.size(), &w, &h, &n, 4);
            uint8_t *m = stbi_load_from_memory(b.data(), (int)b.size(), &w2, &h2, &n, 4);
            if (c && m && w == w2 && h == h2)
            {
                for (int i = 0; i < w * h; ++i)
                {
                    int l = (m[i * 4] * 30 + m[i * 4 + 1] * 59 + m[i * 4 + 2] * 11) / 100;
                    c[i * 4 + 3] = (uint8_t)std::min(255, l * 2);
                }
                img = std::make_unique<UiImage>();
                img->w = w;
                img->h = h;
                img->tex = Upload(c, w, h);
            }
            if (c)
                stbi_image_free(c);
            if (m)
                stbi_image_free(m);
        }
        const UiImage *r = img.get();
        mImages[k] = std::move(img);
        return r;
    }

    void Ui::SetAdditive(bool on) { glBlendFunc(GL_SRC_ALPHA, on ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA); }

    bool UiFont::Load(const std::string &path)
    {
        std::vector<uint8_t> d;
        if (!GetVfs().Read(path, d) || d.size() < 20 + 256 * 24 || memcmp(d.data(), "MMF1", 4) != 0)
            return false;
        uint32_t w, h;
        float avg;
        memcpy(&w, &d[4], 4);
        memcpy(&h, &d[8], 4);
        memcpy(&avg, &d[12], 4);
        memcpy(&size, &d[16], 4);
        if (d.size() < 20 + 256 * 24 + (size_t)w * h)
            return false;
        for (int i = 0; i < 256; ++i)
        {
            const uint8_t *g = &d[20 + i * 24];
            memcpy(&glyphs[i].u0, g, 4);
            memcpy(&glyphs[i].v0, g + 4, 4);
            memcpy(&glyphs[i].u1, g + 8, 4);
            memcpy(&glyphs[i].v1, g + 12, 4);
            memcpy(&glyphs[i].advance, g + 20, 4);
        }
        texW = (int)w;
        texH = (int)h;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, &d[20 + 256 * 24]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return true;
    }

    UiFont *Ui::Font(const std::string &face, int size)
    {
        std::string key = face + "/" + std::to_string(size);
        auto it = mFonts.find(key);
        if (it != mFonts.end())
            return it->second.get();
        // pick nearest available size
        std::string dir = "data/fonts/ansi/" + face + "/";
        int best = -1;
        for (auto &f : GetVfs().List(dir))
        {
            int s = std::atoi(f.substr(dir.size()).c_str());
            if (s > 0 && (best < 0 || std::abs(s - size) < std::abs(best - size)))
                best = s;
        }
        auto font = std::make_unique<UiFont>();
        if (best < 0 || !font->Load(dir + std::to_string(best) + ".mmf"))
        {
            LogWarn("font not found: %s", key.c_str());
            font.reset();
        }
        UiFont *r = font.get();
        mFonts[key] = std::move(font);
        return r;
    }

    void Ui::Begin(int ww, int wh, int mx, int my, bool down, bool clicked)
    {
        mWinW = ww;
        mWinH = wh;
        mScale = std::min(ww / kW, wh / kH);
        mOffX = (ww - kW * mScale) * 0.5f;
        mOffY = (wh - kH * mScale) * 0.5f;
        mMx = (mx - mOffX) / mScale;
        mMy = (my - mOffY) / mScale;
        mDown = down;
        mClicked = clicked;
        glViewport(0, 0, ww, wh);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(mProg);
        glUniform2f(glGetUniformLocation(mProg, "uScreen"), (float)ww, (float)wh);
        glUniform1i(glGetUniformLocation(mProg, "uTex"), 0);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(mVao);
        glBindBuffer(GL_ARRAY_BUFFER, mVbo);
    }

    void Ui::End()
    {
        glBindVertexArray(0);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
    }

    void Ui::Quad(GLuint tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, UiColor c, bool alphaTex)
    {
        float X = mOffX + x * mScale, Y = mOffY + y * mScale, W = w * mScale, H = h * mScale;
        float v[24] = {X, Y, u0, v0, X + W, Y, u1, v0, X + W, Y + H, u1, v1,
                       X, Y, u0, v0, X + W, Y + H, u1, v1, X, Y + H, u0, v1};
        glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_DYNAMIC_DRAW);
        glBindTexture(GL_TEXTURE_2D, tex);
        glUniform4f(glGetUniformLocation(mProg, "uColor"), c.r, c.g, c.b, c.a);
        glUniform1f(glGetUniformLocation(mProg, "uAlphaTex"), alphaTex ? 1.f : 0.f);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    void Ui::Rect(float x, float y, float w, float h, UiColor c) { Quad(mWhite, x, y, w, h, 0, 0, 1, 1, c, false); }

    void Ui::Draw(const UiImage *img, float x, float y, float w, float h, UiColor c, float u0, float v0, float u1, float v1)
    {
        if (!img)
        {
            Rect(x, y, w, h, {0.2f, 0.2f, 0.2f, c.a});
            return;
        }
        Quad(img->tex, x, y, w, h, u0, v0, u1, v1, c, false);
    }

    float Ui::TextWidth(UiFont *f, const std::string &s, float scale)
    {
        if (!f)
            return 0;
        float w = 0;
        for (unsigned char ch : s)
            w += f->glyphs[ch].advance * scale;
        return w;
    }

    void Ui::Text(UiFont *f, const std::string &s, float x, float y, UiColor c, float scale)
    {
        if (!f)
            return;
        for (unsigned char ch : s)
        {
            const auto &g = f->glyphs[ch];
            float gw = (g.u1 - g.u0) * f->texW * scale, gh = (g.v1 - g.v0) * f->texH * scale;
            if (ch != ' ')
                Quad(f->tex, x, y, gw, gh, g.u0, g.v0, g.u1, g.v1, c, true);
            x += g.advance * scale;
        }
    }

    void Ui::TextCentered(UiFont *f, const std::string &s, float cx, float y, UiColor c, float scale)
    {
        Text(f, s, cx - TextWidth(f, s, scale) * 0.5f, y, c, scale);
    }

    float Ui::TextBox(UiFont *f, const std::string &s, float x, float y, float w, UiColor c, float scale)
    {
        if (!f)
            return 0;
        float lineH = f->size * 1.25f * scale, cy = y;
        std::istringstream words(s);
        std::string word, line;
        auto flush = [&]()
        { if (!line.empty()) { Text(f, line, x, cy, c, scale); cy += lineH; line.clear(); } };
        while (words >> word)
        {
            std::string cand = line.empty() ? word : line + " " + word;
            if (TextWidth(f, cand, scale) > w && !line.empty())
            {
                flush();
                line = word;
            }
            else
                line = cand;
        }
        flush();
        return cy - y;
    }

    bool Ui::Button(const std::string &label, float x, float y, float w, float h, bool enabled)
    {
        bool hover = enabled && Hover(x, y, w, h);
        const char *img = !enabled         ? "data/user_interface/preplay/main_button_normal.png"
                          : hover && mDown ? "data/user_interface/preplay/main_button_clicked.png"
                          : hover          ? "data/user_interface/preplay/main_button_over.png"
                                           : "data/user_interface/preplay/main_button_normal.png";
        Draw(Image(img), x, y, w, h, enabled ? UiColor{} : UiColor{1, 1, 1, 0.45f});
        UiFont *f = Font("impact", 19);
        float scale = h / 40.f;
        UiColor tc = !enabled ? UiColor{0.6f, 0.6f, 0.6f, 0.6f} : hover ? UiColor{1.f, 0.85f, 0.35f, 1}
                                                                        : UiColor{0.95f, 0.95f, 0.9f, 1};
        if (f)
            TextCentered(f, label, x + w * 0.5f, y + (h - f->size * 1.2f * scale) * 0.5f, tc, scale);
        return enabled && hover && mClicked;
    }

    bool Ui::ListItem(const std::string &label, float x, float y, float w, float h, bool selected)
    {
        bool hover = Hover(x, y, w, h);
        if (selected)
            Rect(x, y, w, h, {0.55f, 0.12f, 0.05f, 0.75f});
        else if (hover)
            Rect(x, y, w, h, {1, 1, 1, 0.08f});
        UiFont *f = Font("impact", 19);
        if (f)
            Text(f, label, x + 10, y + (h - f->size * 1.15f) * 0.5f, selected ? UiColor{1, 0.9f, 0.6f, 1} : UiColor{0.9f, 0.9f, 0.88f, 1});
        return hover && mClicked;
    }

    void Ui::DrawCursor()
    {
        const UiImage *c = Image("data/user_interface/cursor_default.png");
        if (c)
            Draw(c, mMx, mMy, (float)c->w, (float)c->h);
    }

} // namespace gl

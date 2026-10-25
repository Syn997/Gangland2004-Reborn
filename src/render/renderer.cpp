#include "render/renderer.h"
#include "core/log.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace gl
{

    static const char *kVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
uniform mat4 uViewProj, uModel, uShadowVP;
out vec3 vNormal; out vec2 vUV; out vec3 vWorld; out vec4 vShadow;
void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vNormal = mat3(uModel) * aNormal;
    vUV = aUV;
    vShadow = uShadowVP * w;
    gl_Position = uViewProj * w;
})";

    static const char *kFS = R"(#version 330 core
in vec3 vNormal; in vec2 vUV; in vec3 vWorld; in vec4 vShadow;
uniform sampler2D uTex; uniform sampler2DShadow uShadowMap;
uniform vec4 uColor; uniform vec3 uSunDir, uSunColor, uAmbient, uFogColor, uEye;
uniform float uFogDensity, uUseShadows, uEmissive, uAlphaRef, uBlendMode, uWater, uTime;
out vec4 oColor;
float shadowFactor() {
    vec3 p = vShadow.xyz / vShadow.w * 0.5 + 0.5;
    if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0 || p.z > 1.0) return 1.0;
    float s = 0.0; vec2 t = 1.0 / vec2(textureSize(uShadowMap, 0));
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x)
        s += texture(uShadowMap, vec3(p.xy + vec2(x, y) * t, p.z - 0.0015));
    return s / 9.0;
}
void main() {
    vec2 uv = vUV;
    if (uWater > 0.5) {   // world-space scrolling water (water.ini: dudx/dvdz 0.2, dudt 0.01, wobble)
        float ph = uWater > 1.5 ? 1.7 : 0.0;
        uv = vWorld.xz * 0.2 + vec2(0.01, 0.01) * uTime * (uWater > 1.5 ? -1.0 : 1.0)
           + 0.1 * vec2(sin(uTime * 0.5 + vWorld.x * 0.8 + ph), cos(uTime * 0.7 + vWorld.z * 0.9 + ph)) * 0.25;
    }
    vec4 tex = texture(uTex, uv);
    if (uWater > 0.5) tex.a = 0.6;
    if (tex.a < uAlphaRef) discard;
    vec3 n = normalize(vNormal);
    if (!gl_FrontFacing) n = -n;
    float ndl = max(dot(n, -uSunDir), 0.0);
    float sh = uUseShadows > 0.5 ? shadowFactor() : 1.0;
    vec3 light = uAmbient + uSunColor * ndl * sh;
    vec3 c = tex.rgb * uColor.rgb * mix(light, vec3(1.0), uEmissive);
    float d = length(vWorld - uEye);
    float fog = 1.0 - exp(-uFogDensity * d);
    if (uBlendMode > 1.5) { oColor = vec4(tex.rgb * uColor.rgb * (1.0 - fog), tex.a); return; }  // additive
    oColor = vec4(mix(c, uFogColor, clamp(fog, 0.0, 1.0)), uBlendMode > 0.5 ? tex.a : 1.0);
})";

    static const char *kCharVS = R"(#version 330 core
layout(location=0) in vec3 aPosA;
layout(location=1) in vec3 aNrmA;
layout(location=2) in vec2 aUV;
layout(location=3) in vec3 aPosB;
layout(location=4) in vec3 aNrmB;
uniform mat4 uViewProj, uModel, uShadowVP;
uniform float uLerp;
out vec3 vNormal; out vec2 vUV; out vec3 vWorld; out vec4 vShadow;
void main() {
    vec3 p = mix(aPosA, aPosB, uLerp);
    vec4 w = uModel * vec4(p, 1.0);
    vWorld = w.xyz;
    vNormal = mat3(uModel) * normalize(mix(aNrmA, aNrmB, uLerp) + vec3(1e-6));
    vUV = aUV;
    vShadow = uShadowVP * w;
    gl_Position = uViewProj * w;
})";

    static const char *kCharShadowVS = R"(#version 330 core
layout(location=0) in vec3 aPosA;
layout(location=2) in vec2 aUV;
layout(location=3) in vec3 aPosB;
uniform mat4 uViewProj, uModel; uniform float uLerp;
out vec2 vUV;
void main() { vUV = aUV; gl_Position = uViewProj * uModel * vec4(mix(aPosA, aPosB, uLerp), 1.0); })";

    static const char *kShadowVS = R"(#version 330 core
layout(location=0) in vec3 aPos;
layout(location=2) in vec2 aUV;
uniform mat4 uViewProj, uModel;
out vec2 vUV;
void main() { vUV = aUV; gl_Position = uViewProj * uModel * vec4(aPos, 1.0); })";

    static const char *kShadowFS = R"(#version 330 core
in vec2 vUV; uniform sampler2D uTex;
void main() { if (texture(uTex, vUV).a < 0.45) discard; })";

    static GLuint Compile(GLenum type, const char *src)
    {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok)
        {
            char log[2048];
            glGetShaderInfoLog(s, sizeof(log), nullptr, log);
            LogError("shader: %s", log);
        }
        return s;
    }

    static GLuint Link(const char *vs, const char *fs)
    {
        GLuint p = glCreateProgram();
        GLuint v = Compile(GL_VERTEX_SHADER, vs), f = Compile(GL_FRAGMENT_SHADER, fs);
        glAttachShader(p, v);
        glAttachShader(p, f);
        glLinkProgram(p);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok)
        {
            char log[2048];
            glGetProgramInfoLog(p, sizeof(log), nullptr, log);
            LogError("link: %s", log);
        }
        glDeleteShader(v);
        glDeleteShader(f);
        return p;
    }

    bool Renderer::Init()
    {
        mTex = std::make_unique<TextureCache>();
        mModels = std::make_unique<ModelCache>(*mTex);
        mProg = Link(kVS, kFS);
        mShadowProg = Link(kShadowVS, kShadowFS);
        mCharProg = Link(kCharVS, kFS);
        mCharShadowProg = Link(kCharShadowVS, kShadowFS);
        glGenTextures(1, &mShadowTex);
        glBindTexture(GL_TEXTURE_2D, mShadowTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, mShadowSize, mShadowSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glGenFramebuffers(1, &mShadowFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, mShadowFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, mShadowTex, 0);
        GLenum none = GL_NONE;
        glDrawBuffers(1, &none);
        bool fboOk = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!fboOk)
            LogWarn("shadow framebuffer incomplete; shadows disabled");
        return mProg && mShadowProg;
    }

    static bool IsWallVariant(const std::string &n, int *num)
    {
        if (n.size() < 5 || n.compare(0, 4, "wall") != 0)
            return false;
        for (size_t i = 4; i < n.size(); ++i)
            if (!std::isdigit((unsigned char)n[i]))
                return false;
        *num = std::atoi(n.c_str() + 4);
        return true;
    }

    void Renderer::SetLevel(const Level *level)
    {
        mLevel = level;
        mItems.clear();
        BuildItems(RenderSettings{});
    }

    static bool DebugHidden(const std::string &layer)
    {
        static std::vector<std::string> hide = []
        {
            std::vector<std::string> v;
            if (const char *e = getenv("REBORN_HIDE_LAYERS"))
            {
                std::string s = e, cur;
                for (char c : s)
                {
                    if (c == ',')
                    {
                        v.push_back(cur);
                        cur.clear();
                    }
                    else
                        cur += c;
                }
                if (!cur.empty())
                    v.push_back(cur);
            }
            return v;
        }();
        for (auto &h : hide)
            if (layer == h)
                return true;
        return false;
    }

    void Renderer::BuildItems(const RenderSettings &s)
    {
        mItems.clear();
        mItemsInteriors = s.showInteriors;
        mItemsHelpers = s.showHelpers;
        if (!mLevel)
            return;
        for (auto &inst : mLevel->Instances())
        {
            const GpuModel *m = mModels->Get(inst.model);
            if (!m)
                continue;
            Item it{m, {}, inst.world, inst.nightOnly, inst.dayOnly, (int)inst.blend, inst.world.TransformPoint({0, 0, 0})};
            if (!inst.layers.empty())
            {
                for (auto &n : inst.layers)
                    if (auto *l = m->Layer(n))
                        it.layers.push_back(l);
            }
            else
            {
                int firstWall = -1, w;
                for (auto &l : m->layers)
                    if (IsWallVariant(l.name, &w) && (firstWall < 0 || w < firstWall))
                        firstWall = w;
                bool wantedExists = false;
                for (auto &l : m->layers)
                    if (IsWallVariant(l.name, &w) && w == inst.wallVariant)
                        wantedExists = true;
                int useWall = wantedExists ? inst.wallVariant : firstWall;
                for (auto &l : m->layers)
                {
                    const std::string &n = l.name;
                    if (DebugHidden(n))
                        continue;
                    if (IsWallVariant(n, &w))
                    {
                        if (w == useWall)
                            it.layers.push_back(&l);
                        continue;
                    }
                    if (!s.showHelpers && MmoLayerIsHelper(n))
                        continue;
                    if (n == "door open" || n == "lightfromshop")
                        continue;
                    if (!s.showInteriors && (n == "inside" || n == "ceiling"))
                        continue;
                    it.layers.push_back(&l);
                }
            }
            if (!it.layers.empty())
                mItems.push_back(std::move(it));
        }
        LogInfo("Renderer: %zu items, %zu models, %zu textures", mItems.size(), mModels->Count(), mTex->Count());
    }

    void Renderer::DrawItems(bool shadowPass, bool night, GLint locModel, GLint locColor, bool)
    {
        for (auto &it : mItems)
        {
            if ((it.nightOnly && !night) || (it.dayOnly && night))
                continue;
            if (shadowPass && it.blend != 0)
                continue;
            glUniformMatrix4fv(locModel, 1, GL_FALSE, it.world.m);
            glBindVertexArray(it.model->vao);
            for (auto *L : it.layers)
                for (auto &b : L->batches)
                {
                    glBindTexture(GL_TEXTURE_2D, b.texture->id);
                    if (!shadowPass)
                        glUniform4f(locColor, b.color[0], b.color[1], b.color[2], 1.f);
                    glDrawElements(GL_TRIANGLES, (GLsizei)b.indexCount, GL_UNSIGNED_INT, (void *)(uintptr_t)(b.firstIndex * 4));
                    ++mDrawCalls;
                }
        }
    }

    void Renderer::DrawCharacters(bool shadowPass, GLuint prog)
    {
        if (characters.empty())
            return;
        GLint locModel = glGetUniformLocation(prog, "uModel"), locLerp = glGetUniformLocation(prog, "uLerp");
        GLint locColor = glGetUniformLocation(prog, "uColor"), locEm = glGetUniformLocation(prog, "uEmissive");
        for (auto &c : characters)
        {
            if (!c.type || !c.state || !c.state->vbo || c.state->times.empty())
                continue;
            const CharAnimState &st = *c.state;
            // key frames carry normalised times; pick the pair around t
            float dur = st.Duration();
            float t = c.animTime / std::max(0.01f, dur);
            t = st.looping ? t - std::floor(t) : std::min(std::max(t, 0.f), 1.f);
            size_t a = 0, b = 0;
            float lerp = 0;
            size_t n = st.times.size();
            if (n > 1)
            {
                a = n - 1;
                for (size_t i = 0; i + 1 < n; ++i)
                    if (t >= st.times[i] && t < st.times[i + 1])
                    {
                        a = i;
                        break;
                    }
                b = (a + 1 < n) ? a + 1 : (st.looping ? 0 : a);
                float ta = st.times[a], tb = (b > a) ? st.times[b] : 1.f;
                lerp = tb > ta ? (t - ta) / (tb - ta) : 0.f;
            }
            Mat4 world = Mat4::Translate(c.pos) * Mat4::RotateY(c.yaw);
            glUniformMatrix4fv(locModel, 1, GL_FALSE, world.m);
            glUniform1f(locLerp, std::min(std::max(lerp, 0.f), 1.f));
            glBindVertexArray(c.type->vao);
            size_t stride = 24, frameBytes = c.type->vertexCount * stride;
            glBindBuffer(GL_ARRAY_BUFFER, st.vbo);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, (GLsizei)stride, (void *)(uintptr_t)(a * frameBytes));
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, (GLsizei)stride, (void *)(uintptr_t)(a * frameBytes + 12));
            glEnableVertexAttribArray(3);
            glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, (GLsizei)stride, (void *)(uintptr_t)(b * frameBytes));
            glEnableVertexAttribArray(4);
            glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, (GLsizei)stride, (void *)(uintptr_t)(b * frameBytes + 12));
            if (!shadowPass)
                glUniform1f(locEm, c.highlight);
            for (auto &bt : c.type->batches)
            {
                if (bt.material >= 0 && bt.material < (int)c.type->materialHidden.size() && c.type->materialHidden[bt.material])
                    continue;
                const Texture *tex = mTex->Get(c.type->SkinTexture(bt.material, c.skin, c.poor));
                glBindTexture(GL_TEXTURE_2D, tex->id);
                if (!shadowPass)
                    glUniform4f(locColor, c.tint.x, c.tint.y, c.tint.z, 1.f);
                glDrawElements(GL_TRIANGLES, (GLsizei)bt.count, GL_UNSIGNED_INT, (void *)(uintptr_t)(bt.first * 4));
                ++mDrawCalls;
            }
        }
        glBindVertexArray(0);
    }

    void Renderer::DrawDynamics(bool shadowPass, bool night, GLuint prog, int blend)
    {
        GLint locModel = glGetUniformLocation(prog, "uModel"), locColor = glGetUniformLocation(prog, "uColor");
        GLint locEm = glGetUniformLocation(prog, "uEmissive");
        for (auto &d : dynamics)
        {
            if (!d.model || d.blend != blend)
                continue;
            if (shadowPass && d.blend != 0)
                continue;
            (void)night;
            glUniformMatrix4fv(locModel, 1, GL_FALSE, d.world.m);
            if (!shadowPass)
                glUniform1f(locEm, d.emissive);
            glBindVertexArray(d.model->vao);
            for (auto *L : d.layers)
                for (auto &b : L->batches)
                {
                    glBindTexture(GL_TEXTURE_2D, b.texture->id);
                    if (!shadowPass)
                        glUniform4f(locColor, b.color[0] * d.tint.x, b.color[1] * d.tint.y, b.color[2] * d.tint.z, 1.f);
                    glDrawElements(GL_TRIANGLES, (GLsizei)b.indexCount, GL_UNSIGNED_INT, (void *)(uintptr_t)(b.firstIndex * 4));
                    ++mDrawCalls;
                }
        }
        glBindVertexArray(0);
    }

    void Renderer::Draw(const RtsCamera &cam, int width, int height, const RenderSettings &s)
    {
        if (s.showInteriors != mItemsInteriors || s.showHelpers != mItemsHelpers)
            BuildItems(s);
        mDrawCalls = 0;
        float hour = std::fmod(std::fmod(s.hour, 24.f) + 24.f, 24.f);
        Vec3 sky = mLevel ? mLevel->DaylightAt(hour) : Vec3(1, 1, 1);

        // Sun: rises in the east at 6, sets in the west at 18. At night the "sun" is a dim moon.
        float dayPhase = (hour - 6.f) / 12.f * kPi; // 0..pi during the day
        bool night = hour < 6.5f || hour > 19.5f;
        float elev = std::sin(dayPhase);
        Vec3 sunDir;
        float sunStrength;
        if (elev > 0.05f)
        {
            sunDir = Normalize(Vec3(-std::cos(dayPhase), -std::max(elev, 0.25f), -0.45f));
            sunStrength = std::min(1.f, elev * 1.6f);
        }
        else
        {
            sunDir = Normalize(Vec3(0.35f, -0.8f, -0.4f)); // moon
            sunStrength = 0.35f;
        }
        Vec3 sunColor = sky * (0.95f * sunStrength);
        Vec3 ambient = sky * 0.38f + Vec3(0.03f, 0.035f, 0.05f);
        // haze: daylight tinted towards a light sky blue
        Vec3 fogColor = Vec3(sky.x * 0.55f, sky.y * 0.62f, sky.z * 0.75f) + Vec3(0.02f, 0.03f, 0.06f);

        // Shadow map fitted around the camera target
        Mat4 shadowVP = Mat4::Identity();
        bool useShadows = s.shadows && mShadowFbo;
        if (useShadows)
        {
            float r = std::max(60.f, cam.distance * 2.2f);
            Vec3 c = cam.target;
            Mat4 lv = Mat4::LookAt(c - sunDir * 300.f, c, std::fabs(sunDir.y) > 0.99f ? Vec3(1, 0, 0) : Vec3(0, 1, 0));
            Mat4 lp = Mat4::Ortho(-r, r, -r, r, 1.f, 700.f);
            shadowVP = lp * lv;
            glBindFramebuffer(GL_FRAMEBUFFER, mShadowFbo);
            glViewport(0, 0, mShadowSize, mShadowSize);
            glClear(GL_DEPTH_BUFFER_BIT);
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(2.f, 4.f);
            glUseProgram(mShadowProg);
            glUniformMatrix4fv(glGetUniformLocation(mShadowProg, "uViewProj"), 1, GL_FALSE, shadowVP.m);
            glUniform1i(glGetUniformLocation(mShadowProg, "uTex"), 0);
            glActiveTexture(GL_TEXTURE0);
            DrawItems(true, night, glGetUniformLocation(mShadowProg, "uModel"), -1, false);
            DrawDynamics(true, night, mShadowProg, 0);
            glUseProgram(mCharShadowProg);
            glUniformMatrix4fv(glGetUniformLocation(mCharShadowProg, "uViewProj"), 1, GL_FALSE, shadowVP.m);
            glUniform1i(glGetUniformLocation(mCharShadowProg, "uTex"), 0);
            DrawCharacters(true, mCharShadowProg);
            glDisable(GL_POLYGON_OFFSET_FILL);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }

        glViewport(0, 0, width, height);
        glClearColor(fogColor.x, fogColor.y, fogColor.z, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE); // the original data mixes winding orders; draw both sides
        glUseProgram(mProg);
        Mat4 vp = cam.Proj((float)width / (float)std::max(1, height)) * cam.View();
        Vec3 eye = cam.Eye();
        glUniformMatrix4fv(glGetUniformLocation(mProg, "uViewProj"), 1, GL_FALSE, vp.m);
        glUniformMatrix4fv(glGetUniformLocation(mProg, "uShadowVP"), 1, GL_FALSE, shadowVP.m);
        glUniform3f(glGetUniformLocation(mProg, "uSunDir"), sunDir.x, sunDir.y, sunDir.z);
        glUniform3f(glGetUniformLocation(mProg, "uSunColor"), sunColor.x, sunColor.y, sunColor.z);
        glUniform3f(glGetUniformLocation(mProg, "uAmbient"), ambient.x, ambient.y, ambient.z);
        glUniform3f(glGetUniformLocation(mProg, "uFogColor"), fogColor.x, fogColor.y, fogColor.z);
        glUniform3f(glGetUniformLocation(mProg, "uEye"), eye.x, eye.y, eye.z);
        glUniform1f(glGetUniformLocation(mProg, "uFogDensity"), night ? 0.0045f : 0.0022f);
        glUniform1f(glGetUniformLocation(mProg, "uUseShadows"), useShadows ? 1.f : 0.f);
        glUniform1f(glGetUniformLocation(mProg, "uEmissive"), 0.f);
        glUniform1i(glGetUniformLocation(mProg, "uTex"), 0);
        glUniform1i(glGetUniformLocation(mProg, "uShadowMap"), 1);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, mShadowTex);
        glActiveTexture(GL_TEXTURE0);
        GLint locModel = glGetUniformLocation(mProg, "uModel"), locColor = glGetUniformLocation(mProg, "uColor");
        GLint locEmissive = glGetUniformLocation(mProg, "uEmissive");
        GLint locAlphaRef = glGetUniformLocation(mProg, "uAlphaRef"), locBlend = glGetUniformLocation(mProg, "uBlendMode");
        GLint locWater = glGetUniformLocation(mProg, "uWater");
        glUniform1f(glGetUniformLocation(mProg, "uTime"), s.time);
        auto drawPass = [&](int blendMode)
        {
            for (auto &it : mItems)
            {
                if (it.blend != blendMode)
                    continue;
                if ((it.nightOnly && !night) || (it.dayOnly && night))
                    continue;
                glUniform1f(locEmissive, (it.nightOnly && blendMode == 0) ? 0.85f : 0.f); // lit windows glow
                glUniformMatrix4fv(locModel, 1, GL_FALSE, it.world.m);
                glBindVertexArray(it.model->vao);
                for (auto *L : it.layers)
                {
                    if (L->name.compare(0, 5, "water") == 0)
                        continue; // drawn in the water pass
                    for (auto &b : L->batches)
                    {
                        glBindTexture(GL_TEXTURE_2D, b.texture->id);
                        glUniform4f(locColor, b.color[0], b.color[1], b.color[2], 1.f);
                        glDrawElements(GL_TRIANGLES, (GLsizei)b.indexCount, GL_UNSIGNED_INT, (void *)(uintptr_t)(b.firstIndex * 4));
                        ++mDrawCalls;
                    }
                }
            }
        };
        glUniform1f(locAlphaRef, 0.45f);
        glUniform1f(locBlend, 0.f);
        glUniform1f(locWater, 0.f);
        drawPass(LevelInstance::Opaque);
        glUniform1f(locEmissive, 0.f);
        DrawDynamics(false, night, mProg, 0);
        // characters: same lighting uniforms on the character program
        {
            GLuint cp = mCharProg;
            glUseProgram(cp);
            glUniformMatrix4fv(glGetUniformLocation(cp, "uViewProj"), 1, GL_FALSE, vp.m);
            glUniformMatrix4fv(glGetUniformLocation(cp, "uShadowVP"), 1, GL_FALSE, shadowVP.m);
            glUniform3f(glGetUniformLocation(cp, "uSunDir"), sunDir.x, sunDir.y, sunDir.z);
            glUniform3f(glGetUniformLocation(cp, "uSunColor"), sunColor.x, sunColor.y, sunColor.z);
            glUniform3f(glGetUniformLocation(cp, "uAmbient"), ambient.x * 1.15f, ambient.y * 1.15f, ambient.z * 1.15f);
            glUniform3f(glGetUniformLocation(cp, "uFogColor"), fogColor.x, fogColor.y, fogColor.z);
            glUniform3f(glGetUniformLocation(cp, "uEye"), eye.x, eye.y, eye.z);
            glUniform1f(glGetUniformLocation(cp, "uFogDensity"), night ? 0.0045f : 0.0022f);
            glUniform1f(glGetUniformLocation(cp, "uUseShadows"), useShadows ? 1.f : 0.f);
            glUniform1f(glGetUniformLocation(cp, "uAlphaRef"), 0.45f);
            glUniform1f(glGetUniformLocation(cp, "uBlendMode"), 0.f);
            glUniform1f(glGetUniformLocation(cp, "uWater"), 0.f);
            glUniform1i(glGetUniformLocation(cp, "uTex"), 0);
            glUniform1i(glGetUniformLocation(cp, "uShadowMap"), 1);
            DrawCharacters(false, cp);
            glUseProgram(mProg);
        }
        glEnable(GL_BLEND);
        glDepthMask(GL_FALSE);
        glUniform1f(locAlphaRef, 0.02f);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glUniform1f(locBlend, 1.f);
        // water layers (on ground tiles): animated, semi-transparent
        {
            glUniform1f(locEmissive, 0.f);
            for (auto &it : mItems)
            {
                glUniformMatrix4fv(locModel, 1, GL_FALSE, it.world.m);
                glBindVertexArray(it.model->vao);
                for (auto *L : it.layers)
                {
                    if (L->name.compare(0, 5, "water") != 0)
                        continue;
                    glUniform1f(locWater, (float)(1 + (std::atoi(L->name.c_str() + 5) & 1)));
                    for (auto &b : L->batches)
                    {
                        glBindTexture(GL_TEXTURE_2D, b.texture->id);
                        glUniform4f(locColor, b.color[0], b.color[1], b.color[2], 1.f);
                        glDrawElements(GL_TRIANGLES, (GLsizei)b.indexCount, GL_UNSIGNED_INT, (void *)(uintptr_t)(b.firstIndex * 4));
                        ++mDrawCalls;
                    }
                }
            }
        }
        glUniform1f(locWater, 0.f);
        drawPass(LevelInstance::Alpha);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        DrawDynamics(false, night, mProg, 1);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glUniform1f(locBlend, 2.f);
        drawPass(LevelInstance::Additive);
        DrawDynamics(false, night, mProg, 2);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        (void)locColor;
        glBindVertexArray(0);
    }

} // namespace gl

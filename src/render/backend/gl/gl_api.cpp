// SPDX-License-Identifier: GPL-3.0-or-later
// render/backend/gl/gl_api.cpp - see gl_api.h
#include "render/backend/gl/gl_api.h"

#include "core/log.h"

// 3. define the pointers
#define REBORN_GL_DEFINE(type, name) type reborn_##name = nullptr;
REBORN_GL_FUNCTIONS(REBORN_GL_DEFINE)
REBORN_GL_OPTIONAL(REBORN_GL_DEFINE)
#undef REBORN_GL_DEFINE

namespace reborn {

bool LoadGlFunctions() {
    bool allFound = true;
#define REBORN_GL_LOAD(type, name)                                   \
    reborn_##name = (type)SDL_GL_GetProcAddress(#name);              \
    if (!reborn_##name) {                                            \
        LogError("OpenGL function missing: %s", #name);              \
        allFound = false;                                            \
    }
    REBORN_GL_FUNCTIONS(REBORN_GL_LOAD)
#undef REBORN_GL_LOAD
#define REBORN_GL_LOAD_OPTIONAL(type, name) reborn_##name = (type)SDL_GL_GetProcAddress(#name);
    REBORN_GL_OPTIONAL(REBORN_GL_LOAD_OPTIONAL)
#undef REBORN_GL_LOAD_OPTIONAL
    return allFound;
}

int GlVersion() {
    GLint major = 0, minor = 0;
    glGetIntegerv(0x821B /* GL_MAJOR_VERSION */, &major);
    glGetIntegerv(0x821C /* GL_MINOR_VERSION */, &minor);
    return major * 10 + minor;
}

bool HasGlExtension(const char* name) {
    return SDL_GL_ExtensionSupported(name) == SDL_TRUE;
}

}  // namespace reborn

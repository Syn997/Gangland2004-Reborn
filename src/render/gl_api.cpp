// render/gl_api.cpp - see gl_api.h
#include "render/gl_api.h"

#include "core/log.h"

// 3. define the pointers
#define REBORN_GL_DEFINE(type, name) type reborn_##name = nullptr;
REBORN_GL_FUNCTIONS(REBORN_GL_DEFINE)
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
    return allFound;
}

bool HasGlExtension(const char* name) {
    return SDL_GL_ExtensionSupported(name) == SDL_TRUE;
}

}  // namespace reborn

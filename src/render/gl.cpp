#include "render/gl.h"
#include "core/log.h"
#include <cstring>

#define GLR_DEFINE(type, name) type glr_##name = nullptr;
GLR_FUNCS(GLR_DEFINE)
#undef GLR_DEFINE

namespace gl
{

    bool LoadGLFunctions()
    {
        bool ok = true;
#define GLR_LOAD(type, name)                            \
    glr_##name = (type)SDL_GL_GetProcAddress(#name);    \
    if (!glr_##name)                                    \
    {                                                   \
        LogError("OpenGL function missing: %s", #name); \
        ok = false;                                     \
    }
        GLR_FUNCS(GLR_LOAD)
#undef GLR_LOAD
        return ok;
    }

    bool HasExtension(const char *name)
    {
        return SDL_GL_ExtensionSupported(name) == SDL_TRUE;
    }

} // namespace gl

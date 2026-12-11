// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  render/backend/gl/gl_api.h - OpenGL 3.3 core function loader
// =====================================================================================================
//  Reborn does not link against an OpenGL library. Every function is fetched at runtime with
//  SDL_GL_GetProcAddress() after the context exists (LoadGlFunctions()), so the same binary runs on
//  any driver and no GL SDK is needed to compile.
//
//  How it works: REBORN_GL_FUNCTIONS lists every function we use. The list is expanded three times:
//    1. here, to declare one function pointer per entry  (reborn_glDrawElements ...)
//    2. here, to #define the normal name to that pointer  (glDrawElements -> reborn_glDrawElements)
//    3. in gl_api.cpp, to define and load the pointers
//  So code simply calls glDrawElements(...) as usual. To use a new GL function, add one line to
//  the list below (the matching PFNGL...PROC typedef comes from SDL_opengl_glext.h).
//
//  Include this header instead of any other GL header.
// =====================================================================================================
#pragma once

#include <SDL.h>
#include <SDL_opengl.h>

// OpenGL 1.0/1.1 functions have no PFNGL...PROC typedef in the headers, so they get ours.
typedef void(APIENTRY* RebornPfnGenTextures)(GLsizei n, GLuint* textures);
typedef void(APIENTRY* RebornPfnDeleteTextures)(GLsizei n, const GLuint* textures);
typedef void(APIENTRY* RebornPfnBindTexture)(GLenum target, GLuint texture);
typedef void(APIENTRY* RebornPfnTexImage2D)(GLenum target, GLint level, GLint internalFormat, GLsizei width,
                                            GLsizei height, GLint border, GLenum format, GLenum type,
                                            const void* pixels);
typedef void(APIENTRY* RebornPfnTexSubImage2D)(GLenum target, GLint level, GLint x, GLint y, GLsizei width,
                                               GLsizei height, GLenum format, GLenum type, const void* pixels);
typedef void(APIENTRY* RebornPfnTexParameteri)(GLenum target, GLenum name, GLint value);
typedef void(APIENTRY* RebornPfnDrawElements)(GLenum mode, GLsizei count, GLenum type, const void* indices);
typedef void(APIENTRY* RebornPfnDrawArrays)(GLenum mode, GLint first, GLsizei count);
typedef void(APIENTRY* RebornPfnViewport)(GLint x, GLint y, GLsizei width, GLsizei height);
typedef void(APIENTRY* RebornPfnClearColor)(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
typedef void(APIENTRY* RebornPfnClear)(GLbitfield mask);
typedef void(APIENTRY* RebornPfnFinish)(void);
typedef void(APIENTRY* RebornPfnEnable)(GLenum cap);
typedef void(APIENTRY* RebornPfnDisable)(GLenum cap);
typedef void(APIENTRY* RebornPfnPolygonOffset)(GLfloat factor, GLfloat units);
typedef void(APIENTRY* RebornPfnPixelStorei)(GLenum name, GLint value);
typedef void(APIENTRY* RebornPfnReadPixels)(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format,
                                            GLenum type, void* pixels);
typedef const GLubyte*(APIENTRY* RebornPfnGetString)(GLenum name);
typedef void(APIENTRY* RebornPfnBlendFunc)(GLenum src, GLenum dst);
typedef void(APIENTRY* RebornPfnDepthMask)(GLboolean flag);
typedef void(APIENTRY* RebornPfnGetIntegerv)(GLenum name, GLint* data);
typedef void(APIENTRY* RebornPfnTexParameterf)(GLenum target, GLenum name, GLfloat value);
typedef GLenum(APIENTRY* RebornPfnGetError)(void);
typedef void(APIENTRY* RebornPfnGetFloatv)(GLenum name, GLfloat* data);
typedef void(APIENTRY* RebornPfnReadBuffer)(GLenum mode);

//                  pointer type                         function name
#define REBORN_GL_FUNCTIONS(X)                                              \
    /* OpenGL 1.x */                                                        \
    X(RebornPfnGenTextures,                  glGenTextures)                 \
    X(RebornPfnDeleteTextures,               glDeleteTextures)              \
    X(RebornPfnBindTexture,                  glBindTexture)                 \
    X(RebornPfnTexImage2D,                   glTexImage2D)                  \
    X(RebornPfnTexSubImage2D,                glTexSubImage2D)               \
    X(RebornPfnTexParameteri,                glTexParameteri)               \
    X(RebornPfnDrawElements,                 glDrawElements)                \
    X(RebornPfnDrawArrays,                   glDrawArrays)                  \
    X(RebornPfnViewport,                     glViewport)                    \
    X(RebornPfnClearColor,                   glClearColor)                  \
    X(RebornPfnClear,                        glClear)                       \
    X(RebornPfnFinish,                       glFinish)                      \
    X(RebornPfnEnable,                       glEnable)                      \
    X(RebornPfnDisable,                      glDisable)                     \
    X(RebornPfnPolygonOffset,                glPolygonOffset)               \
    X(RebornPfnPixelStorei,                  glPixelStorei)                 \
    X(RebornPfnReadPixels,                   glReadPixels)                  \
    X(RebornPfnGetString,                    glGetString)                   \
    X(RebornPfnBlendFunc,                    glBlendFunc)                   \
    X(RebornPfnDepthMask,                    glDepthMask)                   \
    X(RebornPfnGetIntegerv,                  glGetIntegerv)                 \
    X(RebornPfnTexParameterf,                glTexParameterf)               \
    X(RebornPfnGetError,                     glGetError)                    \
    X(RebornPfnGetFloatv,                    glGetFloatv)                   \
    X(RebornPfnReadBuffer,                   glReadBuffer)                  \
    /* shaders */                                                           \
    X(PFNGLCREATESHADERPROC,                 glCreateShader)                \
    X(PFNGLSHADERSOURCEPROC,                 glShaderSource)                \
    X(PFNGLCOMPILESHADERPROC,                glCompileShader)               \
    X(PFNGLGETSHADERIVPROC,                  glGetShaderiv)                 \
    X(PFNGLGETSHADERINFOLOGPROC,             glGetShaderInfoLog)            \
    X(PFNGLDELETESHADERPROC,                 glDeleteShader)                \
    X(PFNGLCREATEPROGRAMPROC,                glCreateProgram)               \
    X(PFNGLATTACHSHADERPROC,                 glAttachShader)                \
    X(PFNGLLINKPROGRAMPROC,                  glLinkProgram)                 \
    X(PFNGLGETPROGRAMIVPROC,                 glGetProgramiv)                \
    X(PFNGLGETPROGRAMINFOLOGPROC,            glGetProgramInfoLog)           \
    X(PFNGLUSEPROGRAMPROC,                   glUseProgram)                  \
    X(PFNGLDELETEPROGRAMPROC,                glDeleteProgram)               \
    X(PFNGLGETUNIFORMLOCATIONPROC,           glGetUniformLocation)          \
    X(PFNGLUNIFORM1IPROC,                    glUniform1i)                   \
    X(PFNGLUNIFORM1FPROC,                    glUniform1f)                   \
    X(PFNGLUNIFORM2FPROC,                    glUniform2f)                   \
    X(PFNGLUNIFORM3FPROC,                    glUniform3f)                   \
    X(PFNGLUNIFORM4FPROC,                    glUniform4f)                   \
    X(PFNGLUNIFORM4FVPROC,                   glUniform4fv)                  \
    X(PFNGLUNIFORMMATRIX4FVPROC,             glUniformMatrix4fv)            \
    /* buffers and vertex arrays */                                         \
    X(PFNGLGENBUFFERSPROC,                   glGenBuffers)                  \
    X(PFNGLBINDBUFFERPROC,                   glBindBuffer)                  \
    X(PFNGLBUFFERDATAPROC,                   glBufferData)                  \
    X(PFNGLBUFFERSUBDATAPROC,                glBufferSubData)               \
    X(PFNGLDELETEBUFFERSPROC,                glDeleteBuffers)               \
    X(PFNGLGENVERTEXARRAYSPROC,              glGenVertexArrays)             \
    X(PFNGLBINDVERTEXARRAYPROC,              glBindVertexArray)             \
    X(PFNGLDELETEVERTEXARRAYSPROC,           glDeleteVertexArrays)          \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC,      glEnableVertexAttribArray)     \
    X(PFNGLVERTEXATTRIBPOINTERPROC,          glVertexAttribPointer)         \
    X(PFNGLVERTEXATTRIBDIVISORPROC,          glVertexAttribDivisor)         \
    X(PFNGLDRAWELEMENTSINSTANCEDPROC,        glDrawElementsInstanced)       \
    X(PFNGLTEXBUFFERPROC,                    glTexBuffer)                   \
    X(PFNGLBLENDFUNCSEPARATEPROC,            glBlendFuncSeparate)           \
    X(PFNGLTEXIMAGE3DPROC,                   glTexImage3D)                  \
    X(PFNGLFRAMEBUFFERTEXTURELAYERPROC,      glFramebufferTextureLayer)     \
    X(PFNGLUNIFORM1IVPROC,                   glUniform1iv)                  \
    /* textures and framebuffers */                                         \
    X(PFNGLACTIVETEXTUREPROC,                glActiveTexture)               \
    X(PFNGLCOMPRESSEDTEXIMAGE2DPROC,         glCompressedTexImage2D)        \
    X(PFNGLGENFRAMEBUFFERSPROC,              glGenFramebuffers)             \
    X(PFNGLDELETEFRAMEBUFFERSPROC,           glDeleteFramebuffers)          \
    X(PFNGLBINDFRAMEBUFFERPROC,              glBindFramebuffer)             \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC,         glFramebufferTexture2D)        \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC,       glCheckFramebufferStatus)      \
    X(PFNGLDRAWBUFFERSPROC,                  glDrawBuffers)                 \
    X(PFNGLBLITFRAMEBUFFERPROC,              glBlitFramebuffer)             \
    X(PFNGLTEXIMAGE2DMULTISAMPLEPROC,        glTexImage2DMultisample)       \
    /* milestone S.2: the velocity buffer next to the colour (a second draw buffer) */ \
    X(PFNGLCOLORMASKIPROC,                   glColorMaski)                  \
    X(PFNGLCLEARBUFFERFVPROC,                glClearBufferfv)

// Milestone G.6: functions of OpenGL 4.x, loaded when present (null otherwise; check before calling).
#define REBORN_GL_OPTIONAL(X)                                               \
    X(PFNGLPROGRAMBINARYPROC,                glProgramBinary)               \
    X(PFNGLGETPROGRAMBINARYPROC,             glGetProgramBinary)            \
    X(PFNGLPROGRAMPARAMETERIPROC,            glProgramParameteri)

// 1. one pointer per function
#define REBORN_GL_DECLARE(type, name) extern type reborn_##name;
REBORN_GL_FUNCTIONS(REBORN_GL_DECLARE)
REBORN_GL_OPTIONAL(REBORN_GL_DECLARE)
#undef REBORN_GL_DECLARE

// 2. route the standard names to our pointers (the system headers may declare the 1.x functions)
#define glGenTextures              reborn_glGenTextures
#define glDeleteTextures           reborn_glDeleteTextures
#define glBindTexture              reborn_glBindTexture
#define glTexImage2D               reborn_glTexImage2D
#define glTexSubImage2D            reborn_glTexSubImage2D
#define glTexParameteri            reborn_glTexParameteri
#define glDrawElements             reborn_glDrawElements
#define glDrawArrays               reborn_glDrawArrays
#define glViewport                 reborn_glViewport
#define glClearColor               reborn_glClearColor
#define glClear                    reborn_glClear
#define glFinish                   reborn_glFinish
#define glEnable                   reborn_glEnable
#define glDisable                  reborn_glDisable
#define glPolygonOffset            reborn_glPolygonOffset
#define glPixelStorei              reborn_glPixelStorei
#define glReadPixels               reborn_glReadPixels
#define glGetString                reborn_glGetString
#define glBlendFunc                reborn_glBlendFunc
#define glDepthMask                reborn_glDepthMask
#define glTexParameterf            reborn_glTexParameterf
#define glGetError                 reborn_glGetError
#define glGetFloatv                reborn_glGetFloatv
#define glReadBuffer               reborn_glReadBuffer
#define glColorMaski               reborn_glColorMaski
#define glClearBufferfv            reborn_glClearBufferfv
#define glBlitFramebuffer          reborn_glBlitFramebuffer
#define glTexImage2DMultisample    reborn_glTexImage2DMultisample
#define glProgramBinary            reborn_glProgramBinary
#define glGetProgramBinary         reborn_glGetProgramBinary
#define glProgramParameteri        reborn_glProgramParameteri
#define glGetIntegerv              reborn_glGetIntegerv
#define glCreateShader             reborn_glCreateShader
#define glShaderSource             reborn_glShaderSource
#define glCompileShader            reborn_glCompileShader
#define glGetShaderiv              reborn_glGetShaderiv
#define glGetShaderInfoLog         reborn_glGetShaderInfoLog
#define glDeleteShader             reborn_glDeleteShader
#define glCreateProgram            reborn_glCreateProgram
#define glAttachShader             reborn_glAttachShader
#define glLinkProgram              reborn_glLinkProgram
#define glGetProgramiv             reborn_glGetProgramiv
#define glGetProgramInfoLog        reborn_glGetProgramInfoLog
#define glUseProgram               reborn_glUseProgram
#define glDeleteProgram            reborn_glDeleteProgram
#define glGetUniformLocation       reborn_glGetUniformLocation
#define glUniform1i                reborn_glUniform1i
#define glUniform1f                reborn_glUniform1f
#define glUniform2f                reborn_glUniform2f
#define glUniform3f                reborn_glUniform3f
#define glUniform4f                reborn_glUniform4f
#define glUniform4fv               reborn_glUniform4fv
#define glUniformMatrix4fv         reborn_glUniformMatrix4fv
#define glGenBuffers               reborn_glGenBuffers
#define glBindBuffer               reborn_glBindBuffer
#define glBufferData               reborn_glBufferData
#define glBufferSubData            reborn_glBufferSubData
#define glDeleteBuffers            reborn_glDeleteBuffers
#define glGenVertexArrays          reborn_glGenVertexArrays
#define glBindVertexArray          reborn_glBindVertexArray
#define glDeleteVertexArrays       reborn_glDeleteVertexArrays
#define glEnableVertexAttribArray  reborn_glEnableVertexAttribArray
#define glVertexAttribPointer      reborn_glVertexAttribPointer
#define glVertexAttribDivisor      reborn_glVertexAttribDivisor
#define glDrawElementsInstanced    reborn_glDrawElementsInstanced
#define glTexBuffer                reborn_glTexBuffer
#define glBlendFuncSeparate        reborn_glBlendFuncSeparate
#define glTexImage3D               reborn_glTexImage3D
#define glFramebufferTextureLayer  reborn_glFramebufferTextureLayer
#define glUniform1iv               reborn_glUniform1iv
#define glActiveTexture            reborn_glActiveTexture
#define glCompressedTexImage2D     reborn_glCompressedTexImage2D
#define glGenFramebuffers          reborn_glGenFramebuffers
#define glDeleteFramebuffers       reborn_glDeleteFramebuffers
#define glBindFramebuffer          reborn_glBindFramebuffer
#define glFramebufferTexture2D     reborn_glFramebufferTexture2D
#define glCheckFramebufferStatus   reborn_glCheckFramebufferStatus
#define glDrawBuffers              reborn_glDrawBuffers

// S3TC texture formats (may be missing from older headers)
#ifndef GL_TEXTURE_MAX_ANISOTROPY
#define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY 0x84FF
#endif

#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif

namespace reborn {

/// Loads every function of REBORN_GL_FUNCTIONS. Needs a current GL context. False if one is missing.
bool LoadGlFunctions();

/// True if the driver reports the extension (e.g. "GL_EXT_texture_compression_s3tc").
bool HasGlExtension(const char* name);
/// The context's OpenGL version as major * 10 + minor (33, 45, 46 ...). Milestone G.6.
int GlVersion();

}  // namespace reborn

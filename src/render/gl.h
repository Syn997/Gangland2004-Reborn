// Gangland Reborn - minimal OpenGL 3.3 core loader (functions fetched through SDL)
#pragma once
#include <SDL.h>
#include <SDL_opengl.h>

typedef void(APIENTRY *GLR_PFN_glGenTextures)(GLsizei n, GLuint *t);
typedef void(APIENTRY *GLR_PFN_glBindTexture)(GLenum t, GLuint id);
typedef void(APIENTRY *GLR_PFN_glTexImage2D)(GLenum t, GLint l, GLint ifmt, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *px);
typedef void(APIENTRY *GLR_PFN_glTexParameteri)(GLenum t, GLenum p, GLint v);
typedef void(APIENTRY *GLR_PFN_glDrawElements)(GLenum m, GLsizei c, GLenum t, const void *i);
typedef void(APIENTRY *GLR_PFN_glViewport)(GLint x, GLint y, GLsizei w, GLsizei h);
typedef void(APIENTRY *GLR_PFN_glClearColor)(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
typedef void(APIENTRY *GLR_PFN_glClear)(GLbitfield m);
typedef void(APIENTRY *GLR_PFN_glEnable)(GLenum c);
typedef void(APIENTRY *GLR_PFN_glDisable)(GLenum c);
typedef void(APIENTRY *GLR_PFN_glPolygonOffset)(GLfloat f, GLfloat u);
typedef void(APIENTRY *GLR_PFN_glPixelStorei)(GLenum p, GLint v);
typedef void(APIENTRY *GLR_PFN_glReadPixels)(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, void *px);
typedef const GLubyte *(APIENTRY *GLR_PFN_glGetString)(GLenum n);
typedef void(APIENTRY *GLR_PFN_glBlendFunc)(GLenum s, GLenum d);
typedef void(APIENTRY *GLR_PFN_glDrawArrays)(GLenum m, GLint f, GLsizei c);
typedef void(APIENTRY *GLR_PFN_glDepthMask)(GLboolean f);

#define GLR_FUNCS(X)                                               \
    X(GLR_PFN_glGenTextures, glGenTextures)                        \
    X(GLR_PFN_glBindTexture, glBindTexture)                        \
    X(GLR_PFN_glTexImage2D, glTexImage2D)                          \
    X(GLR_PFN_glTexParameteri, glTexParameteri)                    \
    X(GLR_PFN_glDrawElements, glDrawElements)                      \
    X(GLR_PFN_glViewport, glViewport)                              \
    X(GLR_PFN_glClearColor, glClearColor)                          \
    X(GLR_PFN_glClear, glClear)                                    \
    X(GLR_PFN_glEnable, glEnable)                                  \
    X(GLR_PFN_glDisable, glDisable)                                \
    X(GLR_PFN_glPolygonOffset, glPolygonOffset)                    \
    X(GLR_PFN_glPixelStorei, glPixelStorei)                        \
    X(GLR_PFN_glReadPixels, glReadPixels)                          \
    X(GLR_PFN_glGetString, glGetString)                            \
    X(GLR_PFN_glBlendFunc, glBlendFunc)                            \
    X(GLR_PFN_glDrawArrays, glDrawArrays)                          \
    X(GLR_PFN_glDepthMask, glDepthMask)                            \
    X(PFNGLCREATESHADERPROC, glCreateShader)                       \
    X(PFNGLSHADERSOURCEPROC, glShaderSource)                       \
    X(PFNGLCOMPILESHADERPROC, glCompileShader)                     \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv)                         \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)               \
    X(PFNGLDELETESHADERPROC, glDeleteShader)                       \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                     \
    X(PFNGLATTACHSHADERPROC, glAttachShader)                       \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram)                         \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                       \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)             \
    X(PFNGLUSEPROGRAMPROC, glUseProgram)                           \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)                     \
    X(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation)           \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)           \
    X(PFNGLUNIFORM1IPROC, glUniform1i)                             \
    X(PFNGLUNIFORM1FPROC, glUniform1f)                             \
    X(PFNGLUNIFORM2FPROC, glUniform2f)                             \
    X(PFNGLUNIFORM3FPROC, glUniform3f)                             \
    X(PFNGLUNIFORM4FPROC, glUniform4f)                             \
    X(PFNGLUNIFORM3FVPROC, glUniform3fv)                           \
    X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv)               \
    X(PFNGLGENBUFFERSPROC, glGenBuffers)                           \
    X(PFNGLBINDBUFFERPROC, glBindBuffer)                           \
    X(PFNGLBUFFERDATAPROC, glBufferData)                           \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)                     \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays)                 \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray)                 \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays)           \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)         \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture)                     \
    X(PFNGLCOMPRESSEDTEXIMAGE2DPROC, glCompressedTexImage2D)       \
    X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap)                   \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers)                 \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer)                 \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D)       \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus)   \
    X(PFNGLDRAWBUFFERSPROC, glDrawBuffers)

#define GLR_DECLARE(type, name) extern type glr_##name;
GLR_FUNCS(GLR_DECLARE)
#undef GLR_DECLARE

// Route the standard names to our pointers (avoids clashing with system GL headers).
#define glGenTextures glr_glGenTextures
#define glBindTexture glr_glBindTexture
#define glTexImage2D glr_glTexImage2D
#define glTexParameteri glr_glTexParameteri
#define glDrawElements glr_glDrawElements
#define glViewport glr_glViewport
#define glClearColor glr_glClearColor
#define glClear glr_glClear
#define glEnable glr_glEnable
#define glDisable glr_glDisable
#define glPolygonOffset glr_glPolygonOffset
#define glPixelStorei glr_glPixelStorei
#define glReadPixels glr_glReadPixels
#define glGetString glr_glGetString
#define glBlendFunc glr_glBlendFunc
#define glDrawArrays glr_glDrawArrays
#define glDepthMask glr_glDepthMask
#define glCreateShader glr_glCreateShader
#define glShaderSource glr_glShaderSource
#define glCompileShader glr_glCompileShader
#define glGetShaderiv glr_glGetShaderiv
#define glGetShaderInfoLog glr_glGetShaderInfoLog
#define glDeleteShader glr_glDeleteShader
#define glCreateProgram glr_glCreateProgram
#define glAttachShader glr_glAttachShader
#define glLinkProgram glr_glLinkProgram
#define glGetProgramiv glr_glGetProgramiv
#define glGetProgramInfoLog glr_glGetProgramInfoLog
#define glUseProgram glr_glUseProgram
#define glDeleteProgram glr_glDeleteProgram
#define glBindAttribLocation glr_glBindAttribLocation
#define glGetUniformLocation glr_glGetUniformLocation
#define glUniform1i glr_glUniform1i
#define glUniform1f glr_glUniform1f
#define glUniform2f glr_glUniform2f
#define glUniform3f glr_glUniform3f
#define glUniform4f glr_glUniform4f
#define glUniform3fv glr_glUniform3fv
#define glUniformMatrix4fv glr_glUniformMatrix4fv
#define glGenBuffers glr_glGenBuffers
#define glBindBuffer glr_glBindBuffer
#define glBufferData glr_glBufferData
#define glDeleteBuffers glr_glDeleteBuffers
#define glGenVertexArrays glr_glGenVertexArrays
#define glBindVertexArray glr_glBindVertexArray
#define glDeleteVertexArrays glr_glDeleteVertexArrays
#define glEnableVertexAttribArray glr_glEnableVertexAttribArray
#define glVertexAttribPointer glr_glVertexAttribPointer
#define glActiveTexture glr_glActiveTexture
#define glCompressedTexImage2D glr_glCompressedTexImage2D
#define glGenerateMipmap glr_glGenerateMipmap
#define glGenFramebuffers glr_glGenFramebuffers
#define glBindFramebuffer glr_glBindFramebuffer
#define glFramebufferTexture2D glr_glFramebufferTexture2D
#define glCheckFramebufferStatus glr_glCheckFramebufferStatus
#define glDrawBuffers glr_glDrawBuffers

namespace gl
{
    bool LoadGLFunctions();
    bool HasExtension(const char *name);
}

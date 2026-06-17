// Loader for post-1.1 OpenGL entry points. On Linux GL 1.x comes from libGL directly
// and the rest via GLX; on Windows opengl32.dll exports only GL 1.1, so everything
// above that (including glActiveTexture) is resolved through wglGetProcAddress.
#pragma once
#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif
#include <GL/gl.h>
#include <GL/glext.h>

#define GLFN_LIST \
    GLFN(PFNGLCREATESHADERPROC,            glCreateShader) \
    GLFN(PFNGLSHADERSOURCEPROC,            glShaderSource) \
    GLFN(PFNGLCOMPILESHADERPROC,           glCompileShader) \
    GLFN(PFNGLGETSHADERIVPROC,             glGetShaderiv) \
    GLFN(PFNGLGETSHADERINFOLOGPROC,        glGetShaderInfoLog) \
    GLFN(PFNGLDELETESHADERPROC,            glDeleteShader) \
    GLFN(PFNGLCREATEPROGRAMPROC,           glCreateProgram) \
    GLFN(PFNGLATTACHSHADERPROC,            glAttachShader) \
    GLFN(PFNGLLINKPROGRAMPROC,             glLinkProgram) \
    GLFN(PFNGLGETPROGRAMIVPROC,            glGetProgramiv) \
    GLFN(PFNGLGETPROGRAMINFOLOGPROC,       glGetProgramInfoLog) \
    GLFN(PFNGLUSEPROGRAMPROC,              glUseProgram) \
    GLFN(PFNGLDELETEPROGRAMPROC,           glDeleteProgram) \
    GLFN(PFNGLGETUNIFORMLOCATIONPROC,      glGetUniformLocation) \
    GLFN(PFNGLUNIFORM1IPROC,               glUniform1i) \
    GLFN(PFNGLUNIFORM1FPROC,               glUniform1f) \
    GLFN(PFNGLUNIFORM2FPROC,               glUniform2f) \
    GLFN(PFNGLUNIFORM3FPROC,               glUniform3f) \
    GLFN(PFNGLUNIFORM4FPROC,               glUniform4f) \
    GLFN(PFNGLUNIFORMMATRIX4FVPROC,        glUniformMatrix4fv) \
    GLFN(PFNGLGENVERTEXARRAYSPROC,         glGenVertexArrays) \
    GLFN(PFNGLBINDVERTEXARRAYPROC,         glBindVertexArray) \
    GLFN(PFNGLDELETEVERTEXARRAYSPROC,      glDeleteVertexArrays) \
    GLFN(PFNGLGENBUFFERSPROC,              glGenBuffers) \
    GLFN(PFNGLBINDBUFFERPROC,              glBindBuffer) \
    GLFN(PFNGLBUFFERDATAPROC,              glBufferData) \
    GLFN(PFNGLBUFFERSUBDATAPROC,           glBufferSubData) \
    GLFN(PFNGLDELETEBUFFERSPROC,           glDeleteBuffers) \
    GLFN(PFNGLVERTEXATTRIBPOINTERPROC,     glVertexAttribPointer) \
    GLFN(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    GLFN(PFNGLGENERATEMIPMAPPROC,          glGenerateMipmap)

// GL 1.2/1.3 entry points the code calls directly. Linux's <GL/gl.h> already declares
// these as real functions exported by libGL, so they must only be loaded as pointers
// on Windows (where <GL/gl.h> stops at GL 1.1).
#ifdef _WIN32
  #define GLFN_LIST_PLATFORM \
    GLFN(PFNGLACTIVETEXTUREPROC,           glActiveTexture)
#else
  #define GLFN_LIST_PLATFORM
#endif

#define GLFN(type, name) extern type name;
GLFN_LIST
GLFN_LIST_PLATFORM
#undef GLFN

bool loadGLFunctions(); // call with a current GL context

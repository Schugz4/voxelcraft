#include "glfn.h"
#ifndef _WIN32
  #include <GL/glx.h>
#endif
#include <cstdio>
#include <cstdint>

#define GLFN(type, name) type name = nullptr;
GLFN_LIST
GLFN_LIST_PLATFORM
#undef GLFN

#ifdef _WIN32
// wglGetProcAddress resolves everything above GL 1.1, but returns a small sentinel
// (0, 1, 2, 3 or -1) on failure; GL 1.1 entry points must come from opengl32.dll.
static void* glGetProc(const char* name) {
    void* p = (void*)wglGetProcAddress(name);
    intptr_t v = (intptr_t)p;
    if (v == 0 || v == 1 || v == 2 || v == 3 || v == -1) {
        static HMODULE gl = LoadLibraryA("opengl32.dll");
        p = gl ? (void*)GetProcAddress(gl, name) : nullptr;
    }
    return p;
}
#else
static void* glGetProc(const char* name) {
    return (void*)glXGetProcAddressARB((const GLubyte*)name);
}
#endif

bool loadGLFunctions() {
    bool ok = true;
#define GLFN(type, name) \
    name = (type)glGetProc(#name); \
    if (!name) { std::fprintf(stderr, "Failed to load GL function: %s\n", #name); ok = false; }
    GLFN_LIST
    GLFN_LIST_PLATFORM
#undef GLFN
    return ok;
}

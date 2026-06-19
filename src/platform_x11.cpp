#include "platform.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <GL/glx.h>
#include <cstdio>
#include <cstring>
#include <ctime>

#ifndef GLX_CONTEXT_MAJOR_VERSION_ARB
#define GLX_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define GLX_CONTEXT_MINOR_VERSION_ARB 0x2092
#endif
#ifndef GLX_CONTEXT_PROFILE_MASK_ARB
#define GLX_CONTEXT_PROFILE_MASK_ARB 0x9126
#define GLX_CONTEXT_CORE_PROFILE_BIT_ARB 0x0001
#endif

typedef GLXContext (*PFNGLXCREATECONTEXTATTRIBS)(Display*, GLXFBConfig, GLXContext, Bool, const int*);
typedef void (*PFNGLXSWAPINTERVALEXT)(Display*, GLXDrawable, int);
typedef int (*PFNGLXSWAPINTERVALMESA)(unsigned int);

static Display* dpy = nullptr;
static Window win = 0;
static GLXContext ctx = nullptr;
static Colormap cmap = 0;
static Atom wmDelete;
static int winW = 1280, winH = 720;
static bool wantClose = false;
static bool captured = false;
static bool focused = true;
static Cursor blankCursor = 0;
static int lastMX = 0, lastMY = 0;
static bool haveLastM = false;

static bool ctxErrorOccurred = false;
static int ctxErrorHandler(Display*, XErrorEvent*) { ctxErrorOccurred = true; return 0; }

static int mapKeysym(KeySym ks) {
    switch (ks) {
        case XK_w: case XK_W: return K_W;
        case XK_a: case XK_A: return K_A;
        case XK_s: case XK_S: return K_S;
        case XK_d: case XK_D: return K_D;
        case XK_space: return K_SPACE;
        case XK_Shift_L: case XK_Shift_R: return K_SHIFT;
        case XK_Control_L: case XK_Control_R: return K_CTRL;
        case XK_Escape: return K_ESC;
        case XK_f: case XK_F: return K_F;
        case XK_t: case XK_T: return K_T;
        case XK_q: case XK_Q: return K_Q;
        case XK_g: case XK_G: return K_G;
        case XK_e: case XK_E: return K_E;
        case XK_n: case XK_N: return K_N;
        case XK_1: return K_1; case XK_2: return K_2; case XK_3: return K_3;
        case XK_4: return K_4; case XK_5: return K_5; case XK_6: return K_6;
        case XK_7: return K_7; case XK_8: return K_8; case XK_9: return K_9;
        case XK_F2: return K_F2;
        case XK_F11: return K_F11;
        case XK_plus: case XK_equal: case XK_KP_Add: return K_PLUS;
        case XK_minus: case XK_KP_Subtract: return K_MINUS;
        default: return -1;
    }
}

bool platInit(int w, int h, const char* title) {
    winW = w; winH = h;
    dpy = XOpenDisplay(nullptr);
    if (!dpy) { std::fprintf(stderr, "Cannot open X display\n"); return false; }

    Bool dar = False;
    XkbSetDetectableAutoRepeat(dpy, True, &dar);

    int scr = DefaultScreen(dpy);

    // Pick a framebuffer config, preferring 4x MSAA.
    int fbAttribsMSAA[] = {
        GLX_X_RENDERABLE, True, GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
        GLX_RENDER_TYPE, GLX_RGBA_BIT, GLX_DOUBLEBUFFER, True,
        GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_DEPTH_SIZE, 24,
        GLX_SAMPLE_BUFFERS, 1, GLX_SAMPLES, 4, None
    };
    int fbAttribsPlain[] = {
        GLX_X_RENDERABLE, True, GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
        GLX_RENDER_TYPE, GLX_RGBA_BIT, GLX_DOUBLEBUFFER, True,
        GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_DEPTH_SIZE, 24, None
    };
    int n = 0;
    GLXFBConfig* configs = glXChooseFBConfig(dpy, scr, fbAttribsMSAA, &n);
    if (!configs || n == 0) {
        if (configs) XFree(configs);
        configs = glXChooseFBConfig(dpy, scr, fbAttribsPlain, &n);
    }
    if (!configs || n == 0) { std::fprintf(stderr, "No usable GLXFBConfig found\n"); return false; }
    GLXFBConfig fbc = configs[0];
    XFree(configs);

    XVisualInfo* vi = glXGetVisualFromFBConfig(dpy, fbc);
    if (!vi) { std::fprintf(stderr, "No visual from FBConfig\n"); return false; }

    Window root = RootWindow(dpy, scr);
    cmap = XCreateColormap(dpy, root, vi->visual, AllocNone);
    XSetWindowAttributes swa = {};
    swa.colormap = cmap;
    swa.event_mask = KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | StructureNotifyMask | FocusChangeMask;
    win = XCreateWindow(dpy, root, 0, 0, w, h, 0, vi->depth, InputOutput, vi->visual,
                        CWColormap | CWEventMask, &swa);
    XFree(vi);
    if (!win) { std::fprintf(stderr, "XCreateWindow failed\n"); return false; }

    XStoreName(dpy, win, title);
    wmDelete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wmDelete, 1);
    XMapWindow(dpy, win);

    // Modern core-profile context, with fallback to legacy creation.
    PFNGLXCREATECONTEXTATTRIBS createCtx =
        (PFNGLXCREATECONTEXTATTRIBS)glXGetProcAddressARB((const GLubyte*)"glXCreateContextAttribsARB");
    ctxErrorOccurred = false;
    int (*oldHandler)(Display*, XErrorEvent*) = XSetErrorHandler(&ctxErrorHandler);
    if (createCtx) {
        int attribs[] = {
            GLX_CONTEXT_MAJOR_VERSION_ARB, 3, GLX_CONTEXT_MINOR_VERSION_ARB, 3,
            GLX_CONTEXT_PROFILE_MASK_ARB, GLX_CONTEXT_CORE_PROFILE_BIT_ARB, None
        };
        ctx = createCtx(dpy, fbc, nullptr, True, attribs);
        XSync(dpy, False);
        if (ctxErrorOccurred) ctx = nullptr;
    }
    if (!ctx) {
        ctxErrorOccurred = false;
        ctx = glXCreateNewContext(dpy, fbc, GLX_RGBA_TYPE, nullptr, True);
        XSync(dpy, False);
        if (ctxErrorOccurred) ctx = nullptr;
    }
    XSetErrorHandler(oldHandler);
    if (!ctx) { std::fprintf(stderr, "Failed to create OpenGL context\n"); return false; }
    glXMakeCurrent(dpy, win, ctx);

    // VSync (best effort).
    PFNGLXSWAPINTERVALEXT siEXT =
        (PFNGLXSWAPINTERVALEXT)glXGetProcAddressARB((const GLubyte*)"glXSwapIntervalEXT");
    if (siEXT) siEXT(dpy, win, 1);
    else {
        PFNGLXSWAPINTERVALMESA siMESA =
            (PFNGLXSWAPINTERVALMESA)glXGetProcAddressARB((const GLubyte*)"glXSwapIntervalMESA");
        if (siMESA) siMESA(1);
    }

    // Invisible cursor for captured mode.
    char zero[8] = {};
    Pixmap blank = XCreateBitmapFromData(dpy, win, zero, 8, 8);
    XColor dummy = {};
    blankCursor = XCreatePixmapCursor(dpy, blank, blank, &dummy, &dummy, 0, 0);
    XFreePixmap(dpy, blank);

    return true;
}

void platShutdown() {
    if (!dpy) return;
    if (captured) platSetCapture(false);
    glXMakeCurrent(dpy, None, nullptr);
    if (ctx) glXDestroyContext(dpy, ctx);
    if (blankCursor) XFreeCursor(dpy, blankCursor);
    if (win) XDestroyWindow(dpy, win);
    if (cmap) XFreeColormap(dpy, cmap);
    XCloseDisplay(dpy);
    dpy = nullptr;
}

void platSetCapture(bool cap) {
    if (cap == captured || !dpy) return;
    if (cap) {
        int res = XGrabPointer(dpy, win, True,
                               ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                               GrabModeAsync, GrabModeAsync, win, blankCursor, CurrentTime);
        if (res != GrabSuccess) return; // window not viewable yet; caller retries
        captured = true;
        XWarpPointer(dpy, None, win, 0, 0, 0, 0, winW / 2, winH / 2);
        lastMX = winW / 2; lastMY = winH / 2;
        haveLastM = true;
        XFlush(dpy);
    } else {
        captured = false;
        XUngrabPointer(dpy, CurrentTime);
        XUndefineCursor(dpy, win);
        haveLastM = false;
        XFlush(dpy);
    }
}

bool platCaptured() { return captured; }
bool platFocused() { return focused; }

void platPoll(Input& in) {
    for (int i = 0; i < K_COUNT; i++) in.pressed[i] = false;
    for (int i = 0; i < 3; i++) in.mbPressed[i] = false;
    in.mouseDX = in.mouseDY = 0;
    in.wheel = 0;

    while (XPending(dpy)) {
        XEvent ev;
        XNextEvent(dpy, &ev);
        switch (ev.type) {
            case KeyPress: {
                KeySym ks = XkbKeycodeToKeysym(dpy, ev.xkey.keycode, 0, 0);
                int k = mapKeysym(ks);
                if (k >= 0) {
                    if (!in.down[k]) in.pressed[k] = true; // filter auto-repeat
                    in.down[k] = true;
                }
                break;
            }
            case KeyRelease: {
                KeySym ks = XkbKeycodeToKeysym(dpy, ev.xkey.keycode, 0, 0);
                int k = mapKeysym(ks);
                if (k >= 0) in.down[k] = false;
                break;
            }
            case ButtonPress: {
                unsigned b = ev.xbutton.button;
                if (b == Button1) { in.mbDown[0] = true; in.mbPressed[0] = true; }
                else if (b == Button3) { in.mbDown[1] = true; in.mbPressed[1] = true; }
                else if (b == Button2) { in.mbDown[2] = true; in.mbPressed[2] = true; }
                else if (b == Button4) in.wheel++;
                else if (b == Button5) in.wheel--;
                break;
            }
            case ButtonRelease: {
                unsigned b = ev.xbutton.button;
                if (b == Button1) in.mbDown[0] = false;
                else if (b == Button3) in.mbDown[1] = false;
                else if (b == Button2) in.mbDown[2] = false;
                break;
            }
            case MotionNotify: {
                if (captured && haveLastM) {
                    in.mouseDX += (float)(ev.xmotion.x - lastMX);
                    in.mouseDY += (float)(ev.xmotion.y - lastMY);
                }
                lastMX = ev.xmotion.x; lastMY = ev.xmotion.y;
                haveLastM = true;
                break;
            }
            case ConfigureNotify:
                winW = ev.xconfigure.width;
                winH = ev.xconfigure.height;
                break;
            case FocusIn: focused = true; break;
            case FocusOut:
                focused = false;
                if (captured) platSetCapture(false);
                // keys may be stuck after focus loss
                for (int i = 0; i < K_COUNT; i++) in.down[i] = false;
                for (int i = 0; i < 3; i++) in.mbDown[i] = false;
                break;
            case ClientMessage:
                if ((Atom)ev.xclient.data.l[0] == wmDelete) wantClose = true;
                break;
        }
    }

    in.mouseX = lastMX; // absolute cursor pos (valid when not captured, for menus)
    in.mouseY = lastMY;

    // Re-center pointer so it never hits the window edge while captured.
    if (captured && (lastMX != winW / 2 || lastMY != winH / 2)) {
        XWarpPointer(dpy, None, win, 0, 0, 0, 0, winW / 2, winH / 2);
        lastMX = winW / 2; lastMY = winH / 2;
        XFlush(dpy);
    }
}

void platSwap() { glXSwapBuffers(dpy, win); }
void platSetTitle(const char* t) { XStoreName(dpy, win, t); XFlush(dpy); }

void platToggleFullscreen() {
    Atom wmState = XInternAtom(dpy, "_NET_WM_STATE", False);
    Atom wmFs = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
    XEvent ev = {};
    ev.type = ClientMessage;
    ev.xclient.window = win;
    ev.xclient.message_type = wmState;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 2; // _NET_WM_STATE_TOGGLE
    ev.xclient.data.l[1] = (long)wmFs;
    XSendEvent(dpy, DefaultRootWindow(dpy), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(dpy);
}

bool platShouldClose() { return wantClose; }
void platRequestClose() { wantClose = true; }
int platWidth() { return winW; }
int platHeight() { return winH; }

double platTime() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

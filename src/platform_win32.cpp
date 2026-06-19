#include "platform.h"
#ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
  #define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#include <cstdio>
#include <cstdint>

// ---- WGL extension constants / typedefs (avoid depending on wglext.h) -------
#define WGL_DRAW_TO_WINDOW_ARB            0x2001
#define WGL_ACCELERATION_ARB             0x2003
#define WGL_FULL_ACCELERATION_ARB        0x2027
#define WGL_SUPPORT_OPENGL_ARB           0x2010
#define WGL_DOUBLE_BUFFER_ARB            0x2011
#define WGL_PIXEL_TYPE_ARB               0x2013
#define WGL_TYPE_RGBA_ARB                0x202B
#define WGL_COLOR_BITS_ARB               0x2014
#define WGL_DEPTH_BITS_ARB               0x2022
#define WGL_STENCIL_BITS_ARB             0x2023
#define WGL_SAMPLE_BUFFERS_ARB           0x2041
#define WGL_SAMPLES_ARB                  0x2042
#define WGL_CONTEXT_MAJOR_VERSION_ARB    0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB    0x2092
#define WGL_CONTEXT_FLAGS_ARB            0x2094
#define WGL_CONTEXT_PROFILE_MASK_ARB     0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x0001

typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARB)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNWGLCHOOSEPIXELFORMATARB)(HDC, const int*, const FLOAT*, UINT, int*, UINT*);
typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXT)(int);

// ---- module state -----------------------------------------------------------
namespace {
const char* WND_CLASS = "VoxelCraftWindow";
HINSTANCE hInst = nullptr;
HWND hwnd = nullptr;
HDC hdc = nullptr;
HGLRC hglrc = nullptr;

int winW = 1280, winH = 720;
bool wantClose = false;
bool captured = false;
bool focused = true;

Input gInput;
int gMouseX = 0, gMouseY = 0; // absolute cursor pos for menus
BYTE rawBuf[64];

LARGE_INTEGER qpcFreq, qpcStart;
WINDOWPLACEMENT prevPlacement = {};

int mapVK(WPARAM vk) {
    switch (vk) {
        case 'W': return K_W;
        case 'A': return K_A;
        case 'S': return K_S;
        case 'D': return K_D;
        case VK_SPACE: return K_SPACE;
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return K_SHIFT;
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return K_CTRL;
        case VK_ESCAPE: return K_ESC;
        case 'F': return K_F;
        case 'T': return K_T;
        case 'Q': return K_Q;
        case 'G': return K_G;
        case 'E': return K_E;
        case 'N': return K_N;
        case '1': return K_1; case '2': return K_2; case '3': return K_3;
        case '4': return K_4; case '5': return K_5; case '6': return K_6;
        case '7': return K_7; case '8': return K_8; case '9': return K_9;
        case VK_F2: return K_F2;
        case VK_F11: return K_F11;
        case VK_OEM_PLUS: case VK_ADD: return K_PLUS;
        case VK_OEM_MINUS: case VK_SUBTRACT: return K_MINUS;
        default: return -1;
    }
}

void clipToWindow() {
    if (!hwnd) return;
    RECT r;
    GetClientRect(hwnd, &r);
    POINT tl{r.left, r.top}, br{r.right, r.bottom};
    ClientToScreen(hwnd, &tl);
    ClientToScreen(hwnd, &br);
    RECT s{tl.x, tl.y, br.x, br.y};
    ClipCursor(&s);
}

LRESULT CALLBACK wndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE:
            wantClose = true;
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            int k = mapVK(wp);
            if (k >= 0) {
                if (!gInput.down[k]) gInput.pressed[k] = true; // filter auto-repeat
                gInput.down[k] = true;
            }
            if (wp == VK_F11) return 0; // swallow so it isn't treated as a system key
            break;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP: {
            int k = mapVK(wp);
            if (k >= 0) gInput.down[k] = false;
            break;
        }
        case WM_LBUTTONDOWN: gInput.mbDown[0] = true; gInput.mbPressed[0] = true; SetCapture(wnd); return 0;
        case WM_RBUTTONDOWN: gInput.mbDown[1] = true; gInput.mbPressed[1] = true; SetCapture(wnd); return 0;
        case WM_MBUTTONDOWN: gInput.mbDown[2] = true; gInput.mbPressed[2] = true; SetCapture(wnd); return 0;
        case WM_LBUTTONUP: gInput.mbDown[0] = false; ReleaseCapture(); return 0;
        case WM_RBUTTONUP: gInput.mbDown[1] = false; ReleaseCapture(); return 0;
        case WM_MBUTTONUP: gInput.mbDown[2] = false; ReleaseCapture(); return 0;
        case WM_MOUSEWHEEL:
            gInput.wheel += GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
            return 0;
        case WM_MOUSEMOVE:
            gMouseX = (int)(short)LOWORD(lp); // client-area cursor pos (for menus)
            gMouseY = (int)(short)HIWORD(lp);
            break;
        case WM_INPUT: {
            if (!captured) break;
            UINT size = 0;
            GetRawInputData((HRAWINPUT)lp, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER));
            if (size == 0 || size > sizeof(rawBuf)) break;
            if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, rawBuf, &size, sizeof(RAWINPUTHEADER)) != size)
                break;
            RAWINPUT* ri = (RAWINPUT*)rawBuf;
            if (ri->header.dwType == RIM_TYPEMOUSE &&
                !(ri->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
                gInput.mouseDX += (float)ri->data.mouse.lLastX;
                gInput.mouseDY += (float)ri->data.mouse.lLastY;
            }
            break;
        }
        case WM_SIZE: {
            int w = LOWORD(lp), h = HIWORD(lp);
            if (w > 0 && h > 0) { winW = w; winH = h; }
            if (captured) clipToWindow();
            return 0;
        }
        case WM_SETFOCUS:
            focused = true;
            if (captured) clipToWindow();
            return 0;
        case WM_KILLFOCUS:
            focused = false;
            if (captured) platSetCapture(false);
            for (int i = 0; i < K_COUNT; i++) gInput.down[i] = false;
            for (int i = 0; i < 3; i++) gInput.mbDown[i] = false;
            return 0;
        case WM_ERASEBKGND:
            return 1; // we paint via GL; avoid flicker
    }
    return DefWindowProc(wnd, msg, wp, lp);
}

// Build a dummy context to fetch the WGL extension entry points.
void loadWglExtensions(PFNWGLCHOOSEPIXELFORMATARB& choose,
                       PFNWGLCREATECONTEXTATTRIBSARB& createCtx,
                       PFNWGLSWAPINTERVALEXT& swapInterval) {
    choose = nullptr; createCtx = nullptr; swapInterval = nullptr;
    HWND dummy = CreateWindowExA(0, WND_CLASS, "dummy", WS_OVERLAPPEDWINDOW,
                                 0, 0, 32, 32, nullptr, nullptr, hInst, nullptr);
    if (!dummy) return;
    HDC ddc = GetDC(dummy);
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    int pf = ChoosePixelFormat(ddc, &pfd);
    SetPixelFormat(ddc, pf, &pfd);
    HGLRC dctx = wglCreateContext(ddc);
    wglMakeCurrent(ddc, dctx);
    // Route through void* so GCC's -Wcast-function-type stays quiet (PROC has a
    // generic signature; this is the standard GL entry-point loading idiom).
    choose = (PFNWGLCHOOSEPIXELFORMATARB)(void*)wglGetProcAddress("wglChoosePixelFormatARB");
    createCtx = (PFNWGLCREATECONTEXTATTRIBSARB)(void*)wglGetProcAddress("wglCreateContextAttribsARB");
    swapInterval = (PFNWGLSWAPINTERVALEXT)(void*)wglGetProcAddress("wglSwapIntervalEXT");
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(dctx);
    ReleaseDC(dummy, ddc);
    DestroyWindow(dummy);
}
} // namespace

// ---- public API -------------------------------------------------------------

bool platInit(int w, int h, const char* title) {
    winW = w; winH = h;
    hInst = GetModuleHandle(nullptr);
    QueryPerformanceFrequency(&qpcFreq);
    QueryPerformanceCounter(&qpcStart);

    WNDCLASSEXA wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = WND_CLASS;
    if (!RegisterClassExA(&wc)) {
        std::fprintf(stderr, "RegisterClassEx failed\n");
        return false;
    }

    PFNWGLCHOOSEPIXELFORMATARB wglChoosePF = nullptr;
    PFNWGLCREATECONTEXTATTRIBSARB wglCreateCtx = nullptr;
    PFNWGLSWAPINTERVALEXT wglSwapInt = nullptr;
    loadWglExtensions(wglChoosePF, wglCreateCtx, wglSwapInt);

    RECT wr = {0, 0, w, h};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    hwnd = CreateWindowExA(0, WND_CLASS, title, WS_OVERLAPPEDWINDOW,
                           CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
                           nullptr, nullptr, hInst, nullptr);
    if (!hwnd) { std::fprintf(stderr, "CreateWindowEx failed\n"); return false; }
    hdc = GetDC(hwnd);

    // Choose a pixel format, preferring 4x MSAA through the ARB path.
    int pixelFormat = 0;
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    if (wglChoosePF) {
        const int attribs[] = {
            WGL_DRAW_TO_WINDOW_ARB, 1, WGL_SUPPORT_OPENGL_ARB, 1, WGL_DOUBLE_BUFFER_ARB, 1,
            WGL_ACCELERATION_ARB, WGL_FULL_ACCELERATION_ARB, WGL_PIXEL_TYPE_ARB, WGL_TYPE_RGBA_ARB,
            WGL_COLOR_BITS_ARB, 32, WGL_DEPTH_BITS_ARB, 24, WGL_STENCIL_BITS_ARB, 8,
            WGL_SAMPLE_BUFFERS_ARB, 1, WGL_SAMPLES_ARB, 4, 0
        };
        UINT num = 0;
        int fmt = 0;
        if (wglChoosePF(hdc, attribs, nullptr, 1, &fmt, &num) && num > 0) pixelFormat = fmt;
    }
    if (!pixelFormat) pixelFormat = ChoosePixelFormat(hdc, &pfd);
    DescribePixelFormat(hdc, pixelFormat, sizeof(pfd), &pfd);
    if (!SetPixelFormat(hdc, pixelFormat, &pfd)) {
        std::fprintf(stderr, "SetPixelFormat failed\n");
        return false;
    }

    // Create a 3.3 core context, falling back to a legacy context.
    if (wglCreateCtx) {
        const int ctxAttribs[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3,
            WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0
        };
        hglrc = wglCreateCtx(hdc, nullptr, ctxAttribs);
    }
    if (!hglrc) hglrc = wglCreateContext(hdc);
    if (!hglrc) { std::fprintf(stderr, "wglCreateContext failed\n"); return false; }
    wglMakeCurrent(hdc, hglrc);
    if (wglSwapInt) wglSwapInt(1); // vsync

    // Relative mouse input for FPS look.
    RAWINPUTDEVICE rid = {};
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02; // generic mouse
    rid.dwFlags = 0;
    rid.hwndTarget = hwnd;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    return true;
}

void platShutdown() {
    if (captured) platSetCapture(false);
    if (hglrc) { wglMakeCurrent(nullptr, nullptr); wglDeleteContext(hglrc); hglrc = nullptr; }
    if (hdc && hwnd) { ReleaseDC(hwnd, hdc); hdc = nullptr; }
    if (hwnd) { DestroyWindow(hwnd); hwnd = nullptr; }
    UnregisterClassA(WND_CLASS, hInst);
}

void platPoll(Input& in) {
    for (int i = 0; i < K_COUNT; i++) gInput.pressed[i] = false;
    for (int i = 0; i < 3; i++) gInput.mbPressed[i] = false;
    gInput.mouseDX = gInput.mouseDY = 0;
    gInput.wheel = 0;

    MSG msg;
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    gInput.mouseX = gMouseX;
    gInput.mouseY = gMouseY;
    in = gInput;
}

void platSwap() { SwapBuffers(hdc); }

void platSetCapture(bool cap) {
    if (cap == captured || !hwnd) return;
    captured = cap;
    if (cap) {
        ShowCursor(FALSE);
        clipToWindow();
    } else {
        ClipCursor(nullptr);
        ShowCursor(TRUE);
    }
}

bool platCaptured() { return captured; }
bool platFocused() { return focused; }

void platSetTitle(const char* t) {
    if (hwnd) SetWindowTextA(hwnd, t);
}

void platToggleFullscreen() {
    DWORD style = GetWindowLong(hwnd, GWL_STYLE);
    if (style & WS_OVERLAPPEDWINDOW) {
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        prevPlacement.length = sizeof(prevPlacement);
        if (GetWindowPlacement(hwnd, &prevPlacement) &&
            GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLong(hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
    } else {
        SetWindowLong(hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd, &prevPlacement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    if (captured) clipToWindow();
}

bool platShouldClose() { return wantClose; }
void platRequestClose() { wantClose = true; }
int platWidth() { return winW; }
int platHeight() { return winH; }

double platTime() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (double)(now.QuadPart - qpcStart.QuadPart) / (double)qpcFreq.QuadPart;
}

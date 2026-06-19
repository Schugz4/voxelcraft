// Window + input abstraction over Xlib/GLX.
#pragma once

enum Key {
    K_W, K_A, K_S, K_D, K_SPACE, K_SHIFT, K_CTRL, K_ESC, K_F, K_T, K_Q, K_G, K_E, K_N,
    K_1, K_2, K_3, K_4, K_5, K_6, K_7, K_8, K_9,
    K_F2, K_F11, K_PLUS, K_MINUS,
    K_COUNT
};

struct Input {
    bool down[K_COUNT] = {};     // currently held
    bool pressed[K_COUNT] = {};  // went down this frame
    float mouseDX = 0, mouseDY = 0;
    int mouseX = 0, mouseY = 0;  // absolute cursor pos in window pixels (for menus)
    int wheel = 0;               // scroll steps this frame (+up)
    bool mbDown[3] = {};         // left, right, middle held
    bool mbPressed[3] = {};      // went down this frame
};

bool platInit(int w, int h, const char* title);
void platShutdown();
void platPoll(Input& in);          // resets per-frame fields, then processes events
void platSwap();
void platSetCapture(bool capture); // grab mouse + hide cursor
bool platCaptured();
bool platFocused();
void platSetTitle(const char* t);
void platToggleFullscreen();
bool platShouldClose();
void platRequestClose();
int  platWidth();
int  platHeight();
double platTime(); // seconds, monotonic

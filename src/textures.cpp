#include "textures.h"
#include "blocks.h"
#include "noise.h"
#include "glfn.h"
#include "vmath.h"
#include <cstring>
#include <cmath>
#include <vector>

namespace {

constexpr int TS = 16;             // tile size in pixels
constexpr int AW = ATLAS_TILES * TS; // atlas width/height

struct Img {
    std::vector<unsigned char> px; // RGBA
    int w, h;
    Img(int W, int H) : px(W * H * 4, 0), w(W), h(H) {}
    // y = 0 is the BOTTOM row (matches GL texture v=0).
    void set(int x, int y, int r, int g, int b, int a = 255) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        unsigned char* p = &px[(y * w + x) * 4];
        p[0] = (unsigned char)(r < 0 ? 0 : r > 255 ? 255 : r);
        p[1] = (unsigned char)(g < 0 ? 0 : g > 255 ? 255 : g);
        p[2] = (unsigned char)(b < 0 ? 0 : b > 255 ? 255 : b);
        p[3] = (unsigned char)(a < 0 ? 0 : a > 255 ? 255 : a);
    }
};

unsigned gSeed = 1;

// deterministic per-pixel jitter in [-1, 1)
float jit(int x, int y, int salt) {
    return (float)(hash3i(x, y, salt, gSeed) & 0xFFFF) / 32768.f - 1.f;
}
// per-pixel uniform in [0,1)
float rnd(int x, int y, int salt) {
    return (float)(hash3i(x, y, salt, gSeed) & 0xFFFF) / 65536.f;
}

struct TilePainter {
    Img& img;
    int ox, oy; // pixel offset of the tile in the atlas
    int salt;
    void set(int x, int y, int r, int g, int b, int a = 255) { img.set(ox + x, oy + y, r, g, b, a); }
    // base color with brightness jitter
    void noisy(int x, int y, int r, int g, int b, int amp, int a = 255) {
        int d = (int)(jit(x, y, salt) * amp);
        set(x, y, r + d, g + d, b + d, a);
    }
};

void paintGrassTop(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            t.noisy(x, y, 106, 176, 76, 16);
            if (rnd(x, y, t.salt + 1) < 0.10f) t.set(x, y, 88, 152, 60);
        }
}
void paintDirt(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            t.noisy(x, y, 134, 96, 67, 13);
            float r = rnd(x, y, t.salt + 1);
            if (r < 0.08f) t.set(x, y, 105, 72, 48);
            else if (r > 0.94f) t.set(x, y, 158, 118, 84);
        }
}
void paintGrassSide(TilePainter t) {
    paintDirt(t);
    for (int x = 0; x < TS; x++) {
        int depth = 2 + (int)(rnd(x, 0, t.salt + 7) * 3.f); // grass overhang 2-4 px
        for (int dy = 0; dy < depth; dy++) {
            int y = TS - 1 - dy;
            int d = (int)(jit(x, y, t.salt + 8) * 14);
            t.set(x, y, 100 + d, 168 + d, 70 + d);
        }
    }
}
void paintStone(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            int coarse = (int)(jit(x >> 2, y >> 2, t.salt + 2) * 10);
            int fine = (int)(jit(x, y, t.salt) * 8);
            int v = 127 + coarse + fine;
            t.set(x, y, v, v, v + 2);
        }
}
void paintCobble(TilePainter t) {
    // jittered voronoi stones
    const int N = 6;
    int sx[N], sy[N], sc[N];
    for (int i = 0; i < N; i++) {
        sx[i] = (int)(rnd(i, 1, t.salt) * TS);
        sy[i] = (int)(rnd(i, 2, t.salt) * TS);
        sc[i] = 105 + (int)(rnd(i, 3, t.salt) * 50.f);
    }
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            float d1 = 1e9f, d2 = 1e9f; int ci = 0;
            for (int i = 0; i < N; i++) {
                // wrapped distance so the tile repeats
                float dx = std::fabs((float)(x - sx[i])); if (dx > TS / 2) dx = TS - dx;
                float dy = std::fabs((float)(y - sy[i])); if (dy > TS / 2) dy = TS - dy;
                float d = dx * dx + dy * dy;
                if (d < d1) { d2 = d1; d1 = d; ci = i; }
                else if (d < d2) d2 = d;
            }
            int v = sc[ci] + (int)(jit(x, y, t.salt) * 7);
            if (std::sqrt(d2) - std::sqrt(d1) < 1.1f) v = 72; // gap between stones
            t.set(x, y, v, v, v);
        }
}
void paintPlanks(TilePainter t) {
    for (int y = 0; y < TS; y++) {
        int board = y / 4;
        int tone = (int)(jit(board, 0, t.salt + 4) * 10);
        int seamX = (int)(rnd(board, 5, t.salt) * TS);
        for (int x = 0; x < TS; x++) {
            int g = (int)(jit(x, board, t.salt + 6) * 7); // grain follows columns
            int r = 170 + tone + g, gg = 134 + tone + g, b = 84 + tone + g;
            if (y % 4 == 3) { r = 116; gg = 89; b = 55; }       // horizontal seam
            else if (x == seamX) { r -= 38; gg -= 30; b -= 20; } // board end
            t.set(x, y, r, gg, b);
        }
    }
}
void paintLogSide(TilePainter t) {
    for (int x = 0; x < TS; x++) {
        int streak = (int)(jit(x, 0, t.salt + 3) * 12);
        for (int y = 0; y < TS; y++) {
            int d = streak + (int)(jit(x, y, t.salt) * 6);
            int r = 107 + d, g = 84 + d, b = 52 + d;
            if (rnd(x, y, t.salt + 9) < 0.05f) { r -= 30; g -= 26; b -= 18; }
            t.set(x, y, r, g, b);
        }
    }
}
void paintLogTop(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            float d = std::sqrt((x - 7.5f) * (x - 7.5f) + (y - 7.5f) * (y - 7.5f));
            int j = (int)(jit(x, y, t.salt) * 6);
            if (d > 6.6f) t.set(x, y, 107 + j, 84 + j, 52 + j); // bark rim
            else if (((int)(d * 1.7f)) & 1) t.set(x, y, 150 + j, 116 + j, 65 + j);
            else t.set(x, y, 186 + j, 150 + j, 96 + j);
        }
}
void paintLeaves(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            float r = rnd(x, y, t.salt + 1);
            if (r < 0.18f) { t.set(x, y, 0, 0, 0, 0); continue; } // holes
            int d = (int)(jit(x, y, t.salt) * 17);
            if (r > 0.90f) t.set(x, y, 86 + d, 168 + d, 58 + d);
            else t.set(x, y, 48 + d, 126 + d, 36 + d);
        }
}
void paintSand(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            t.noisy(x, y, 218, 203, 158, 9);
            if (rnd(x, y, t.salt + 1) < 0.06f) t.set(x, y, 189, 172, 124);
        }
}
void paintWater(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            int wave = (int)(7.0 * std::sin((y + jit(x, 0, t.salt + 2) * 2.5f) * 0.85f));
            int d = (int)(jit(x, y, t.salt) * 6) + wave;
            t.set(x, y, 46 + d, 96 + d, 182 + d, 176);
        }
}
void paintGlass(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            bool frame = x == 0 || y == 0 || x == TS - 1 || y == TS - 1;
            if (frame) t.set(x, y, 222, 234, 240);
            else if (x + y == 19 || x + y == 20) t.set(x, y, 235, 245, 250, 110); // streak
            else t.set(x, y, 255, 255, 255, 0);
        }
}
void paintSnowSide(TilePainter t) {
    paintDirt(t);
    for (int x = 0; x < TS; x++) {
        int depth = 3 + (int)(rnd(x, 0, t.salt + 7) * 3.f);
        for (int dy = 0; dy < depth; dy++) {
            int y = TS - 1 - dy;
            int d = (int)(jit(x, y, t.salt + 8) * 6);
            t.set(x, y, 235 + d, 240 + d, 247 + d);
        }
    }
}
void paintSnow(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.noisy(x, y, 237, 241, 248, 6);
}
void paintBedrock(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            int coarse = (int)(jit(x >> 1, y >> 1, t.salt + 2) * 26);
            int v = 62 + coarse + (int)(jit(x, y, t.salt) * 10);
            t.set(x, y, v, v, v);
        }
}
void paintOre(TilePainter t, int r, int g, int b) {
    paintStone(t);
    for (int i = 0; i < 5; i++) {
        int cx = 1 + (int)(rnd(i, 11, t.salt) * (TS - 3));
        int cy = 1 + (int)(rnd(i, 12, t.salt) * (TS - 3));
        // small irregular blob
        t.set(cx, cy, r, g, b);
        t.set(cx + 1, cy, r - 14, g - 14, b - 14);
        t.set(cx, cy + 1, r - 8, g - 8, b - 8);
        if (rnd(i, 13, t.salt) > 0.5f) t.set(cx + 1, cy + 1, r - 20, g - 20, b - 20);
        if (rnd(i, 14, t.salt) > 0.6f) t.set(cx - 1, cy, r - 10, g - 10, b - 10);
    }
}
void paintGlowstone(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            t.noisy(x, y, 196, 152, 88, 14);
            if (rnd(x, y, t.salt + 1) < 0.18f) t.set(x, y, 252, 226, 150);
        }
}
void paintTorch(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    for (int y = 0; y <= 9; y++) {
        t.set(7, y, 122, 94, 56);
        t.set(8, y, 96, 72, 42);
    }
    t.set(7, 10, 255, 180, 64); t.set(8, 10, 255, 180, 64);
    t.set(7, 11, 255, 222, 110); t.set(8, 11, 255, 222, 110);
    t.set(7, 12, 255, 250, 200); t.set(8, 12, 255, 244, 170);
}
void paintTallGrass(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    for (int i = 0; i < 10; i++) {
        int bx = 1 + (int)(rnd(i, 21, t.salt) * (TS - 2));
        int h = 5 + (int)(rnd(i, 22, t.salt) * 9.f);
        int lean = rnd(i, 23, t.salt) > 0.5f ? 1 : -1;
        int d = (int)(jit(i, 0, t.salt) * 18);
        for (int y = 0; y < h; y++) {
            int x = bx + (y > h * 2 / 3 ? lean : 0);
            t.set(x, y, 70 + d, 150 + d, 56 + d);
        }
    }
}
void paintFlower(TilePainter t, int pr, int pg, int pb, int cr, int cg, int cb) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    for (int y = 0; y < 8; y++) t.set(7, y, 62, 128, 48); // stem
    t.set(6, 3, 70, 142, 54); t.set(8, 5, 70, 142, 54);   // leaves on stem
    int cx = 7, cy = 10;
    // petals: plus shape + diagonals
    for (int d = -1; d <= 1; d++) {
        t.set(cx + d, cy - 2, pr, pg, pb); t.set(cx + d, cy + 2, pr, pg, pb);
        t.set(cx - 2, cy + d, pr, pg, pb); t.set(cx + 2, cy + d, pr, pg, pb);
        for (int e = -1; e <= 1; e++) if (d || e) t.set(cx + d, cy + e, pr, pg, pb);
    }
    t.set(cx, cy, cr, cg, cb); // center
}
void paintCactusSide(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            int d = (int)(jit(x, y, t.salt) * 8);
            int r = 58 + d, g = 138 + d, b = 60 + d;
            if (x % 4 == 1) { r -= 16; g -= 28; b -= 16; }
            if (x % 4 == 3) { r += 14; g += 18; b += 12; }
            if (rnd(x, y, t.salt + 1) < 0.04f) { r = 228; g = 238; b = 218; } // spines
            t.set(x, y, r, g, b);
        }
}
void paintCactusTop(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            int d = (int)(jit(x, y, t.salt) * 7);
            bool rim = x == 0 || y == 0 || x == TS - 1 || y == TS - 1;
            if (rim) t.set(x, y, 44 + d, 110 + d, 46 + d);
            else if (x >= 6 && x <= 9 && y >= 6 && y <= 9) t.set(x, y, 96 + d, 178 + d, 92 + d);
            else t.set(x, y, 62 + d, 146 + d, 64 + d);
        }
}
void paintBricks(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            int row = y / 4;
            bool mortarH = (y % 4 == 3);
            bool mortarV = ((x + (row % 2) * 4) % 8 == 7);
            if (mortarH || mortarV) t.noisy(x, y, 184, 175, 166, 6);
            else t.noisy(x, y, 151, 75, 61, 9);
        }
}
void paintWhite(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 255, 255, 255);
}
void paintSun(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            float d = std::max(std::fabs(x - 7.5f), std::fabs(y - 7.5f));
            if (d > 7.2f) t.set(x, y, 255, 240, 190, 120);
            else t.set(x, y, 255, 244, 200, 255);
        }
}
void paintMoon(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            int d = (int)(jit(x >> 1, y >> 1, t.salt) * 10);
            t.set(x, y, 208 + d, 214 + d, 226 + d, 235);
        }
}

// Destroy-stage overlay: dark fractures on transparent. Cracks radiate outward from
// the tile center in evenly-spread directions, so every block face shows balanced
// cracks. Each stage grows the same rays a little longer (a strict superset), giving
// a smooth progression that reaches the edges by the final stage.
void paintCrack(TilePainter t, int stage) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);

    const int SALT = 0x5A17;                 // fixed: identical geometry for every stage
    const int RAYS = 8;                      // fractures spread around the full circle
    const float frac = (float)(stage + 1) / BREAK_STAGES;
    const float cx = 7.5f, cy = 7.5f;        // tile center

    auto px = [&](int x, int y, int a) {     // keep the strongest crack pixel
        if (x < 0 || y < 0 || x >= TS || y >= TS) return;
        unsigned char* p = &t.img.px[((t.oy + y) * t.img.w + (t.ox + x)) * 4];
        if (a > p[3]) { p[0] = 22; p[1] = 18; p[2] = 15; p[3] = (unsigned char)a; }
    };

    // central crater, present from the first stage
    px(7, 7, 210); px(8, 7, 175); px(7, 8, 175); px(8, 8, 200);

    for (int r = 0; r < RAYS; r++) {
        // base direction spread evenly around the circle (+ small per-ray offset)
        float baseAng = ((float)r + (rnd(r, 0, SALT) - 0.5f) * 0.7f) / RAYS * 6.2831853f;
        float full = 5.6f + rnd(r, 1, SALT) * 2.4f;   // this ray's length when fully broken
        float len = full * frac;
        int steps = (int)(len / 0.9f + 0.5f);
        float x = cx, y = cy;
        for (int s = 0; s < steps; s++) {
            // jitter around the FIXED base direction so the ray stays headed outward
            float ang = baseAng + (rnd(r, 10 + s, SALT) - 0.5f) * 0.8f;
            x += std::cos(ang) * 0.9f;
            y += std::sin(ang) * 0.9f;
            int xi = (int)(x + 0.5f), yi = (int)(y + 0.5f);
            int a = 205 - s * 5;                       // fade slightly toward the tips
            px(xi, yi, a < 130 ? 130 : a);
            if (s < steps - 1) px(xi + (s & 1), yi + ((s + 1) & 1), 120); // a little body
        }
    }
}

void paintApple(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            float dx = x - 7.5f, dy = y - 6.5f;
            float r = std::sqrt(dx * dx + dy * dy * 0.92f);
            if (r > 5.7f) continue;
            int s = (int)((-dx - dy) * 3.f);            // light from upper-left
            int red = 200 + s, g = 44 + s / 3, b = 44 + s / 3;
            if (r > 5.0f) { red -= 40; g -= 10; b -= 10; } // darker rim
            t.set(x, y, red, g, b);
            if (dx < -0.5f && dy > 0.5f && r < 3.4f) t.set(x, y, 238, 150, 150); // highlight
        }
    t.set(7, 12, 96, 64, 32); t.set(7, 13, 104, 70, 36); t.set(8, 12, 92, 60, 30); // stem
    t.set(9, 12, 74, 156, 64); t.set(10, 12, 92, 176, 78);                          // leaf
}

void paintHeart(TilePainter t, int kind) { // 0=empty container, 1=full, 2=half
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    auto inH = [](int x, int y) {
        float u = (x - 7.5f) / 6.2f, v = (y - 9.0f) / 6.2f;
        float a = u * u + v * v - 1.f;
        return a * a * a - u * u * v * v * v <= 0.f;
    };
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            if (!inH(x, y)) continue;
            bool edge = !inH(x - 1, y) || !inH(x + 1, y) || !inH(x, y - 1) || !inH(x, y + 1);
            bool empty = (kind == 0) || (kind == 2 && x >= 8);
            int r = empty ? 58 : 216, g = empty ? 58 : 46, b = empty ? 66 : 50;
            if (edge) { r = r * 9 / 20; g = g * 9 / 20; b = b * 9 / 20; }
            t.set(x, y, r, g, b);
            if (!empty && x >= 3 && x <= 5 && y >= 10 && y <= 12) t.set(x, y, 247, 150, 150);
        }
}

void paintFood(TilePainter t, int kind) { // drumstick: 0=empty,1=full,2=half
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    auto inMeat = [](int x, int y) {
        float dx = x - 9.0f, dy = y - 9.0f;
        return dx * dx + dy * dy < 21.f;
    };
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            if (!inMeat(x, y)) continue;
            bool edge = !inMeat(x - 1, y) || !inMeat(x + 1, y) || !inMeat(x, y - 1) || !inMeat(x, y + 1);
            bool empty = (kind == 0) || (kind == 2 && x >= 9);
            int r = empty ? 60 : 158, g = empty ? 60 : 100, b = empty ? 66 : 58;
            if (edge) { r = r / 2; g = g / 2; b = b / 2; }
            t.set(x, y, r, g, b);
            if (!empty && (x - 8) * (x - 8) + (y - 11) * (y - 11) < 3) t.set(x, y, 196, 132, 82);
        }
    int bc = (kind == 0) ? 84 : 228;                    // bone nub, lower-left
    t.set(4, 4, bc, bc, bc - 12); t.set(3, 5, bc, bc, bc - 12); t.set(5, 3, bc, bc, bc - 12);
    t.set(5, 4, bc, bc, bc - 12); t.set(4, 5, bc - 24, bc - 24, bc - 30);
}

void paintMeat(TilePainter t, bool pork) { // raw cut of meat with a bone
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    int mr = pork ? 226 : 168, mg = pork ? 120 : 60, mb = pork ? 124 : 58; // pink vs red raw
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            float dx = (x - 8.0f) / 6.4f, dy = (y - 7.5f) / 5.6f;
            if (dx * dx + dy * dy > 1.f) continue;
            int s = (int)(jit(x, y, t.salt) * 16);
            int r = mr + s, g = mg + s, b = mb + s;
            bool edge = dx * dx + dy * dy > 0.74f;
            if (edge) { r = r * 6 / 10; g = g * 6 / 10; b = b * 6 / 10; }  // seared rim
            if (rnd(x, y, t.salt + 3) < 0.16f) { r += 26; g += 14; b += 14; } // fat fleck
            t.set(x, y, r, g, b);
        }
    for (int i = 0; i < 4; i++) t.set(11 + (i & 1), 3 + i, 236, 232, 214); // bone nub
}

void paintStick(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    for (int i = 0; i < 12; i++) {              // diagonal wooden stick
        int x = 3 + i, y = 2 + i;
        int d = (int)(jit(i, 0, t.salt) * 14);
        t.set(x, y, 138 + d, 96 + d, 52 + d);
        t.set(x, y + 1, 116 + d, 80 + d, 42 + d);
    }
}

void paintCoal(TilePainter t) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            float dx = x - 7.5f, dy = y - 7.5f;
            if (dx * dx + dy * dy > 36.f) continue;
            int d = (int)(jit(x, y, t.salt) * 18);
            int v = 34 + d;
            if (rnd(x, y, t.salt + 5) < 0.14f) v += 40; // glint
            t.set(x, y, v, v, v + 4);
        }
}

void paintIronIngot(TilePainter t) {           // a smelted silver bar
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    for (int y = 4; y < 11; y++) {
        int inset = (y >= 9) ? 1 : 0;          // slightly narrower top (trapezoid)
        for (int x = 3 + inset; x < 13 - inset; x++) {
            int base = y >= 9 ? 222 : (y <= 5 ? 150 : 196);
            int d = (int)(jit(x, y, t.salt) * 8);
            bool edge = x == 3 + inset || x == 12 - inset || y == 4 || y == 10;
            int v = base + d - (edge ? 44 : 0);
            t.set(x, y, v, v, v + 7);
        }
    }
}

void paintTool(TilePainter t, int kind, int mr, int mg, int mb) { // 0 sword,1 pick,2 axe
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) t.set(x, y, 0, 0, 0, 0);
    auto wood = [&](int x, int y) {
        int d = (int)(jit(x, y, t.salt + 3) * 9);
        t.set(x, y, 120 + d, 84 + d, 48 + d);
    };
    auto head = [&](int x, int y, bool dark) {
        int d = (int)(jit(x, y, t.salt) * 10) - (dark ? 34 : 0);
        t.set(x, y, mr + d, mg + d, mb + d);
    };
    if (kind == 0) {                          // sword, blade pointing up
        for (int y = 1; y <= 3; y++) { wood(7, y); wood(8, y); }
        for (int x = 5; x <= 10; x++) t.set(x, 4, 92, 62, 34); // crossguard
        for (int y = 5; y <= 13; y++) { head(7, y, false); head(8, y, true); }
        head(7, 14, false); head(8, 14, true); head(7, 15, false);
    } else if (kind == 1) {                   // pickaxe, head bar across the top
        for (int y = 1; y <= 10; y++) { wood(7, y); wood(8, y); }
        for (int x = 3; x <= 12; x++) { head(x, 12, false); head(x, 13, x >= 8); }
        head(2, 11, false); head(3, 14, false); head(13, 11, true); head(12, 14, true);
    } else {                                  // axe, blade to the left of the handle
        for (int y = 1; y <= 11; y++) { wood(7, y); wood(8, y); }
        for (int y = 8; y <= 13; y++)
            for (int x = 3; x <= 6; x++) {
                if (x == 3 && (y == 8 || y == 13)) continue; // round corners
                head(x, y, x <= 3);
            }
    }
}

void paintBubble(TilePainter t, bool pop) {
    for (int y = 0; y < TS; y++)
        for (int x = 0; x < TS; x++) {
            float dx = x - 7.5f, dy = y - 7.5f;
            float r = std::sqrt(dx * dx + dy * dy);
            if (r < 6.3f && r > 3.7f) t.set(x, y, 176, 214, 242, pop ? 110 : 220); // ring
            else if (r <= 3.7f) t.set(x, y, 120, 182, 226, pop ? 50 : 110);        // inner
            else t.set(x, y, 0, 0, 0, 0);
            if (!pop && dx < -2.f && dy > 2.f && r < 6.f && r > 3.9f) t.set(x, y, 238, 248, 255, 235);
        }
}

} // namespace

unsigned createAtlasTexture(unsigned seed) {
    gSeed = seed * 2654435761u + 1;
    Img img(AW, AW);

    auto painter = [&](int tile) {
        return TilePainter{img, (tile % ATLAS_TILES) * TS, (tile / ATLAS_TILES) * TS, tile * 977 + 13};
    };
    paintGrassTop(painter(T_GRASS_TOP));
    paintGrassSide(painter(T_GRASS_SIDE));
    paintDirt(painter(T_DIRT));
    paintStone(painter(T_STONE));
    paintCobble(painter(T_COBBLE));
    paintPlanks(painter(T_PLANKS));
    paintLogSide(painter(T_LOG_SIDE));
    paintLogTop(painter(T_LOG_TOP));
    paintLeaves(painter(T_LEAVES));
    paintSand(painter(T_SAND));
    paintWater(painter(T_WATER));
    paintGlass(painter(T_GLASS));
    paintSnowSide(painter(T_SNOW_SIDE));
    paintSnow(painter(T_SNOW));
    paintBedrock(painter(T_BEDROCK));
    paintOre(painter(T_COAL), 44, 44, 44);
    paintOre(painter(T_IRON), 210, 166, 130);
    paintOre(painter(T_DIAMOND), 102, 222, 212);
    paintGlowstone(painter(T_GLOWSTONE));
    paintTorch(painter(T_TORCH));
    paintTallGrass(painter(T_TALLGRASS));
    paintFlower(painter(T_FLOWER_R), 206, 52, 46, 255, 220, 90);
    paintFlower(painter(T_FLOWER_Y), 226, 196, 38, 196, 144, 28);
    paintCactusSide(painter(T_CACTUS_SIDE));
    paintCactusTop(painter(T_CACTUS_TOP));
    paintBricks(painter(T_BRICKS));
    paintWhite(painter(T_WHITE));
    paintSun(painter(T_SUN));
    paintMoon(painter(T_MOON));
    for (int s = 0; s < BREAK_STAGES; s++) paintCrack(painter(T_CRACK_0 + s), s);
    paintApple(painter(T_APPLE));
    paintHeart(painter(T_HEART_BG), 0);
    paintHeart(painter(T_HEART_FULL), 1);
    paintHeart(painter(T_HEART_HALF), 2);
    paintFood(painter(T_FOOD_BG), 0);
    paintFood(painter(T_FOOD_FULL), 1);
    paintFood(painter(T_FOOD_HALF), 2);
    paintBubble(painter(T_BUBBLE), false);
    paintBubble(painter(T_BUBBLE_POP), true);
    paintMeat(painter(T_BEEF), false);
    paintMeat(painter(T_PORK), true);
    paintStick(painter(T_STICK));
    paintCoal(painter(T_COAL_ITEM));
    paintIronIngot(painter(T_IRON_INGOT));
    const int WD[3] = {170, 126, 72}, ST[3] = {124, 124, 130}, IR[3] = {206, 206, 214};
    paintTool(painter(T_SWORD_W), 0, WD[0], WD[1], WD[2]);
    paintTool(painter(T_SWORD_S), 0, ST[0], ST[1], ST[2]);
    paintTool(painter(T_SWORD_I), 0, IR[0], IR[1], IR[2]);
    paintTool(painter(T_PICK_W), 1, WD[0], WD[1], WD[2]);
    paintTool(painter(T_PICK_S), 1, ST[0], ST[1], ST[2]);
    paintTool(painter(T_PICK_I), 1, IR[0], IR[1], IR[2]);
    paintTool(painter(T_AXE_W), 2, WD[0], WD[1], WD[2]);
    paintTool(painter(T_AXE_S), 2, ST[0], ST[1], ST[2]);
    paintTool(painter(T_AXE_I), 2, IR[0], IR[1], IR[2]);

    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, AW, AW, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return tex;
}

unsigned createCloudTexture(unsigned seed) {
    const int W = 128;
    Img img(W, W);
    for (int y = 0; y < W; y++)
        for (int x = 0; x < W; x++) {
            float v = tileableFbm(x / 16.f, y / 16.f, 8, seed ^ 0xC10D5u, 4);
            img.set(x, y, 255, 255, 255, v > 0.555f ? 235 : 0);
        }

    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, W, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return tex;
}

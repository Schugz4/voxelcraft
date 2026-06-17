#include "noise.h"
#include <cmath>
#include <random>

static inline float fade(float t) { return t * t * t * (t * (t * 6.f - 15.f) + 10.f); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

static inline float grad3(int hash, float x, float y, float z) {
    int h = hash & 15;
    float u = h < 8 ? x : y;
    float v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
    return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}

void Perlin::seed(uint64_t s) {
    int p[256];
    for (int i = 0; i < 256; i++) p[i] = i;
    std::mt19937_64 rng(s);
    for (int i = 255; i > 0; i--) {
        int j = (int)(rng() % (uint64_t)(i + 1));
        int t = p[i]; p[i] = p[j]; p[j] = t;
    }
    for (int i = 0; i < 512; i++) perm[i] = p[i & 255];
}

float Perlin::noise3(float x, float y, float z) const {
    int X = (int)std::floor(x) & 255, Y = (int)std::floor(y) & 255, Z = (int)std::floor(z) & 255;
    x -= std::floor(x); y -= std::floor(y); z -= std::floor(z);
    float u = fade(x), v = fade(y), w = fade(z);
    int A = perm[X] + Y, AA = perm[A] + Z, AB = perm[A + 1] + Z;
    int B = perm[X + 1] + Y, BA = perm[B] + Z, BB = perm[B + 1] + Z;
    return lerpf(
        lerpf(lerpf(grad3(perm[AA], x, y, z),     grad3(perm[BA], x - 1, y, z), u),
              lerpf(grad3(perm[AB], x, y - 1, z), grad3(perm[BB], x - 1, y - 1, z), u), v),
        lerpf(lerpf(grad3(perm[AA + 1], x, y, z - 1),     grad3(perm[BA + 1], x - 1, y, z - 1), u),
              lerpf(grad3(perm[AB + 1], x, y - 1, z - 1), grad3(perm[BB + 1], x - 1, y - 1, z - 1), u), v),
        w);
}

float Perlin::noise2(float x, float y) const { return noise3(x, y, 0.f); }

float Perlin::fbm2(float x, float y, int octaves) const {
    float sum = 0, amp = 1, freq = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += noise2(x * freq, y * freq) * amp;
        norm += amp;
        amp *= 0.5f; freq *= 2.f;
    }
    return sum / norm;
}

float Perlin::fbm3(float x, float y, float z, int octaves) const {
    float sum = 0, amp = 1, freq = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += noise3(x * freq, y * freq, z * freq) * amp;
        norm += amp;
        amp *= 0.5f; freq *= 2.f;
    }
    return sum / norm;
}

// --- tileable value noise -------------------------------------------------

static float valueNoiseWrapped(float x, float y, int period, uint32_t seed) {
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float fx = x - xi, fy = y - yi;
    auto lat = [&](int ix, int iy) {
        ix = ((ix % period) + period) % period;
        iy = ((iy % period) + period) % period;
        return (float)(hash2i(ix, iy, seed) & 0xFFFF) / 65535.f;
    };
    float u = fade(fx), v = fade(fy);
    return lerpf(lerpf(lat(xi, yi), lat(xi + 1, yi), u),
                 lerpf(lat(xi, yi + 1), lat(xi + 1, yi + 1), u), v);
}

float tileableFbm(float x, float y, int period, uint32_t seed, int octaves) {
    float sum = 0, amp = 1, norm = 0;
    int per = period;
    float fx = x, fy = y;
    for (int i = 0; i < octaves; i++) {
        sum += valueNoiseWrapped(fx, fy, per, seed + i * 131) * amp;
        norm += amp;
        amp *= 0.5f; fx *= 2.f; fy *= 2.f; per *= 2;
    }
    return sum / norm; // [0,1]
}

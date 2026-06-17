// Perlin noise (improved, 2D/3D + fbm), integer hashing, and tileable value noise for clouds.
#pragma once
#include <cstdint>

struct Perlin {
    int perm[512];
    void seed(uint64_t s);
    float noise2(float x, float y) const;            // ~[-1, 1]
    float noise3(float x, float y, float z) const;   // ~[-1, 1]
    float fbm2(float x, float y, int octaves) const; // normalized to ~[-1, 1]
    float fbm3(float x, float y, float z, int octaves) const;
};

// Fast deterministic integer hashes for feature placement (trees, ores, bedrock...).
inline uint32_t hashU32(uint32_t a) {
    a ^= a >> 16; a *= 0x7feb352dU; a ^= a >> 15; a *= 0x846ca68bU; a ^= a >> 16;
    return a;
}
inline uint32_t hash2i(int x, int z, uint32_t s) {
    return hashU32((uint32_t)x * 0x8da6b343U ^ (uint32_t)z * 0xd8163841U ^ s * 0xcb1ab31fU);
}
inline uint32_t hash3i(int x, int y, int z, uint32_t s) {
    return hashU32((uint32_t)x * 0x8da6b343U ^ (uint32_t)y * 0x02e5be93U ^ (uint32_t)z * 0xd8163841U ^ s * 0xcb1ab31fU);
}

// Tileable fbm value noise on a wrapping lattice; period must be a power of two.
float tileableFbm(float x, float y, int period, uint32_t seed, int octaves);

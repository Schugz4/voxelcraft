// World: chunk storage, terrain generation, lighting engine, edits, raycast, persistence.
#pragma once
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <deque>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <atomic>
#include "blocks.h"
#include "noise.h"
#include "vmath.h"

constexpr int CHUNK_X = 16, CHUNK_Y = 128, CHUNK_Z = 16;
constexpr int CHUNK_VOL = CHUNK_X * CHUNK_Y * CHUNK_Z;
constexpr int SEA_LEVEL = 52;

inline int cidx(int x, int y, int z) { return x | (z << 4) | (y << 8); }
inline int64_t chunkKey(int cx, int cz) { return ((int64_t)cz << 32) | (uint32_t)cx; }

enum class ChunkState : uint8_t { GENERATED, LIT, MESHED };

struct ChunkMeshGL {
    unsigned vao = 0, vbo = 0; int quads = 0;    // opaque + cutout geometry
    unsigned wvao = 0, wvbo = 0; int wquads = 0; // translucent water geometry
};

struct Chunk {
    int cx, cz;
    ChunkState state = ChunkState::GENERATED;
    bool modified = false;  // differs from generated terrain -> must persist
    bool dirtyMesh = false;
    uint8_t blocks[CHUNK_VOL];
    uint8_t light[CHUNK_VOL]; // high nibble: skylight, low nibble: block light
    ChunkMeshGL mesh;

    uint8_t b(int x, int y, int z) const { return blocks[cidx(x, y, z)]; }
    int sky(int i) const { return light[i] >> 4; }
    int bl(int i) const { return light[i] & 0xF; }
    void setSky(int i, int v) { light[i] = (uint8_t)((light[i] & 0x0F) | (v << 4)); }
    void setBl(int i, int v) { light[i] = (uint8_t)((light[i] & 0xF0) | v); }
};

struct RayHit {
    bool hit = false;
    int x = 0, y = 0, z = 0;    // hit block
    int nx = 0, ny = 0, nz = 0; // face normal (points toward the ray origin side)
    uint8_t id = 0;
};

enum Biome { BIO_GRASS, BIO_DESERT, BIO_SNOW };

class World {
public:
    uint64_t seed = 1;
    Perlin noise;
    std::unordered_map<int64_t, Chunk*> chunks;
    std::unordered_map<int64_t, std::vector<uint8_t>> savedChunks; // modified chunks not currently loaded

    void init(uint64_t seed, int numWorkers);
    void shutdown();

    Chunk* getChunk(int cx, int cz) const {
        auto it = chunks.find(chunkKey(cx, cz));
        return it == chunks.end() ? nullptr : it->second;
    }
    uint8_t getBlock(int x, int y, int z) const {
        if (y < 0) return B_BEDROCK;
        if (y >= CHUNK_Y) return B_AIR;
        Chunk* c = getChunk(x >> 4, z >> 4);
        return c ? c->blocks[cidx(x & 15, y, z & 15)] : (uint8_t)B_AIR;
    }
    // Combined light query for rendering/debug; -1 if chunk missing.
    int getSkyLight(int x, int y, int z) const;
    int getBlockLight(int x, int y, int z) const;

    // Player edit: updates lighting incrementally and marks meshes dirty.
    bool setBlock(int x, int y, int z, uint8_t id);

    // Streaming pipeline: request generation, integrate finished chunks, light them, unload far ones.
    void update(double px, double pz, int renderDist);

    RayHit raycast(const Vec3d& origin, const Vec3& dir, float maxDist) const;
    int surfaceY(int x, int z) const; // y of first free cell above terrain

    // Pure functions of (seed, coords) — safe from any thread.
    int terrainHeight(int x, int z) const;
    int biomeAt(int x, int z) const;
    bool carveAt(int x, int y, int z, int h) const;
    void generateChunk(Chunk* c) const;

    void genChunkSync(int cx, int cz); // generate+insert immediately (spawn, tests)
    void initChunkLight(Chunk* c);

    bool saveWorld(const char* path, const std::vector<uint8_t>& playerBlob);
    bool loadWorld(const char* path, std::vector<uint8_t>& playerBlob); // fills seed + savedChunks

    int pendingGenJobs();

private:
    struct LNode { int x, y, z; };
    struct RNode { int x, y, z; uint8_t oldLevel; };

    void spreadLight(std::deque<LNode>& q, int ch);
    void removeLight(std::deque<RNode>& q, std::deque<LNode>& addQ, int ch);
    int lightAt(int x, int y, int z, int ch) const; // -1 if inaccessible
    void setLightAt(int x, int y, int z, int ch, int v);
    void markMeshDirtyAround(int x, int z);
    bool treeAt(int x, int z) const;

    // generation workers
    std::vector<std::thread> workers;
    std::deque<std::pair<int, int>> jobs;
    std::mutex jobsMx;
    std::condition_variable jobsCv;
    std::deque<Chunk*> doneQ;
    std::mutex doneMx;
    std::atomic<bool> quitFlag{false};
    std::unordered_set<int64_t> requested;
    void workerLoop();
    void requestGen(int cx, int cz);
    void unloadChunk(Chunk* c);
    int unloadCounter = 0;
};

// Spiral offsets sorted by distance, shared by streaming + meshing.
const std::vector<std::pair<int, int>>& spiralOffsets();

// Lighting consistency check used by --selftest. Returns number of mismatched cells.
int worldSelfTest(uint64_t seed, int edits, bool verbose);

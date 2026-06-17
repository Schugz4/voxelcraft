#include "world.h"
#include "glfn.h"
#include <cstring>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <random>

// ---------------------------------------------------------------- helpers

const std::vector<std::pair<int, int>>& spiralOffsets() {
    static std::vector<std::pair<int, int>> offs = [] {
        std::vector<std::pair<int, int>> v;
        const int R = 24;
        for (int dx = -R; dx <= R; dx++)
            for (int dz = -R; dz <= R; dz++) v.push_back({dx, dz});
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) {
            return a.first * a.first + a.second * a.second < b.first * b.first + b.second * b.second;
        });
        return v;
    }();
    return offs;
}

static const int DIRS[6][3] = {
    {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
};

// ---------------------------------------------------------------- lifecycle

void World::init(uint64_t s, int numWorkers) {
    seed = s;
    noise.seed(s);
    quitFlag = false;
    for (int i = 0; i < numWorkers; i++)
        workers.emplace_back([this] { workerLoop(); });
}

void World::shutdown() {
    quitFlag = true;
    jobsCv.notify_all();
    for (auto& t : workers) t.join();
    workers.clear();
    {
        std::lock_guard<std::mutex> lk(doneMx);
        for (Chunk* c : doneQ) delete c;
        doneQ.clear();
    }
    for (auto& [k, c] : chunks) {
        if (c->mesh.vao && glDeleteVertexArrays) {
            glDeleteVertexArrays(1, &c->mesh.vao);
            glDeleteBuffers(1, &c->mesh.vbo);
        }
        if (c->mesh.wvao && glDeleteVertexArrays) {
            glDeleteVertexArrays(1, &c->mesh.wvao);
            glDeleteBuffers(1, &c->mesh.wvbo);
        }
        delete c;
    }
    chunks.clear();
}

void World::workerLoop() {
    while (true) {
        std::pair<int, int> job;
        {
            std::unique_lock<std::mutex> lk(jobsMx);
            jobsCv.wait(lk, [&] { return quitFlag.load() || !jobs.empty(); });
            if (quitFlag) return;
            job = jobs.front();
            jobs.pop_front();
        }
        Chunk* c = new Chunk;
        c->cx = job.first;
        c->cz = job.second;
        generateChunk(c);
        std::lock_guard<std::mutex> lk(doneMx);
        doneQ.push_back(c);
    }
}

int World::pendingGenJobs() { return (int)requested.size(); }

// ---------------------------------------------------------------- terrain

int World::terrainHeight(int x, int z) const {
    float e1 = noise.fbm2(x * 0.0035f, z * 0.0035f, 4);                    // continents & hills
    float e2 = noise.fbm2(x * 0.014f + 777.7f, z * 0.014f - 333.3f, 3);    // detail
    float m  = noise.fbm2(x * 0.0011f + 3333.3f, z * 0.0011f + 9999.9f, 3); // mountain mask
    float h = 55.f + e1 * 21.f + e2 * 5.f;
    float mm = clampf((m - 0.05f) / 0.5f, 0.f, 1.f);
    mm *= mm;
    float inland = clampf(e1 * 2.f + 0.6f, 0.f, 1.f);
    h += mm * 55.f * inland;
    int hi = (int)h;
    return hi < 1 ? 1 : (hi > 120 ? 120 : hi);
}

int World::biomeAt(int x, int z) const {
    float tmp = noise.fbm2(x * 0.0009f + 555.5f, z * 0.0009f - 444.4f, 3);
    float hum = noise.fbm2(x * 0.0012f - 888.8f, z * 0.0012f + 222.2f, 3);
    if (tmp > 0.24f && hum < 0.03f) return BIO_DESERT;
    if (tmp < -0.30f) return BIO_SNOW;
    return BIO_GRASS;
}

bool World::carveAt(int x, int y, int z, int h) const {
    if (y < 5 || y > h) return false;
    if (h <= SEA_LEVEL + 1 && y > h - 6) return false; // keep ocean/beach floor intact
    float n1 = noise.noise3(x * 0.021f, y * 0.042f, z * 0.021f);
    float n2 = noise.noise3(x * 0.021f + 137.7f, y * 0.042f + 71.3f, z * 0.021f + 233.9f);
    if (n1 * n1 + n2 * n2 < 0.0095f) return true; // winding tunnels
    if (y < h - 10 && noise.fbm3(x * 0.013f, y * 0.026f, z * 0.013f, 2) > 0.56f)
        return true; // caverns
    return false;
}

bool World::treeAt(int x, int z) const {
    int bio = biomeAt(x, z);
    if (bio == BIO_DESERT) return false;
    uint32_t r = hash2i(x, z, (uint32_t)seed ^ 0x7EE5u);
    if (r % (bio == BIO_SNOW ? 171u : 111u) != 0) return false;
    int h = terrainHeight(x, z);
    if (h <= SEA_LEVEL + 1 || h > 92) return false;
    if (carveAt(x, h, z, h)) return false; // surface swallowed by a cave
    return true;
}

void World::generateChunk(Chunk* c) const {
    std::memset(c->blocks, 0, CHUNK_VOL);
    std::memset(c->light, 0, CHUNK_VOL);
    int x0 = c->cx * 16, z0 = c->cz * 16;
    uint32_t s32 = (uint32_t)seed;

    int H[16][16], BIO[16][16];
    for (int lx = 0; lx < 16; lx++)
        for (int lz = 0; lz < 16; lz++) {
            H[lx][lz] = terrainHeight(x0 + lx, z0 + lz);
            BIO[lx][lz] = biomeAt(x0 + lx, z0 + lz);
        }

    for (int lx = 0; lx < 16; lx++)
        for (int lz = 0; lz < 16; lz++) {
            int wx = x0 + lx, wz = z0 + lz;
            int h = H[lx][lz], bio = BIO[lx][lz];
            bool beach = h <= SEA_LEVEL + 1;
            for (int y = 0; y <= h && y < CHUNK_Y; y++) {
                uint8_t b;
                if (y == 0) b = B_BEDROCK;
                else if (y <= 2 && hash3i(wx, y, wz, s32 ^ 0xBEDu) % 3 < (uint32_t)(3 - y))
                    b = B_BEDROCK;
                else if (y >= h - 3) {
                    if (beach || (bio == BIO_DESERT && y >= h - 3)) b = B_SAND;
                    else if (y == h) {
                        if (bio == BIO_SNOW || h > 86 + (int)(hash2i(wx, wz, s32 ^ 0x511u) % 6))
                            b = B_SNOWGRASS;
                        else b = B_GRASS;
                    } else b = B_DIRT;
                } else {
                    b = B_STONE;
                    uint32_t r = hash3i(wx, y, wz, s32 ^ 0x09Eu) % 1000;
                    if (r < 14 && y < h - 6) b = B_COALORE;
                    else if (r < 22 && y < 46) b = B_IRONORE;
                    else if (r < 25 && y < 18) b = B_DIAMONDORE;
                }
                if (b != B_BEDROCK && carveAt(wx, y, wz, h)) b = B_AIR;
                c->blocks[cidx(lx, y, lz)] = b;
            }
            if (h < SEA_LEVEL)
                for (int y = h + 1; y <= SEA_LEVEL; y++) c->blocks[cidx(lx, y, lz)] = B_WATER;
        }

    // Trees can lean over chunk borders: scan a margin and stamp the parts that land here.
    for (int tx = -3; tx < 19; tx++)
        for (int tz = -3; tz < 19; tz++) {
            int wx = x0 + tx, wz = z0 + tz;
            if (!treeAt(wx, wz)) continue;
            int h = terrainHeight(wx, wz);
            int bio = biomeAt(wx, wz);
            uint32_t tr = hash2i(wx, wz, s32 ^ 0x7311u);
            int th = bio == BIO_SNOW ? 5 + (int)(tr % 3) : 4 + (int)(tr % 3);
            auto put = [&](int gx, int gy, int gz, uint8_t id, bool overwriteLeaves) {
                int ax = gx - x0, az = gz - z0;
                if (ax < 0 || ax > 15 || az < 0 || az > 15 || gy < 0 || gy >= CHUNK_Y) return;
                uint8_t& cell = c->blocks[cidx(ax, gy, az)];
                if (cell == B_AIR || (overwriteLeaves && cell == B_LEAVES)) cell = id;
            };
            if (bio == BIO_SNOW) {
                for (int ly = h + 3; ly <= h + th + 1; ly++) {
                    int fromTop = h + th + 1 - ly;
                    int r = fromTop == 0 ? 1 : ((fromTop % 2) ? 2 : 1);
                    for (int dx = -r; dx <= r; dx++)
                        for (int dz = -r; dz <= r; dz++) {
                            if (std::abs(dx) == r && std::abs(dz) == r && r == 2) continue;
                            put(wx + dx, ly, wz + dz, B_LEAVES, false);
                        }
                }
            } else {
                for (int ly = h + th - 2; ly <= h + th + 1; ly++) {
                    int r = ly >= h + th ? 1 : 2;
                    for (int dx = -r; dx <= r; dx++)
                        for (int dz = -r; dz <= r; dz++) {
                            if (std::abs(dx) == r && std::abs(dz) == r &&
                                (ly == h + th + 1 || (hash3i(wx + dx, ly, wz + dz, s32 ^ 0x1EAFu) & 1)))
                                continue;
                            put(wx + dx, ly, wz + dz, B_LEAVES, false);
                        }
                }
            }
            for (int ty = h + 1; ty <= h + th; ty++) put(wx, ty, wz, B_LOG, true);
        }

    // Small flora (single-cell, no cross-chunk concerns).
    for (int lx = 0; lx < 16; lx++)
        for (int lz = 0; lz < 16; lz++) {
            int wx = x0 + lx, wz = z0 + lz;
            int h = H[lx][lz];
            if (h + 1 >= CHUNK_Y) continue;
            uint8_t top = c->blocks[cidx(lx, h, lz)];
            uint8_t& above = c->blocks[cidx(lx, h + 1, lz)];
            if (above != B_AIR) continue;
            uint32_t r = hash2i(wx, wz, s32 ^ 0x77Au) % 97;
            if (top == B_GRASS) {
                if (r < 11) above = B_TALLGRASS;
                else if (r == 30) above = B_FLOWER_R;
                else if (r == 31 || r == 32) above = B_FLOWER_Y;
            } else if (top == B_SAND && BIO[lx][lz] == BIO_DESERT && h > SEA_LEVEL + 1) {
                if (r == 40) {
                    int ch = 2 + (int)(hash2i(wx, wz, s32 ^ 0xCACu) % 2);
                    for (int y = h + 1; y <= h + ch && y < CHUNK_Y; y++) {
                        uint8_t& cell = c->blocks[cidx(lx, y, lz)];
                        if (cell == B_AIR) cell = B_CACTUS;
                    }
                }
            }
        }
}

void World::genChunkSync(int cx, int cz) {
    int64_t k = chunkKey(cx, cz);
    if (chunks.count(k)) return;
    Chunk* c = new Chunk;
    c->cx = cx;
    c->cz = cz;
    auto it = savedChunks.find(k);
    if (it != savedChunks.end()) {
        std::memcpy(c->blocks, it->second.data(), CHUNK_VOL);
        std::memset(c->light, 0, CHUNK_VOL);
        c->modified = true;
    } else {
        generateChunk(c);
    }
    chunks[k] = c;
}

// ---------------------------------------------------------------- lighting

int World::lightAt(int x, int y, int z, int ch) const {
    if (y >= CHUNK_Y) return ch == 0 ? 15 : 0;
    if (y < 0) return -1;
    Chunk* c = getChunk(x >> 4, z >> 4);
    if (!c || c->state == ChunkState::GENERATED) return -1;
    int i = cidx(x & 15, y, z & 15);
    return ch == 0 ? c->sky(i) : c->bl(i);
}

void World::markMeshDirtyAround(int x, int z) {
    int cx = x >> 4, cz = z >> 4, lx = x & 15, lz = z & 15;
    for (int dx = (lx == 0 ? -1 : 0); dx <= (lx == 15 ? 1 : 0); dx++)
        for (int dz = (lz == 0 ? -1 : 0); dz <= (lz == 15 ? 1 : 0); dz++) {
            Chunk* c = getChunk(cx + dx, cz + dz);
            if (c) c->dirtyMesh = true;
        }
}

void World::setLightAt(int x, int y, int z, int ch, int v) {
    if (y < 0 || y >= CHUNK_Y) return;
    Chunk* c = getChunk(x >> 4, z >> 4);
    if (!c || c->state == ChunkState::GENERATED) return;
    int i = cidx(x & 15, y, z & 15);
    if (ch == 0) c->setSky(i, v); else c->setBl(i, v);
    markMeshDirtyAround(x, z);
}

void World::spreadLight(std::deque<LNode>& q, int ch) {
    while (!q.empty()) {
        LNode n = q.front();
        q.pop_front();
        int level = lightAt(n.x, n.y, n.z, ch);
        if (level <= 1) continue;
        for (int d = 0; d < 6; d++) {
            int nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            if (ny < 0 || ny >= CHUNK_Y) continue;
            uint8_t nb = getBlock(nx, ny, nz);
            if (BLOCKS[nb].opaque) continue;
            int cur = lightAt(nx, ny, nz, ch);
            if (cur < 0) continue; // chunk missing or not lit yet
            int cand;
            if (ch == 0 && DIRS[d][1] == -1 && level == 15)
                cand = 15 - BLOCKS[nb].atten; // full skylight falls straight down
            else
                cand = level - 1 - BLOCKS[nb].atten;
            if (cand > cur) {
                setLightAt(nx, ny, nz, ch, cand);
                q.push_back({nx, ny, nz});
            }
        }
    }
}

void World::removeLight(std::deque<RNode>& q, std::deque<LNode>& addQ, int ch) {
    while (!q.empty()) {
        RNode n = q.front();
        q.pop_front();
        for (int d = 0; d < 6; d++) {
            int nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            if (ny < 0 || ny >= CHUNK_Y) continue;
            uint8_t nb = getBlock(nx, ny, nz);
            if (BLOCKS[nb].opaque) continue;
            int nl = lightAt(nx, ny, nz, ch);
            if (nl <= 0) continue;
            bool removes = nl < n.oldLevel ||
                           (ch == 0 && DIRS[d][1] == -1 && n.oldLevel == 15 && nl == 15);
            if (removes) {
                setLightAt(nx, ny, nz, ch, 0);
                q.push_back({nx, ny, nz, (uint8_t)nl});
            } else {
                addQ.push_back({nx, ny, nz}); // independent source boundary, re-spread later
            }
        }
    }
}

void World::initChunkLight(Chunk* c) {
    if (c->state == ChunkState::GENERATED) c->state = ChunkState::LIT;
    int bx = c->cx * 16, bz = c->cz * 16;
    std::deque<LNode> skyQ, blQ;

    // Column skylight fill (monotone: only raises values, so re-running is safe).
    for (int x = 0; x < 16; x++)
        for (int z = 0; z < 16; z++) {
            int incoming = 15;
            for (int y = CHUNK_Y - 1; y >= 0; y--) {
                int i = cidx(x, y, z);
                uint8_t b = c->blocks[i];
                if (BLOCKS[b].opaque) break;
                int stored = incoming - BLOCKS[b].atten;
                if (stored < 0) stored = 0;
                if (stored > c->sky(i)) c->setSky(i, stored);
                incoming = stored == 15 ? 15 : (stored > 0 ? stored - 1 : 0);
            }
        }

    // Seeds: emitters, lit cells next to dimmer cells, and chunk-border cells.
    for (int y = 0; y < CHUNK_Y; y++)
        for (int z = 0; z < 16; z++)
            for (int x = 0; x < 16; x++) {
                int i = cidx(x, y, z);
                uint8_t b = c->blocks[i];
                if (BLOCKS[b].emit > 0) {
                    if (BLOCKS[b].opaque) {
                        for (int d = 0; d < 6; d++) {
                            int nx = bx + x + DIRS[d][0], ny = y + DIRS[d][1], nz = bz + z + DIRS[d][2];
                            uint8_t nb = getBlock(nx, ny, nz);
                            if (BLOCKS[nb].opaque) continue;
                            int cand = BLOCKS[b].emit - 1 - BLOCKS[nb].atten;
                            if (cand > lightAt(nx, ny, nz, 1)) {
                                setLightAt(nx, ny, nz, 1, cand);
                                blQ.push_back({nx, ny, nz});
                            }
                        }
                    } else {
                        if (BLOCKS[b].emit > c->bl(i)) c->setBl(i, BLOCKS[b].emit);
                        blQ.push_back({bx + x, y, bz + z});
                    }
                }
                int sl = c->sky(i);
                if (sl > 1) {
                    bool border = x == 0 || x == 15 || z == 0 || z == 15;
                    bool seed = border;
                    if (!seed)
                        for (int d = 0; d < 6 && !seed; d++) {
                            int nx = x + DIRS[d][0], ny = y + DIRS[d][1], nz = z + DIRS[d][2];
                            if (nx < 0 || nx > 15 || nz < 0 || nz > 15 || ny < 0 || ny >= CHUNK_Y) continue;
                            int ni = cidx(nx, ny, nz);
                            if (!BLOCKS[c->blocks[ni]].opaque && c->sky(ni) < sl - 1) seed = true;
                        }
                    if (seed) skyQ.push_back({bx + x, y, bz + z});
                }
                if (c->bl(i) > 1 && (x == 0 || x == 15 || z == 0 || z == 15))
                    blQ.push_back({bx + x, y, bz + z});
            }

    // Pull light in from already-lit neighbor chunks (their border column facing us).
    static const int NOFF[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (auto& off : NOFF) {
        Chunk* nc = getChunk(c->cx + off[0], c->cz + off[1]);
        if (!nc || nc->state == ChunkState::GENERATED) continue;
        for (int t = 0; t < 16; t++)
            for (int y = 0; y < CHUNK_Y; y++) {
                int fx, fz; // foreign border cell facing us
                if (off[0] == 1) { fx = 0; fz = t; }
                else if (off[0] == -1) { fx = 15; fz = t; }
                else if (off[1] == 1) { fx = t; fz = 0; }
                else { fx = t; fz = 15; }
                int fi = cidx(fx, y, fz);
                int wfx = (c->cx + off[0]) * 16 + fx, wfz = (c->cz + off[1]) * 16 + fz;
                uint8_t fb = nc->blocks[fi];
                if (nc->sky(fi) > 1) skyQ.push_back({wfx, y, wfz});
                if (nc->bl(fi) > 1) blQ.push_back({wfx, y, wfz});
                // opaque emitters (glowstone) shine across the border without storing light
                if (BLOCKS[fb].opaque && BLOCKS[fb].emit > 0) {
                    int ex = wfx - off[0] * 1, ez = wfz - off[1] * 1; // our adjacent cell? see below
                    // our cell adjacent to the foreign emitter:
                    ex = bx + (off[0] == 1 ? 15 : off[0] == -1 ? 0 : fx);
                    ez = bz + (off[1] == 1 ? 15 : off[1] == -1 ? 0 : fz);
                    uint8_t ob = getBlock(ex, y, ez);
                    if (!BLOCKS[ob].opaque) {
                        int cand = BLOCKS[fb].emit - 1 - BLOCKS[ob].atten;
                        if (cand > lightAt(ex, y, ez, 1)) {
                            setLightAt(ex, y, ez, 1, cand);
                            blQ.push_back({ex, y, ez});
                        }
                    }
                }
            }
    }

    spreadLight(skyQ, 0);
    spreadLight(blQ, 1);
}

int World::getSkyLight(int x, int y, int z) const { return lightAt(x, y, z, 0); }
int World::getBlockLight(int x, int y, int z) const { return lightAt(x, y, z, 1); }

// ---------------------------------------------------------------- edits

bool World::setBlock(int x, int y, int z, uint8_t id) {
    if (y < 0 || y >= CHUNK_Y) return false;
    Chunk* c = getChunk(x >> 4, z >> 4);
    if (!c || c->state == ChunkState::GENERATED) return false;
    int i = cidx(x & 15, y, z & 15);
    uint8_t old = c->blocks[i];
    if (old == id) return false;
    c->blocks[i] = id;
    c->modified = true;
    markMeshDirtyAround(x, z);

    const BlockInfo& newB = BLOCKS[id];
    const BlockInfo& oldB = BLOCKS[old];

    for (int ch = 0; ch < 2; ch++) {
        std::deque<RNode> remQ;
        std::deque<LNode> addQ;

        // Remove the old block's emission.
        if (ch == 1 && oldB.emit > 0) {
            uint8_t lvl = oldB.opaque ? oldB.emit : (uint8_t)std::max(0, lightAt(x, y, z, 1));
            if (!oldB.opaque) setLightAt(x, y, z, 1, 0);
            remQ.push_back({x, y, z, lvl});
        }
        // New block is opaque: the cell holds no light anymore.
        if (newB.opaque) {
            int cur = lightAt(x, y, z, ch);
            if (cur > 0) {
                setLightAt(x, y, z, ch, 0);
                remQ.push_back({x, y, z, (uint8_t)cur});
            } else {
                setLightAt(x, y, z, ch, 0);
            }
        }
        if (!remQ.empty()) removeLight(remQ, addQ, ch);

        // New block is transparent: recompute the cell from its surroundings.
        if (!newB.opaque) {
            int newL = ch == 1 ? newB.emit : 0;
            for (int d = 0; d < 6; d++) {
                int nx = x + DIRS[d][0], ny = y + DIRS[d][1], nz = z + DIRS[d][2];
                uint8_t nb = getBlock(nx, ny, nz);
                int cand = 0;
                if (BLOCKS[nb].opaque) {
                    if (ch == 1 && BLOCKS[nb].emit > 0)
                        cand = BLOCKS[nb].emit - 1 - newB.atten;
                } else {
                    int nl = lightAt(nx, ny, nz, ch);
                    if (nl < 0) continue;
                    if (ch == 0 && DIRS[d][1] == 1 && nl == 15)
                        cand = 15 - newB.atten; // open sky directly above
                    else
                        cand = nl - 1 - newB.atten;
                }
                if (cand > newL) newL = cand;
            }
            int cur = std::max(0, lightAt(x, y, z, ch));
            if (newL < cur) {
                setLightAt(x, y, z, ch, 0);
                std::deque<RNode> remQ2;
                remQ2.push_back({x, y, z, (uint8_t)cur});
                removeLight(remQ2, addQ, ch);
            }
            setLightAt(x, y, z, ch, newL);
            if (newL > 0) addQ.push_back({x, y, z});
        }
        // New block is an opaque emitter (glowstone): seed its neighbors.
        if (ch == 1 && newB.opaque && newB.emit > 0) {
            for (int d = 0; d < 6; d++) {
                int nx = x + DIRS[d][0], ny = y + DIRS[d][1], nz = z + DIRS[d][2];
                uint8_t nb = getBlock(nx, ny, nz);
                if (BLOCKS[nb].opaque) continue;
                int cand = newB.emit - 1 - BLOCKS[nb].atten;
                if (cand > lightAt(nx, ny, nz, 1)) {
                    setLightAt(nx, ny, nz, 1, cand);
                    addQ.push_back({nx, ny, nz});
                }
            }
        }
        spreadLight(addQ, ch);
    }

    // Breaking support drops the plant/torch sitting on top.
    if (!newB.solid) {
        uint8_t above = getBlock(x, y + 1, z);
        if (above != B_AIR && BLOCKS[above].cross) setBlock(x, y + 1, z, B_AIR);
    }
    return true;
}

// ---------------------------------------------------------------- streaming

void World::requestGen(int cx, int cz) {
    int64_t k = chunkKey(cx, cz);
    if (chunks.count(k) || requested.count(k)) return;
    auto it = savedChunks.find(k);
    if (it != savedChunks.end()) {
        genChunkSync(cx, cz); // restored from the modified-chunk store
        return;
    }
    requested.insert(k);
    {
        std::lock_guard<std::mutex> lk(jobsMx);
        jobs.push_back({cx, cz});
    }
}

void World::update(double px, double pz, int renderDist) {
    int pcx = (int)std::floor(px) >> 4;
    int pcz = (int)std::floor(pz) >> 4;

    // Integrate chunks finished by workers.
    {
        std::lock_guard<std::mutex> lk(doneMx);
        while (!doneQ.empty()) {
            Chunk* c = doneQ.front();
            doneQ.pop_front();
            int64_t k = chunkKey(c->cx, c->cz);
            requested.erase(k);
            if (chunks.count(k)) delete c;
            else chunks[k] = c;
        }
    }

    // Request missing chunks, nearest first.
    int genR = renderDist + 2;
    int pushed = 0;
    bool notify = false;
    for (auto& [dx, dz] : spiralOffsets()) {
        if (dx * dx + dz * dz > genR * genR) break;
        int cx = pcx + dx, cz = pcz + dz;
        int64_t k = chunkKey(cx, cz);
        if (chunks.count(k) || requested.count(k)) continue;
        requestGen(cx, cz);
        notify = true;
        if (++pushed >= 128) break;
    }
    if (notify) jobsCv.notify_all();

    // Light a few chunks per frame, nearest first.
    int litR = renderDist + 1;
    int litBudget = 6;
    for (auto& [dx, dz] : spiralOffsets()) {
        if (litBudget <= 0) break;
        if (dx * dx + dz * dz > litR * litR) break;
        Chunk* c = getChunk(pcx + dx, pcz + dz);
        if (c && c->state == ChunkState::GENERATED) {
            initChunkLight(c);
            litBudget--;
        }
    }

    // Periodically drop far chunks.
    if (++unloadCounter >= 180) {
        unloadCounter = 0;
        int ur = renderDist + 4;
        std::vector<int64_t> victims;
        for (auto& [k, c] : chunks)
            if (std::abs(c->cx - pcx) > ur || std::abs(c->cz - pcz) > ur) victims.push_back(k);
        for (int64_t k : victims) {
            Chunk* c = chunks[k];
            unloadChunk(c);
            chunks.erase(k);
        }
    }
}

void World::unloadChunk(Chunk* c) {
    if (c->modified)
        savedChunks[chunkKey(c->cx, c->cz)] =
            std::vector<uint8_t>(c->blocks, c->blocks + CHUNK_VOL);
    if (c->mesh.vao && glDeleteVertexArrays) {
        glDeleteVertexArrays(1, &c->mesh.vao);
        glDeleteBuffers(1, &c->mesh.vbo);
    }
    if (c->mesh.wvao && glDeleteVertexArrays) {
        glDeleteVertexArrays(1, &c->mesh.wvao);
        glDeleteBuffers(1, &c->mesh.wvbo);
    }
    delete c;
}

// ---------------------------------------------------------------- queries

RayHit World::raycast(const Vec3d& o, const Vec3& dirIn, float maxDist) const {
    RayHit r;
    Vec3 d = dirIn.norm();
    if (d.len() < 0.5f) return r;
    auto targetable = [](uint8_t id) { return id != B_AIR && id != B_WATER; };

    int x = (int)std::floor(o.x), y = (int)std::floor(o.y), z = (int)std::floor(o.z);
    uint8_t sb = getBlock(x, y, z);
    if (targetable(sb)) {
        r.hit = true; r.x = x; r.y = y; r.z = z; r.id = sb;
        // pick the dominant axis facing the viewer so placement still works
        float ax = std::fabs(d.x), ay = std::fabs(d.y), az = std::fabs(d.z);
        if (ax >= ay && ax >= az) r.nx = d.x > 0 ? -1 : 1;
        else if (ay >= az) r.ny = d.y > 0 ? -1 : 1;
        else r.nz = d.z > 0 ? -1 : 1;
        return r;
    }

    int stepX = d.x > 0 ? 1 : -1, stepY = d.y > 0 ? 1 : -1, stepZ = d.z > 0 ? 1 : -1;
    const double INF = 1e30;
    double tMaxX = d.x != 0 ? ((d.x > 0 ? x + 1 - o.x : o.x - x) / std::fabs(d.x)) : INF;
    double tMaxY = d.y != 0 ? ((d.y > 0 ? y + 1 - o.y : o.y - y) / std::fabs(d.y)) : INF;
    double tMaxZ = d.z != 0 ? ((d.z > 0 ? z + 1 - o.z : o.z - z) / std::fabs(d.z)) : INF;
    double tDX = d.x != 0 ? 1.0 / std::fabs(d.x) : INF;
    double tDY = d.y != 0 ? 1.0 / std::fabs(d.y) : INF;
    double tDZ = d.z != 0 ? 1.0 / std::fabs(d.z) : INF;

    while (true) {
        int nx = 0, ny = 0, nz = 0;
        double t;
        if (tMaxX <= tMaxY && tMaxX <= tMaxZ) {
            t = tMaxX; tMaxX += tDX; x += stepX; nx = -stepX;
        } else if (tMaxY <= tMaxZ) {
            t = tMaxY; tMaxY += tDY; y += stepY; ny = -stepY;
        } else {
            t = tMaxZ; tMaxZ += tDZ; z += stepZ; nz = -stepZ;
        }
        if (t > maxDist) break;
        if (y < -8 || y > CHUNK_Y + 8) break;
        uint8_t b = getBlock(x, y, z);
        if (targetable(b)) {
            r.hit = true; r.x = x; r.y = y; r.z = z;
            r.nx = nx; r.ny = ny; r.nz = nz; r.id = b;
            return r;
        }
    }
    return r;
}

int World::surfaceY(int x, int z) const {
    Chunk* c = getChunk(x >> 4, z >> 4);
    if (c) {
        for (int y = CHUNK_Y - 1; y >= 0; y--)
            if (BLOCKS[c->b(x & 15, y, z & 15)].solid) return y + 1;
        return 1;
    }
    return terrainHeight(x, z) + 1;
}

// ---------------------------------------------------------------- persistence

static void rleEncode(const uint8_t* data, int n, std::vector<uint8_t>& out) {
    int i = 0;
    while (i < n) {
        uint8_t v = data[i];
        int run = 1;
        while (i + run < n && data[i + run] == v && run < 65535) run++;
        out.push_back(v);
        out.push_back((uint8_t)(run & 0xFF));
        out.push_back((uint8_t)(run >> 8));
        i += run;
    }
}
static bool rleDecode(const uint8_t* in, size_t len, uint8_t* out, int n) {
    size_t p = 0; int o = 0;
    while (p + 3 <= len && o < n) {
        uint8_t v = in[p];
        int run = in[p + 1] | (in[p + 2] << 8);
        p += 3;
        if (o + run > n) return false;
        std::memset(out + o, v, run);
        o += run;
    }
    return o == n && p == len;
}

bool World::saveWorld(const char* path, const std::vector<uint8_t>& playerBlob) {
    // Gather every modified chunk: unloaded ones already stashed + loaded ones.
    std::unordered_map<int64_t, std::vector<uint8_t>> all = savedChunks;
    for (auto& [k, c] : chunks)
        if (c->modified) all[k] = std::vector<uint8_t>(c->blocks, c->blocks + CHUNK_VOL);

    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    std::fwrite("VXW1", 4, 1, f);
    w32(1);
    std::fwrite(&seed, 8, 1, f);
    w32((uint32_t)playerBlob.size());
    if (!playerBlob.empty()) std::fwrite(playerBlob.data(), 1, playerBlob.size(), f);
    w32((uint32_t)all.size());
    for (auto& [k, blocks] : all) {
        int32_t cx = (int32_t)(k & 0xFFFFFFFF), cz = (int32_t)(k >> 32);
        std::fwrite(&cx, 4, 1, f);
        std::fwrite(&cz, 4, 1, f);
        std::vector<uint8_t> rle;
        rleEncode(blocks.data(), CHUNK_VOL, rle);
        w32((uint32_t)rle.size());
        std::fwrite(rle.data(), 1, rle.size(), f);
    }
    std::fclose(f);
    return true;
}

bool World::loadWorld(const char* path, std::vector<uint8_t>& playerBlob) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    char magic[4];
    uint32_t ver = 0, blobLen = 0, count = 0;
    bool ok = std::fread(magic, 4, 1, f) == 1 && std::memcmp(magic, "VXW1", 4) == 0;
    ok = ok && std::fread(&ver, 4, 1, f) == 1 && ver == 1;
    ok = ok && std::fread(&seed, 8, 1, f) == 1;
    ok = ok && std::fread(&blobLen, 4, 1, f) == 1 && blobLen < 4096;
    if (ok && blobLen) {
        playerBlob.resize(blobLen);
        ok = std::fread(playerBlob.data(), 1, blobLen, f) == blobLen;
    }
    ok = ok && std::fread(&count, 4, 1, f) == 1 && count < 1000000;
    for (uint32_t i = 0; ok && i < count; i++) {
        int32_t cx, cz;
        uint32_t rleLen;
        ok = std::fread(&cx, 4, 1, f) == 1 && std::fread(&cz, 4, 1, f) == 1 &&
             std::fread(&rleLen, 4, 1, f) == 1 && rleLen <= CHUNK_VOL * 3u;
        if (!ok) break;
        std::vector<uint8_t> rle(rleLen);
        ok = std::fread(rle.data(), 1, rleLen, f) == rleLen;
        if (!ok) break;
        std::vector<uint8_t> blocks(CHUNK_VOL);
        ok = rleDecode(rle.data(), rle.size(), blocks.data(), CHUNK_VOL);
        if (ok) savedChunks[chunkKey(cx, cz)] = std::move(blocks);
    }
    std::fclose(f);
    return ok;
}

// ---------------------------------------------------------------- self test

static int compareWithFullRelight(World& w, bool verbose) {
    std::unordered_map<int64_t, std::vector<uint8_t>> snap;
    for (auto& [k, c] : w.chunks)
        snap[k] = std::vector<uint8_t>(c->light, c->light + CHUNK_VOL);

    for (auto& [k, c] : w.chunks) std::memset(c->light, 0, CHUNK_VOL);
    for (auto& [k, c] : w.chunks) w.initChunkLight(c);

    int bad = 0;
    for (auto& [k, c] : w.chunks) {
        auto& s = snap[k];
        for (int i = 0; i < CHUNK_VOL; i++)
            if (s[i] != c->light[i]) {
                bad++;
                if (verbose && bad <= 10) {
                    int x = i & 15, y = i >> 8, z = (i >> 4) & 15;
                    std::printf("  mismatch chunk(%d,%d) cell(%d,%d,%d): incremental=%02x full=%02x\n",
                                c->cx, c->cz, x, y, z, s[i], c->light[i]);
                }
            }
    }
    return bad;
}

int worldSelfTest(uint64_t seed, int edits, bool verbose) {
    World w;
    w.init(seed, 0);
    const int R = 3;
    for (auto& [dx, dz] : spiralOffsets()) {
        if (std::abs(dx) > R || std::abs(dz) > R) continue;
        w.genChunkSync(dx, dz);
    }
    for (auto& [dx, dz] : spiralOffsets()) {
        if (std::abs(dx) > R || std::abs(dz) > R) continue;
        Chunk* c = w.getChunk(dx, dz);
        if (c && c->state == ChunkState::GENERATED) w.initChunkLight(c);
    }

    std::mt19937 rng((uint32_t)(seed * 9781 + 3));
    const uint8_t palette[] = {B_STONE, B_GLASS, B_WATER, B_TORCH, B_GLOWSTONE,
                               B_LEAVES, B_AIR, B_AIR, B_PLANKS, B_DIRT};
    int total = 0, checks = 0;
    int span = (2 * R - 1) * 16;
    for (int e = 0; e < edits; e++) {
        int x = (int)(rng() % span) - (R - 1) * 16 - 8;
        int z = (int)(rng() % span) - (R - 1) * 16 - 8;
        int y = 1 + (int)(rng() % 100);
        w.setBlock(x, y, z, palette[rng() % 10]);
        if (e % 25 == 24) {
            int bad = compareWithFullRelight(w, verbose);
            checks++;
            total += bad;
            if (bad && verbose)
                std::printf("after edit %d: %d mismatched cells\n", e + 1, bad);
        }
    }
    std::printf("selftest: %d edits, %d consistency checks, %d mismatched light cells\n",
                edits, checks, total);
    w.shutdown();
    return total;
}

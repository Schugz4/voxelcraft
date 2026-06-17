#include "mesh.h"
#include "glfn.h"
#include "textures.h"
#include <cstring>
#include <cmath>
#include <vector>

// Padded snapshot of a chunk + 1-cell border: x,z in [-1,16], y in [-1,128].
namespace {
constexpr int SX = 18, SY = 130, SZ = 18;
uint8_t snapB[SX * SY * SZ];
uint8_t snapL[SX * SY * SZ];
inline int S(int x, int y, int z) { return (x + 1) + (z + 1) * SX + (y + 1) * SX * SZ; }

inline bool occludes(uint8_t id) { return BLOCKS[id].solid; }

// dir order: +X -X +Y -Y +Z -Z
const int NRM[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
// quad corners (CCW seen from outside)
const int FACE[6][4][3] = {
    {{1,0,0},{1,1,0},{1,1,1},{1,0,1}}, // +X
    {{0,0,1},{0,1,1},{0,1,0},{0,0,0}}, // -X
    {{0,1,0},{0,1,1},{1,1,1},{1,1,0}}, // +Y
    {{0,0,0},{1,0,0},{1,0,1},{0,0,1}}, // -Y
    {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, // +Z
    {{1,0,0},{0,0,0},{0,1,0},{1,1,0}}, // -Z
};
const float DIR_SHADE[6] = {0.66f, 0.66f, 1.0f, 0.55f, 0.83f, 0.83f};
const float AO_F[4] = {0.42f, 0.63f, 0.83f, 1.0f};

GLuint gEBO = 0;
int gEboQuadCap = 0;

std::vector<float> vbOpaque, vbWater;

void tileUV(int tile, float fu, float fv, float& u, float& v) {
    const float e = 0.0015f;
    fu = fu * (1.f - 2.f * e) + e;
    fv = fv * (1.f - 2.f * e) + e;
    u = ((tile % ATLAS_TILES) + fu) * TILE_UV;
    v = ((tile / ATLAS_TILES) + fv) * TILE_UV;
}

struct VTmp { float x, y, z, u, v, sky, bl; int ao; };

void emitQuad(std::vector<float>& out, VTmp q[4]) {
    int start = (q[1].ao + q[3].ao > q[0].ao + q[2].ao) ? 1 : 0; // brighter diagonal
    for (int k = 0; k < 4; k++) {
        VTmp& p = q[(start + k) & 3];
        out.insert(out.end(), {p.x, p.y, p.z, p.u, p.v, p.sky, p.bl});
    }
}

void buildSnapshot(World& w, Chunk* c) {
    int bx = c->cx * 16, bz = c->cz * 16;
    for (int sx = -1; sx <= 16; sx++)
        for (int sz = -1; sz <= 16; sz++) {
            int wx = bx + sx, wz = bz + sz;
            Chunk* ch = w.getChunk(wx >> 4, wz >> 4);
            int lx = wx & 15, lz = wz & 15;
            for (int y = -1; y <= 128; y++) {
                int idx = S(sx, y, sz);
                if (y < 0) { snapB[idx] = B_BEDROCK; snapL[idx] = 0; continue; }
                if (y >= CHUNK_Y) { snapB[idx] = B_AIR; snapL[idx] = 0xF0; continue; }
                if (!ch) { snapB[idx] = B_AIR; snapL[idx] = 0xF0; continue; }
                int ci = cidx(lx, y, lz);
                snapB[idx] = ch->blocks[ci];
                snapL[idx] = ch->light[ci];
            }
        }
}

void crossQuads(std::vector<float>& out, int x, int y, int z, uint8_t id, float sky, float bl) {
    float l = 0.15f, h = 0.85f;
    int tile = BLOCKS[id].tileSide;
    float u0, v0, u1, v1;
    tileUV(tile, 0, 0, u0, v0);
    tileUV(tile, 1, 1, u1, v1);
    float X = (float)x, Y = (float)y, Z = (float)z;
    float quads[2][4][5] = {
        {{X+l,Y,Z+l,u0,v0}, {X+h,Y,Z+h,u1,v0}, {X+h,Y+1,Z+h,u1,v1}, {X+l,Y+1,Z+l,u0,v1}},
        {{X+l,Y,Z+h,u0,v0}, {X+h,Y,Z+l,u1,v0}, {X+h,Y+1,Z+l,u1,v1}, {X+l,Y+1,Z+h,u0,v1}},
    };
    for (int qi = 0; qi < 2; qi++) {
        for (int rev = 0; rev < 2; rev++) {
            VTmp q[4];
            for (int k = 0; k < 4; k++) {
                float* s = quads[qi][rev ? 3 - k : k];
                q[k] = {s[0], s[1], s[2], s[3], s[4], sky, bl, 3};
            }
            emitQuad(out, q);
        }
    }
}

} // namespace

void meshInitGL() {
    glGenBuffers(1, &gEBO);
}

unsigned meshSharedEBO() { return gEBO; }

static void ensureEboCapacity(int quads) {
    if (quads <= gEboQuadCap) return;
    int cap = gEboQuadCap ? gEboQuadCap : 16384;
    while (cap < quads) cap = cap * 3 / 2;
    std::vector<uint32_t> idx;
    idx.reserve((size_t)cap * 6);
    for (int q = 0; q < cap; q++) {
        uint32_t b = q * 4;
        idx.insert(idx.end(), {b, b + 1, b + 2, b, b + 2, b + 3});
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * 4), idx.data(), GL_STATIC_DRAW);
    gEboQuadCap = cap;
}

bool chunkMeshable(World& w, Chunk* c) {
    if (c->state == ChunkState::GENERATED) return false;
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++) {
            if (!dx && !dz) continue;
            Chunk* n = w.getChunk(c->cx + dx, c->cz + dz);
            if (!n || n->state == ChunkState::GENERATED) return false;
        }
    return true;
}

void meshChunk(World& w, Chunk* c) {
    buildSnapshot(w, c);
    vbOpaque.clear();
    vbWater.clear();

    for (int y = 0; y < CHUNK_Y; y++)
        for (int z = 0; z < 16; z++)
            for (int x = 0; x < 16; x++) {
                uint8_t id = snapB[S(x, y, z)];
                if (id == B_AIR) continue;
                const BlockInfo& bi = BLOCKS[id];

                if (bi.cross) {
                    uint8_t l = snapL[S(x, y, z)];
                    crossQuads(vbOpaque, x, y, z, id, (l >> 4) / 15.f, (l & 15) / 15.f);
                    continue;
                }

                bool water = id == B_WATER;
                bool lowerTop = water && snapB[S(x, y + 1, z)] != B_WATER;

                for (int d = 0; d < 6; d++) {
                    int nx = x + NRM[d][0], ny = y + NRM[d][1], nz = z + NRM[d][2];
                    uint8_t nb = snapB[S(nx, ny, nz)];
                    if (!faceVisible(id, nb)) continue;

                    // axes spanning the face plane
                    int a1, a2;
                    if (NRM[d][1]) { a1 = 0; a2 = 2; }
                    else if (NRM[d][0]) { a1 = 1; a2 = 2; }
                    else { a1 = 0; a2 = 1; }

                    int tile = d == 2 ? bi.tileTop : (d == 3 ? bi.tileBot : bi.tileSide);
                    VTmp q[4];
                    for (int k = 0; k < 4; k++) {
                        const int* cn = FACE[d][k];
                        // texture coords
                        float fu, fv;
                        if (d == 2 || d == 3) { fu = (float)cn[0]; fv = (float)cn[2]; }
                        else {
                            fv = (float)cn[1];
                            if (d == 0) fu = 1.f - (float)cn[2];
                            else if (d == 1) fu = (float)cn[2];
                            else if (d == 4) fu = (float)cn[0];
                            else fu = 1.f - (float)cn[0];
                        }
                        float u, v;
                        tileUV(tile, fu, fv, u, v);

                        // ambient occlusion + smooth light from the 2x2 cells this corner touches
                        int c1[3] = {x, y, z}, c2[3] = {x, y, z}, c3[3] = {x, y, z};
                        c1[0] += NRM[d][0]; c1[1] += NRM[d][1]; c1[2] += NRM[d][2];
                        c2[0] = c1[0]; c2[1] = c1[1]; c2[2] = c1[2];
                        c3[0] = c1[0]; c3[1] = c1[1]; c3[2] = c1[2];
                        int o1 = cn[a1] ? 1 : -1, o2 = cn[a2] ? 1 : -1;
                        c2[a1] += o1;            // side 1
                        c3[a2] += o2;            // side 2
                        int cc[3] = {c2[0], c2[1], c2[2]};
                        cc[a2] += o2;            // corner

                        uint8_t bs1 = snapB[S(c2[0], c2[1], c2[2])];
                        uint8_t bs2 = snapB[S(c3[0], c3[1], c3[2])];
                        uint8_t bco = snapB[S(cc[0], cc[1], cc[2])];
                        bool s1 = occludes(bs1), s2 = occludes(bs2), co = occludes(bco);
                        int ao = (s1 && s2) ? 0 : 3 - ((int)s1 + (int)s2 + (int)co);

                        int sumS = 0, sumB = 0, cnt = 0;
                        const int* cells[4][3] = {
                            {&c1[0], &c1[1], &c1[2]}, {&c2[0], &c2[1], &c2[2]},
                            {&c3[0], &c3[1], &c3[2]}, {&cc[0], &cc[1], &cc[2]}};
                        for (int ci = 0; ci < 4; ci++) {
                            int px = *cells[ci][0], py = *cells[ci][1], pz = *cells[ci][2];
                            uint8_t cb = snapB[S(px, py, pz)];
                            if (BLOCKS[cb].opaque) continue;
                            uint8_t l = snapL[S(px, py, pz)];
                            sumS += l >> 4;
                            sumB += l & 15;
                            cnt++;
                        }
                        float avgS, avgB;
                        if (cnt) { avgS = (float)sumS / cnt; avgB = (float)sumB / cnt; }
                        else {
                            uint8_t l = snapL[S(c1[0], c1[1], c1[2])];
                            avgS = (float)(l >> 4); avgB = (float)(l & 15);
                        }
                        float mod = AO_F[ao] * DIR_SHADE[d];
                        float py = (float)(y + cn[1]);
                        if (water && cn[1] == 1 && lowerTop) py = y + 0.875f;
                        q[k] = {(float)(x + cn[0]), py, (float)(z + cn[2]),
                                u, v, avgS / 15.f * mod, avgB / 15.f * mod, ao};
                    }
                    emitQuad(water ? vbWater : vbOpaque, q);
                }
            }

    // upload
    int quads = (int)(vbOpaque.size() / (VERT_FLOATS * 4));
    int wquads = (int)(vbWater.size() / (VERT_FLOATS * 4));
    ensureEboCapacity(quads > wquads ? quads : wquads);

    ChunkMeshGL& m = c->mesh;
    if (!m.vao) {
        glGenVertexArrays(1, &m.vao);
        glGenBuffers(1, &m.vbo);
        glBindVertexArray(m.vao);
        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gEBO);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, VERT_FLOATS * 4, (void*)0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, VERT_FLOATS * 4, (void*)12);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, VERT_FLOATS * 4, (void*)20);
    }
    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vbOpaque.size() * 4),
                 vbOpaque.empty() ? nullptr : vbOpaque.data(), GL_STATIC_DRAW);
    m.quads = quads;

    if (!m.wvao) {
        glGenVertexArrays(1, &m.wvao);
        glGenBuffers(1, &m.wvbo);
        glBindVertexArray(m.wvao);
        glBindBuffer(GL_ARRAY_BUFFER, m.wvbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gEBO);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, VERT_FLOATS * 4, (void*)0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, VERT_FLOATS * 4, (void*)12);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, VERT_FLOATS * 4, (void*)20);
    }
    glBindVertexArray(m.wvao);
    glBindBuffer(GL_ARRAY_BUFFER, m.wvbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vbWater.size() * 4),
                 vbWater.empty() ? nullptr : vbWater.data(), GL_STATIC_DRAW);
    m.wquads = wquads;

    glBindVertexArray(0);
    c->state = ChunkState::MESHED;
    c->dirtyMesh = false;
}

void meshUpdate(World& w, double px, double pz, int renderDist, int budget) {
    int pcx = (int)std::floor(px) >> 4;
    int pcz = (int)std::floor(pz) >> 4;
    for (auto& [dx, dz] : spiralOffsets()) {
        if (budget <= 0) return;
        if (dx * dx + dz * dz > renderDist * renderDist) return;
        Chunk* c = w.getChunk(pcx + dx, pcz + dz);
        if (!c) continue;
        bool needs = (c->state == ChunkState::LIT) ||
                     (c->state == ChunkState::MESHED && c->dirtyMesh);
        if (!needs) continue;
        if (!chunkMeshable(w, c)) continue;
        meshChunk(w, c);
        budget--;
    }
}

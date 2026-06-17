#include "mob.h"
#include <cstdio>
#include <cmath>
#include <algorithm>

static constexpr double EPS = 1e-5;

// --- deterministic-ish RNG --------------------------------------------------
static uint32_t g_rng = 0x1234567u;
void mobsInit(uint64_t seed) { g_rng = (uint32_t)(seed * 2654435761u) | 1u; }
static float frand() {
    g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5;
    return (g_rng & 0xFFFFFF) / 16777216.f;
}
static float frange(float a, float b) { return a + frand() * (b - a); }

// --- AABB vs voxels (per axis), mirrors the player collision ----------------
static bool resolveAxis(World& w, Vec3d& pos, Vec3& vel, int axis, double amount,
                        float halfW, float height, bool& onGround) {
    if (amount == 0) return false;
    double* coord = axis == 0 ? &pos.x : axis == 1 ? &pos.y : &pos.z;
    *coord += amount;
    double mnx = pos.x - halfW, mxx = pos.x + halfW;
    double mny = pos.y, mxy = pos.y + height;
    double mnz = pos.z - halfW, mxz = pos.z + halfW;
    int x0 = (int)std::floor(mnx), x1 = (int)std::floor(mxx - 1e-9);
    int y0 = (int)std::floor(mny), y1 = (int)std::floor(mxy - 1e-9);
    int z0 = (int)std::floor(mnz), z1 = (int)std::floor(mxz - 1e-9);
    bool hit = false;
    double limit = amount > 0 ? 1e30 : -1e30;
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++) {
                if (!blockSolid(w.getBlock(x, y, z))) continue;
                hit = true;
                int cell = axis == 0 ? x : axis == 1 ? y : z;
                if (amount > 0) limit = std::min(limit, (double)cell);
                else limit = std::max(limit, (double)cell + 1.0);
            }
    if (!hit) return false;
    float* v = axis == 0 ? &vel.x : axis == 1 ? &vel.y : &vel.z;
    if (axis == 1) {
        if (amount > 0) pos.y = limit - height - EPS;
        else { pos.y = limit + EPS; onGround = true; }
    } else {
        if (amount > 0) *coord = limit - halfW - EPS;
        else *coord = limit + halfW + EPS;
    }
    *v = 0;
    return true;
}

static void moveMob(World& w, Mob& m, float dt) {
    MobDims d = mobDims(m.type);
    m.vel.y -= 26.f * dt;
    if (m.vel.y < -50.f) m.vel.y = -50.f;
    bool og = false;
    resolveAxis(w, m.pos, m.vel, 1, (double)m.vel.y * dt, d.halfW, d.height, og);
    bool hx = resolveAxis(w, m.pos, m.vel, 0, (double)m.vel.x * dt, d.halfW, d.height, og);
    bool hz = resolveAxis(w, m.pos, m.vel, 2, (double)m.vel.z * dt, d.halfW, d.height, og);
    m.onGround = og;
    if ((hx || hz) && og && m.moving) m.vel.y = 6.0f; // hop up 1-block ledges
}

static void mobAI(Mob& m, World& w, const Vec3d& player, float dt) {
    m.aiTimer -= dt;
    if (m.hurtFlash > 0) m.hurtFlash -= dt;
    if (m.panic > 0) m.panic -= dt;

    float speed = 1.3f;
    if (m.panic > 0.f) {                              // flee directly away from the player
        m.wanderYaw = (float)std::atan2(m.pos.z - player.z, m.pos.x - player.x);
        m.moving = true;
        speed = 3.2f;
    } else if (m.aiTimer <= 0.f) {                    // pick a new idle/wander action
        m.aiTimer = frange(2.f, 6.f);
        if (frand() < 0.45f) m.moving = false;
        else { m.moving = true; m.wanderYaw = frand() * 6.2831853f; }
    }

    // avoid walking into 2-high walls, water, or off tall cliffs
    if (m.moving) {
        double ax = m.pos.x + std::cos(m.wanderYaw) * 0.6;
        double az = m.pos.z + std::sin(m.wanderYaw) * 0.6;
        int fx = (int)std::floor(ax), fz = (int)std::floor(az), fy = (int)std::floor(m.pos.y);
        bool wall = blockSolid(w.getBlock(fx, fy, fz)) && blockSolid(w.getBlock(fx, fy + 1, fz));
        bool water = w.getBlock(fx, fy, fz) == B_WATER || w.getBlock(fx, fy - 1, fz) == B_WATER;
        bool cliff = !blockSolid(w.getBlock(fx, fy - 1, fz)) &&
                     !blockSolid(w.getBlock(fx, fy - 2, fz)) &&
                     !blockSolid(w.getBlock(fx, fy - 3, fz));
        if ((wall && m.panic <= 0.f) || water || cliff) {
            m.wanderYaw += 2.2f;
            if (m.panic <= 0.f) { m.moving = false; m.aiTimer = frange(0.4f, 1.2f); }
        }
    }

    if (m.moving) {
        float tvx = std::cos(m.wanderYaw) * speed, tvz = std::sin(m.wanderYaw) * speed;
        float k = m.onGround ? 8.f : 2.f;
        m.vel.x += (tvx - m.vel.x) * std::min(1.f, k * dt);
        m.vel.z += (tvz - m.vel.z) * std::min(1.f, k * dt);
        m.yaw = m.wanderYaw;
        m.legPhase += dt * 7.f;
    } else {
        m.vel.x *= (1.f - std::min(1.f, 8.f * dt));
        m.vel.z *= (1.f - std::min(1.f, 8.f * dt));
    }
}

void mobsUpdate(std::vector<Mob>& mobs, World& w, const Vec3d& player, float dt) {
    for (auto& m : mobs) {
        if (m.dead) continue;
        mobAI(m, w, player, dt);
        moveMob(w, m, dt);
        double dx = m.pos.x - player.x, dz = m.pos.z - player.z;
        if (dx * dx + dz * dz > 80.0 * 80.0 || m.pos.y < -20) m.dead = true;
    }
    mobs.erase(std::remove_if(mobs.begin(), mobs.end(),
                              [](const Mob& m) { return m.dead; }), mobs.end());
}

void mobsTrySpawn(std::vector<Mob>& mobs, World& w, const Vec3d& player) {
    const int CAP = 10;
    if ((int)mobs.size() >= CAP) return;
    for (int tries = 0; tries < 8; tries++) {
        float ang = frand() * 6.2831853f, dist = frange(14.f, 30.f);
        int x = (int)(player.x + std::cos(ang) * dist);
        int z = (int)(player.z + std::sin(ang) * dist);
        Chunk* c = w.getChunk(x >> 4, z >> 4);
        if (!c || c->state == ChunkState::GENERATED) continue; // not streamed in yet
        int sy = -1;
        for (int y = CHUNK_Y - 2; y > 1; y--) {
            uint8_t b = w.getBlock(x, y, z);
            if (b == B_GRASS || b == B_SNOWGRASS || b == B_DIRT || b == B_SAND) {
                if (w.getBlock(x, y + 1, z) == B_AIR && w.getBlock(x, y + 2, z) == B_AIR) sy = y + 1;
                break;
            }
            if (blockSolid(b)) break; // first solid from the top wasn't ground
        }
        if (sy < 0) continue;
        if (w.getSkyLight(x, sy, z) < 8) continue; // daylit open surface only
        Mob m;
        m.type = frand() < 0.5f ? MOB_COW : MOB_PIG;
        m.pos = {x + 0.5, (double)sy, z + 0.5};
        m.health = mobMaxHealth(m.type);
        m.yaw = m.wanderYaw = frand() * 6.2831853f;
        m.aiTimer = frange(1.f, 4.f);
        mobs.push_back(m);
        return;
    }
}

int mobRaycast(const std::vector<Mob>& mobs, const Vec3d& eye, const Vec3& dir,
               float maxDist, float& outDist) {
    int best = -1;
    float bestT = maxDist;
    double o[3] = {eye.x, eye.y, eye.z};
    double dd[3] = {dir.x, dir.y, dir.z};
    for (int i = 0; i < (int)mobs.size(); i++) {
        const Mob& m = mobs[i];
        if (m.dead) continue;
        MobDims d = mobDims(m.type);
        double lo[3] = {m.pos.x - d.halfW, m.pos.y, m.pos.z - d.halfW};
        double hi[3] = {m.pos.x + d.halfW, m.pos.y + d.height, m.pos.z + d.halfW};
        double tmin = 0, tmax = maxDist;
        bool ok = true;
        for (int a = 0; a < 3; a++) {
            if (std::fabs(dd[a]) < 1e-8) {
                if (o[a] < lo[a] || o[a] > hi[a]) { ok = false; break; }
            } else {
                double t1 = (lo[a] - o[a]) / dd[a], t2 = (hi[a] - o[a]) / dd[a];
                if (t1 > t2) std::swap(t1, t2);
                tmin = std::max(tmin, t1);
                tmax = std::min(tmax, t2);
                if (tmin > tmax) { ok = false; break; }
            }
        }
        if (ok && tmin < bestT) { bestT = (float)tmin; best = i; }
    }
    outDist = bestT;
    return best;
}

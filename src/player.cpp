#include "player.h"
#include <cmath>
#include <algorithm>

static constexpr float GRAVITY = 30.f;
static constexpr float JUMP_V = 8.6f;
static constexpr float TERMINAL = -55.f;
static constexpr double EPS = 1e-5;

void playerLook(Player& p, float dx, float dy) {
    p.yaw += dx * 0.0024f;
    p.pitch -= dy * 0.0024f;
    const float lim = 1.5533f; // ~89 degrees
    p.pitch = clampf(p.pitch, -lim, lim);
}

bool blockIntersectsPlayer(const Player& p, int bx, int by, int bz) {
    return bx + 1 > p.pos.x - PLAYER_HALF && bx < p.pos.x + PLAYER_HALF &&
           by + 1 > p.pos.y && by < p.pos.y + PLAYER_HEIGHT &&
           bz + 1 > p.pos.z - PLAYER_HALF && bz < p.pos.z + PLAYER_HALF;
}

// Move along one axis and clamp against solid blocks. Returns true if blocked.
static bool resolveAxis(Player& p, World& w, int axis, double amount) {
    if (amount == 0) return false;
    double* coord = axis == 0 ? &p.pos.x : axis == 1 ? &p.pos.y : &p.pos.z;
    *coord += amount;

    double mnx = p.pos.x - PLAYER_HALF, mxx = p.pos.x + PLAYER_HALF;
    double mny = p.pos.y, mxy = p.pos.y + PLAYER_HEIGHT;
    double mnz = p.pos.z - PLAYER_HALF, mxz = p.pos.z + PLAYER_HALF;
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

    float* vel = axis == 0 ? &p.vel.x : axis == 1 ? &p.vel.y : &p.vel.z;
    if (axis == 1) {
        if (amount > 0) p.pos.y = limit - PLAYER_HEIGHT - EPS;
        else { p.pos.y = limit + EPS; p.onGround = true; }
    } else {
        if (amount > 0) *coord = limit - PLAYER_HALF - EPS;
        else *coord = limit + PLAYER_HALF + EPS;
    }
    *vel = 0.f;
    return true;
}

void playerPhysics(Player& p, World& w, const Input& in, float dt, double now) {
    // double-tap space toggles flight (creative only; survival can't fly)
    if (p.mode == MODE_CREATIVE && in.pressed[K_SPACE]) {
        if (now - p.lastSpaceTap < 0.3) {
            p.flying = !p.flying;
            p.vel.y = 0;
            p.lastSpaceTap = -10;
        } else p.lastSpaceTap = now;
    }
    if (p.mode == MODE_SURVIVAL) p.flying = false;

    p.sneaking = in.down[K_SHIFT] && !p.flying;
    p.sprinting = in.down[K_CTRL] && in.down[K_W];

    // water test on the lower body
    p.inWater = false;
    {
        int x0 = (int)std::floor(p.pos.x - PLAYER_HALF), x1 = (int)std::floor(p.pos.x + PLAYER_HALF);
        int z0 = (int)std::floor(p.pos.z - PLAYER_HALF), z1 = (int)std::floor(p.pos.z + PLAYER_HALF);
        int y0 = (int)std::floor(p.pos.y), y1 = (int)std::floor(p.pos.y + 1.2);
        for (int y = y0; y <= y1 && !p.inWater; y++)
            for (int z = z0; z <= z1 && !p.inWater; z++)
                for (int x = x0; x <= x1; x++)
                    if (w.getBlock(x, y, z) == B_WATER) { p.inWater = true; break; }
    }

    // wish direction
    float mf = (in.down[K_W] ? 1.f : 0.f) - (in.down[K_S] ? 1.f : 0.f);
    float ms = (in.down[K_D] ? 1.f : 0.f) - (in.down[K_A] ? 1.f : 0.f);
    Vec3 fwd(std::cos(p.yaw), 0, std::sin(p.yaw));
    Vec3 right(-std::sin(p.yaw), 0, std::cos(p.yaw));
    Vec3 wish = fwd * mf + right * ms;
    if (wish.len() > 1e-4f) wish = wish.norm();

    float speed = p.flying ? (p.sprinting ? 24.f : 11.f)
                : p.inWater ? 3.4f
                : p.sneaking ? 1.7f
                : p.sprinting ? 6.1f : 4.4f;
    wish = wish * speed;

    float k = p.flying ? 9.f : p.onGround ? 16.f : p.inWater ? 6.f : 4.5f;
    float blend = std::min(1.f, k * dt);
    p.vel.x += (wish.x - p.vel.x) * blend;
    p.vel.z += (wish.z - p.vel.z) * blend;

    if (p.flying) {
        float target = in.down[K_SPACE] ? speed * 0.85f : in.down[K_SHIFT] ? -speed * 0.85f : 0.f;
        p.vel.y += (target - p.vel.y) * std::min(1.f, 10.f * dt);
    } else if (p.inWater) {
        float target = in.down[K_SPACE] ? 4.4f : -2.4f;
        p.vel.y += (target - p.vel.y) * std::min(1.f, 5.f * dt);
    } else {
        if (in.down[K_SPACE] && p.onGround) p.vel.y = JUMP_V;
        p.vel.y -= GRAVITY * dt;
        if (p.vel.y < TERMINAL) p.vel.y = TERMINAL;
    }

    p.onGround = false;
    resolveAxis(p, w, 1, (double)p.vel.y * dt);
    bool hitX = resolveAxis(p, w, 0, (double)p.vel.x * dt);
    bool hitZ = resolveAxis(p, w, 2, (double)p.vel.z * dt);

    // climb out of water against an edge
    if (p.inWater && (hitX || hitZ) && in.down[K_SPACE]) p.vel.y = std::max(p.vel.y, 8.0f);

    if (p.flying && p.onGround && !in.down[K_SPACE]) p.flying = false;

    // view bob
    float hs = std::sqrt(p.vel.x * p.vel.x + p.vel.z * p.vel.z);
    float targetAmp = (p.onGround && hs > 0.6f) ? std::min(1.f, hs / 4.4f) : 0.f;
    p.bobAmp += (targetAmp - p.bobAmp) * std::min(1.f, 8.f * dt);
    if (targetAmp > 0) p.bobPhase += dt * hs * 1.9f;

    // fall-distance tracking, consumed by survival fall damage
    p.landImpact = 0.f;
    if (p.flying || p.inWater) {
        p.fallDistance = 0.f;
    } else {
        double drop = p.lastY - p.pos.y;
        if (!p.onGround && drop > 0) p.fallDistance += (float)drop;
        if (p.onGround && p.fallDistance > 0.f) { p.landImpact = p.fallDistance; p.fallDistance = 0.f; }
    }
    p.lastY = p.pos.y;

    // fell out of the world
    if (p.pos.y < -12) {
        p.pos.y = w.surfaceY((int)std::floor(p.pos.x), (int)std::floor(p.pos.z)) + 1.0;
        p.vel = {0, 0, 0};
        p.fallDistance = 0.f; p.landImpact = 0.f;
    }
}

void playerHurt(Player& p, float dmg) {
    if (dmg <= 0.f || p.creative()) return;
    p.health = std::max(0.f, p.health - dmg);
    p.hurtFlash = 0.45f;
}

int invAdd(Player& p, uint8_t id, int count) {
    if (id == B_AIR || count <= 0) return 0;
    for (int i = 0; i < 9 && count > 0; i++)          // top up matching stacks first
        if (p.inv[i].id == id && p.inv[i].count < MAX_STACK) {
            int add = std::min(count, MAX_STACK - p.inv[i].count);
            p.inv[i].count = (uint8_t)(p.inv[i].count + add);
            count -= add;
        }
    for (int i = 0; i < 9 && count > 0; i++)          // then fill empty slots
        if (p.inv[i].empty()) {
            int add = std::min(count, MAX_STACK);
            p.inv[i].id = id; p.inv[i].count = (uint8_t)add;
            count -= add;
        }
    return count; // leftover that didn't fit
}

void playerSurvivalTick(Player& p, World& w, float dt) {
    if (p.hurtFlash > 0.f) p.hurtFlash -= dt;

    // fall damage: 1 HP per block past a 3-block safe drop
    if (p.landImpact > 3.5f) {
        playerHurt(p, std::floor(p.landImpact - 3.f));
        p.landImpact = 0.f;
    }

    // drowning: head underwater drains the air bar, then hurts each second
    Vec3d eye = p.eyePos();
    bool head = w.getBlock((int)std::floor(eye.x), (int)std::floor(eye.y),
                           (int)std::floor(eye.z)) == B_WATER;
    if (head) {
        p.air -= dt / 11.f;
        if (p.air <= 0.f) {
            p.air = 0.f;
            p.drownAccum += dt;
            if (p.drownAccum >= 1.f) { p.drownAccum = 0.f; playerHurt(p, 2.f); }
        }
    } else {
        p.air = std::min(1.f, p.air + dt * 4.f);
        p.drownAccum = 0.f;
    }

    // exhaustion from activity drains the saturation buffer, then hunger
    float hs = std::sqrt(p.vel.x * p.vel.x + p.vel.z * p.vel.z);
    float rate = 0.05f;                                   // idle metabolism
    if (p.onGround && hs > 0.5f) rate += 0.06f;           // walking
    if (p.sprinting) rate += 0.18f;                       // sprinting
    if (p.inWater) rate += 0.04f;
    p.exhaustion += rate * dt;
    while (p.exhaustion >= 1.f) {
        p.exhaustion -= 1.f;
        if (p.saturation > 0.f) p.saturation = std::max(0.f, p.saturation - 1.f);
        else p.hunger = std::max(0.f, p.hunger - 1.f);
    }

    // regenerate health while well fed
    if (p.health < 20.f && p.hunger >= 18.f) {
        p.regenAccum += dt;
        if (p.regenAccum >= 3.0f) {
            p.regenAccum = 0.f;
            p.health = std::min(20.f, p.health + 1.f);
            p.exhaustion += 3.f;
        }
    } else p.regenAccum = 0.f;

    // starvation slowly hurts but won't kill (floored at 1 HP) in this build
    if (p.hunger <= 0.f) {
        p.starveAccum += dt;
        if (p.starveAccum >= 3.0f) {
            p.starveAccum = 0.f;
            if (p.health > 1.f) p.health = std::max(1.f, p.health - 1.f);
        }
    } else p.starveAccum = 0.f;

    p.health = clampf(p.health, 0.f, 20.f);
    p.hunger = clampf(p.hunger, 0.f, 20.f);
}

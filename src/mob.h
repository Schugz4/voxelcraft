// Passive mobs (cows, pigs): data, wander AI, physics, spawning, ray-picking.
#pragma once
#include "vmath.h"
#include "world.h"
#include <vector>

enum MobType : uint8_t { MOB_COW, MOB_PIG };

struct Mob {
    Vec3d pos;            // feet center
    Vec3 vel;
    float yaw = 0;        // body facing (radians); head leads along velocity
    float health = 10;
    MobType type = MOB_COW;
    bool onGround = false;
    bool dead = false;
    // AI / animation
    float aiTimer = 0;    // time until the next idle/wander decision
    float wanderYaw = 0;  // desired heading
    bool moving = false;
    float panic = 0;      // flee timer after being hit
    float hurtFlash = 0;  // render flash when struck
    float legPhase = 0;   // walk-cycle phase
};

struct MobDims { float halfW, height; };
inline MobDims mobDims(MobType t) {
    return t == MOB_COW ? MobDims{0.45f, 1.30f} : MobDims{0.45f, 0.90f};
}
inline float mobMaxHealth(MobType) { return 10.f; }

void mobsInit(uint64_t seed);
void mobsUpdate(std::vector<Mob>& mobs, World& w, const Vec3d& player, float dt);
void mobsTrySpawn(std::vector<Mob>& mobs, World& w, const Vec3d& player);
// Index of the nearest mob the ray hits within maxDist (-1 if none); sets outDist.
int mobRaycast(const std::vector<Mob>& mobs, const Vec3d& eye, const Vec3& dir,
               float maxDist, float& outDist);

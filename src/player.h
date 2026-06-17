// Player state, movement physics, collision, and survival systems.
#pragma once
#include "vmath.h"
#include "world.h"
#include "platform.h"

enum GameMode : uint8_t { MODE_SURVIVAL = 0, MODE_CREATIVE = 1 };

struct ItemStack {
    uint8_t id = B_AIR;
    uint8_t count = 0;
    bool empty() const { return id == B_AIR || count == 0; }
};

// A block/item dropped into the world, collected by walking near it.
struct DroppedItem {
    Vec3d pos;
    Vec3 vel;
    uint8_t id = B_AIR;
    uint8_t count = 1;
    float age = 0.f;
    float pickupDelay = 0.4f; // can't be collected until this counts down
    bool dead = false;
};

struct Player {
    Vec3d pos;   // feet center
    Vec3 vel;
    float yaw = -1.5707963f, pitch = 0.f;
    bool onGround = false, flying = false, inWater = false;
    bool sprinting = false, sneaking = false;
    int slot = 0;
    ItemStack inv[9];
    double lastSpaceTap = -10.0;
    float bobPhase = 0.f, bobAmp = 0.f;

    // survival state
    GameMode mode = MODE_SURVIVAL;
    float health = 20.f;      // 0..20 (10 hearts)
    float hunger = 20.f;      // 0..20 (10 drumsticks)
    float saturation = 5.f;   // hidden buffer drained before hunger
    float air = 1.f;          // 0..1 breath underwater
    float exhaustion = 0.f;   // accumulates from activity -> drains saturation/hunger
    float hurtFlash = 0.f;    // red screen flash timer
    float fallDistance = 0.f; // blocks fallen since last on ground
    float landImpact = 0.f;   // fall distance captured the frame we land (else 0)
    double lastY = 0;         // previous frame feet y, for fall accumulation
    float regenAccum = 0.f, starveAccum = 0.f, drownAccum = 0.f, hungerAccum = 0.f;

    bool creative() const { return mode == MODE_CREATIVE; }
    uint8_t held() const { return inv[slot].id; }

    float eyeHeight() const { return sneaking ? 1.50f : 1.62f; }
    Vec3 forward() const {
        return {std::cos(pitch) * std::cos(yaw), std::sin(pitch), std::cos(pitch) * std::sin(yaw)};
    }
    Vec3d eyePos() const {
        return {pos.x, pos.y + eyeHeight() + std::sin(bobPhase) * 0.045f * bobAmp, pos.z};
    }
};

constexpr float PLAYER_HALF = 0.3f;
constexpr float PLAYER_HEIGHT = 1.8f;

void playerLook(Player& p, float dx, float dy);
void playerPhysics(Player& p, World& w, const Input& in, float dt, double now);
// Health/hunger/air/fall-damage update; only call in survival mode.
void playerSurvivalTick(Player& p, World& w, float dt);
void playerHurt(Player& p, float dmg);
// Add items to the inventory (stacking); returns the count that did not fit.
int invAdd(Player& p, uint8_t id, int count);
// True if a solid block placed at (bx,by,bz) would intersect the player.
bool blockIntersectsPlayer(const Player& p, int bx, int by, int bz);

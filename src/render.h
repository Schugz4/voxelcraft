// Rendering: shaders, sky/sun/clouds, chunk drawing, selection outline, HUD, screenshots.
#pragma once
#include "vmath.h"
#include "world.h"
#include "player.h"
#include "mob.h"

struct DayState {
    float dayFactor;   // 0 night .. 1 day (light multiplier for skylight)
    float nightFactor; // for stars
    Vec3 skyTop, skyHorizon, fogColor;
    Vec3 sunDir;
};

bool renderInit(unsigned seed);
DayState computeDay(float t01);
void renderScene(World& w, const Player& p, const DayState& day, int renderDist,
                 float fovDeg, int width, int height, const RayHit& target,
                 double timeSec, bool eyeInWater, int breakStage = -1);
void renderDroppedItems(const std::vector<DroppedItem>& items, World& w, const Player& p,
                        const DayState& day, float fovDeg, int width, int height, double timeSec);
void renderMobs(const std::vector<Mob>& mobs, World& w, const Player& p, const DayState& day,
                float fovDeg, int width, int height);
void renderUI(const Player& p, int width, int height, bool paused, bool eyeInWater);

// Crafting screen layout (shared by the renderer and click hit-testing).
struct SlotRect { float x, y, w, h; };
struct CraftLayout {
    SlotRect grid[9]; // 3x3 crafting grid
    SlotRect out;     // result slot
    SlotRect inv[9];  // player inventory row
};
CraftLayout craftLayout(int width, int height);
void renderCraft(const ItemStack grid[9], const ItemStack inv[9], const ItemStack& cursor,
                 int mouseX, int mouseY, int width, int height);

// First-person held item in the corner; animates while eating (eatProgress 0..1).
void renderHeldItem(uint8_t heldId, bool eating, float eatTime, float swing,
                    float bobPhase, float bobAmp, double timeSec, int width, int height);

bool savePNG(const char* path, int width, int height); // current framebuffer

// Block registry: every block type and its gameplay/render properties.
#pragma once
#include <cstdint>

enum BlockId : uint8_t {
    B_AIR = 0,
    B_GRASS, B_DIRT, B_STONE, B_COBBLE, B_PLANKS, B_LOG, B_LEAVES,
    B_SAND, B_WATER, B_GLASS, B_SNOWGRASS, B_SNOW, B_BEDROCK,
    B_COALORE, B_IRONORE, B_DIAMONDORE, B_GLOWSTONE, B_TORCH,
    B_TALLGRASS, B_FLOWER_R, B_FLOWER_Y, B_CACTUS, B_BRICKS,
    B_COUNT
};

// 16x16 texture tiles inside the 256x256 atlas (16 tiles per row).
enum Tile : uint8_t {
    T_GRASS_TOP, T_GRASS_SIDE, T_DIRT, T_STONE, T_COBBLE, T_PLANKS,
    T_LOG_SIDE, T_LOG_TOP, T_LEAVES, T_SAND, T_WATER, T_GLASS,
    T_SNOW_SIDE, T_SNOW, T_BEDROCK, T_COAL, T_IRON, T_DIAMOND,
    T_GLOWSTONE, T_TORCH, T_TALLGRASS, T_FLOWER_R, T_FLOWER_Y,
    T_CACTUS_SIDE, T_CACTUS_TOP, T_BRICKS, T_WHITE, T_SUN, T_MOON,
    T_CRACK_0, T_CRACK_1, T_CRACK_2, T_CRACK_3, T_CRACK_4,
    T_CRACK_5, T_CRACK_6, T_CRACK_7, T_CRACK_8, T_CRACK_9,
    T_APPLE, T_HEART_BG, T_HEART_FULL, T_HEART_HALF,
    T_FOOD_BG, T_FOOD_FULL, T_FOOD_HALF, T_BUBBLE, T_BUBBLE_POP,
    T_BEEF, T_PORK, T_STICK, T_COAL_ITEM, T_IRON_INGOT,
    T_SWORD_W, T_SWORD_S, T_SWORD_I,
    T_PICK_W, T_PICK_S, T_PICK_I,
    T_AXE_W, T_AXE_S, T_AXE_I,
    T_COUNT
};
constexpr int BREAK_STAGES = 10; // T_CRACK_0..9

struct BlockInfo {
    const char* name;
    bool solid;        // has collision, contributes to ambient occlusion
    bool opaque;       // fully blocks light and hides adjacent faces
    bool cross;        // rendered as an X (plants, torch)
    uint8_t atten;     // extra light attenuation when not opaque (water/leaves)
    uint8_t emit;      // emitted block light, 0..15
    uint8_t tileTop, tileSide, tileBot;
    bool cutout;       // alpha-tested texture
    bool replaceable;  // placing a block into this cell replaces it
    float breakTime;   // seconds to mine by holding; 0 = instant, big = unbreakable
};

extern const BlockInfo BLOCKS[B_COUNT];

// Items: ids 1..B_COUNT-1 are placeable blocks; ids at/after B_COUNT are non-block
// items (carried in the inventory, not placeable). Keep total under 255.
enum ItemId : uint8_t {
    I_APPLE = B_COUNT,
    I_BEEF, I_PORKCHOP, I_STICK, I_COAL, I_IRON,
    I_WOOD_SWORD, I_STONE_SWORD, I_IRON_SWORD,
    I_WOOD_PICK, I_STONE_PICK, I_IRON_PICK,
    I_WOOD_AXE, I_STONE_AXE, I_IRON_AXE,
    ITEM_COUNT
};
constexpr int MAX_STACK = 64;

const char* itemName(uint8_t id);
int  itemTile(uint8_t id);          // atlas tile for HUD icon / dropped sprite
bool itemPlaceable(uint8_t id);     // can be placed into the world as a block
int  itemFoodPoints(uint8_t id);    // hunger restored when eaten; 0 if inedible
uint8_t blockDrop(uint8_t blockId); // what a broken block yields (B_AIR = nothing)

// Tools
bool  isTool(uint8_t id);
float attackDamage(uint8_t heldId);            // damage dealt to mobs (bare hand = 3)
float mineMultiplier(uint8_t heldId, uint8_t blockId); // break-speed factor (>= 1)

inline bool blockOpaque(uint8_t id) { return BLOCKS[id].opaque; }
inline bool blockSolid(uint8_t id) { return BLOCKS[id].solid; }
// A face of `self` against neighbor `nb` is drawn when this returns true.
inline bool faceVisible(uint8_t self, uint8_t nb) {
    if (BLOCKS[nb].opaque) return false;
    if (nb == self && self != B_LEAVES) return false; // cull water-water, glass-glass
    return true;
}

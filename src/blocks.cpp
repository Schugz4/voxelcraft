#include "blocks.h"

// ---- tools -----------------------------------------------------------------
enum { TK_SWORD, TK_PICK, TK_AXE };
enum { TM_WOOD, TM_STONE, TM_IRON };
struct ToolDef { const char* name; uint8_t kind, mat; int tile, dmg; };
// indexed by (id - I_WOOD_SWORD); order matches the ItemId enum
static const ToolDef TOOLS[9] = {
    {"Wooden Sword",   TK_SWORD, TM_WOOD,  T_SWORD_W, 6},
    {"Stone Sword",    TK_SWORD, TM_STONE, T_SWORD_S, 7},
    {"Iron Sword",     TK_SWORD, TM_IRON,  T_SWORD_I, 8},
    {"Wooden Pickaxe", TK_PICK,  TM_WOOD,  T_PICK_W,  3},
    {"Stone Pickaxe",  TK_PICK,  TM_STONE, T_PICK_S,  3},
    {"Iron Pickaxe",   TK_PICK,  TM_IRON,  T_PICK_I,  3},
    {"Wooden Axe",     TK_AXE,   TM_WOOD,  T_AXE_W,   7},
    {"Stone Axe",      TK_AXE,   TM_STONE, T_AXE_S,   8},
    {"Iron Axe",       TK_AXE,   TM_IRON,  T_AXE_I,   9},
};
bool isTool(uint8_t id) { return id >= I_WOOD_SWORD && id <= I_IRON_AXE; }
float attackDamage(uint8_t id) { return isTool(id) ? (float)TOOLS[id - I_WOOD_SWORD].dmg : 3.f; }
static bool isStoneBlock(uint8_t b) {
    return b == B_STONE || b == B_COBBLE || b == B_COALORE || b == B_IRONORE ||
           b == B_DIAMONDORE || b == B_BRICKS;
}
static bool isWoodBlock(uint8_t b) { return b == B_PLANKS || b == B_LOG; }
float mineMultiplier(uint8_t held, uint8_t block) {
    if (!isTool(held)) return 1.f;
    const ToolDef& t = TOOLS[held - I_WOOD_SWORD];
    float m = t.mat == TM_WOOD ? 2.f : t.mat == TM_STONE ? 4.f : 6.f;
    if (t.kind == TK_PICK && isStoneBlock(block)) return m;
    if (t.kind == TK_AXE && isWoodBlock(block)) return m;
    return 1.f;
}

// name           solid  opaque cross atten emit  top            side           bottom        cutout replace break
const BlockInfo BLOCKS[B_COUNT] = {
    {"Air",        false, false, false, 0,  0,  T_WHITE,       T_WHITE,       T_WHITE,       false, true , 0.0f},
    {"Grass",      true,  true,  false, 0,  0,  T_GRASS_TOP,   T_GRASS_SIDE,  T_DIRT,        false, false, 0.55f},
    {"Dirt",       true,  true,  false, 0,  0,  T_DIRT,        T_DIRT,        T_DIRT,        false, false, 0.55f},
    {"Stone",      true,  true,  false, 0,  0,  T_STONE,       T_STONE,       T_STONE,       false, false, 2.5f},
    {"Cobblestone",true,  true,  false, 0,  0,  T_COBBLE,      T_COBBLE,      T_COBBLE,      false, false, 2.8f},
    {"Planks",     true,  true,  false, 0,  0,  T_PLANKS,      T_PLANKS,      T_PLANKS,      false, false, 1.5f},
    {"Log",        true,  true,  false, 0,  0,  T_LOG_TOP,     T_LOG_SIDE,    T_LOG_TOP,     false, false, 1.8f},
    {"Leaves",     true,  false, false, 1,  0,  T_LEAVES,      T_LEAVES,      T_LEAVES,      true,  false, 0.2f},
    {"Sand",       true,  true,  false, 0,  0,  T_SAND,        T_SAND,        T_SAND,        false, false, 0.5f},
    {"Water",      false, false, false, 1,  0,  T_WATER,       T_WATER,       T_WATER,       false, true , 0.0f},
    {"Glass",      true,  false, false, 0,  0,  T_GLASS,       T_GLASS,       T_GLASS,       true,  false, 0.3f},
    {"Snowy Grass",true,  true,  false, 0,  0,  T_SNOW,        T_SNOW_SIDE,   T_DIRT,        false, false, 0.6f},
    {"Snow",       true,  true,  false, 0,  0,  T_SNOW,        T_SNOW,        T_SNOW,        false, false, 0.3f},
    {"Bedrock",    true,  true,  false, 0,  0,  T_BEDROCK,     T_BEDROCK,     T_BEDROCK,     false, false, 1e9f},
    {"Coal Ore",   true,  true,  false, 0,  0,  T_COAL,        T_COAL,        T_COAL,        false, false, 3.0f},
    {"Iron Ore",   true,  true,  false, 0,  0,  T_IRON,        T_IRON,        T_IRON,        false, false, 3.5f},
    {"Diamond Ore",true,  true,  false, 0,  0,  T_DIAMOND,     T_DIAMOND,     T_DIAMOND,     false, false, 3.8f},
    {"Glowstone",  true,  true,  false, 0,  15, T_GLOWSTONE,   T_GLOWSTONE,   T_GLOWSTONE,   false, false, 0.4f},
    {"Torch",      false, false, true,  0,  14, T_TORCH,       T_TORCH,       T_TORCH,       true,  false, 0.0f},
    {"Tall Grass", false, false, true,  0,  0,  T_TALLGRASS,   T_TALLGRASS,   T_TALLGRASS,   true,  true , 0.0f},
    {"Rose",       false, false, true,  0,  0,  T_FLOWER_R,    T_FLOWER_R,    T_FLOWER_R,    true,  true , 0.0f},
    {"Dandelion",  false, false, true,  0,  0,  T_FLOWER_Y,    T_FLOWER_Y,    T_FLOWER_Y,    true,  true , 0.0f},
    {"Cactus",     true,  true,  false, 0,  0,  T_CACTUS_TOP,  T_CACTUS_SIDE, T_CACTUS_TOP,  false, false, 0.5f},
    {"Bricks",     true,  true,  false, 0,  0,  T_BRICKS,      T_BRICKS,      T_BRICKS,      false, false, 2.8f},
};

const char* itemName(uint8_t id) {
    if (id < B_COUNT) return BLOCKS[id].name;
    if (isTool(id)) return TOOLS[id - I_WOOD_SWORD].name;
    switch (id) {
        case I_APPLE: return "Apple";
        case I_BEEF: return "Raw Beef";
        case I_PORKCHOP: return "Raw Porkchop";
        case I_STICK: return "Stick";
        case I_COAL: return "Coal";
        case I_IRON: return "Iron Ingot";
        default: return "?";
    }
}

int itemTile(uint8_t id) {
    if (id < B_COUNT) return BLOCKS[id].tileSide;
    if (isTool(id)) return TOOLS[id - I_WOOD_SWORD].tile;
    switch (id) {
        case I_APPLE: return T_APPLE;
        case I_BEEF: return T_BEEF;
        case I_PORKCHOP: return T_PORK;
        case I_STICK: return T_STICK;
        case I_COAL: return T_COAL_ITEM;
        case I_IRON: return T_IRON_INGOT;
        default: return T_WHITE;
    }
}

bool itemPlaceable(uint8_t id) {
    return id != B_AIR && id < B_COUNT && id != B_WATER;
}

int itemFoodPoints(uint8_t id) {
    switch (id) {
        case I_APPLE: return 4;
        case I_BEEF: return 3;
        case I_PORKCHOP: return 3;
        default: return 0;
    }
}

uint8_t blockDrop(uint8_t b) {
    switch (b) {
        case B_GRASS:     return B_DIRT;       // grass turns to dirt
        case B_SNOWGRASS: return B_DIRT;
        case B_STONE:     return B_COBBLE;     // stone yields cobblestone
        case B_COALORE:   return I_COAL;       // coal ore yields coal
        case B_IRONORE:   return I_IRON;       // iron ore drops smelted iron (no furnace)
        case B_GLASS:     return B_AIR;        // glass shatters
        case B_LEAVES:    return B_AIR;        // handled by caller (apple/sapling chance)
        case B_BEDROCK:   return B_AIR;        // unbreakable anyway
        default:          return b;            // most blocks drop themselves
    }
}

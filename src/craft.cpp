#include "craft.h"
#include "blocks.h"
#include <algorithm>

// Each recipe lists the item types it needs (one per crafting slot, in any
// arrangement). Matching ignores how many sit in each slot.
struct Recipe {
    uint8_t in[9];
    int n;
    uint8_t out;
    uint8_t count;
};

static const Recipe RECIPES[] = {
    {{B_LOG}, 1, B_PLANKS, 4},                          // 1 log  -> 4 planks
    {{B_PLANKS, B_PLANKS}, 2, I_STICK, 4},              // 2 planks -> 4 sticks
    {{I_STICK, I_COAL}, 2, B_TORCH, 4},                 // stick + coal -> 4 torches
    {{B_COBBLE, B_COBBLE, B_COBBLE, B_COBBLE}, 4, B_BRICKS, 4}, // 4 cobble -> 4 bricks
};

// Shaped recipes: a 3x3 pattern (row-major, row 0 = top; 0 = empty) matched against
// the grid's filled bounding box, so the shape can sit anywhere in the grid.
struct Shaped {
    uint8_t pat[9];
    uint8_t out, count;
};
#define _ 0
static const Shaped SHAPED[] = {
    // swords: material over material over stick
    {{_, B_PLANKS, _, _, B_PLANKS, _, _, I_STICK, _}, I_WOOD_SWORD, 1},
    {{_, B_COBBLE, _, _, B_COBBLE, _, _, I_STICK, _}, I_STONE_SWORD, 1},
    {{_, I_IRON,   _, _, I_IRON,   _, _, I_STICK, _}, I_IRON_SWORD, 1},
    // pickaxes: three material across the top, two sticks down the middle
    {{B_PLANKS, B_PLANKS, B_PLANKS, _, I_STICK, _, _, I_STICK, _}, I_WOOD_PICK, 1},
    {{B_COBBLE, B_COBBLE, B_COBBLE, _, I_STICK, _, _, I_STICK, _}, I_STONE_PICK, 1},
    {{I_IRON,   I_IRON,   I_IRON,   _, I_STICK, _, _, I_STICK, _}, I_IRON_PICK, 1},
    // axes: L of material with two sticks down the middle
    {{B_PLANKS, B_PLANKS, _, B_PLANKS, I_STICK, _, _, I_STICK, _}, I_WOOD_AXE, 1},
    {{B_COBBLE, B_COBBLE, _, B_COBBLE, I_STICK, _, _, I_STICK, _}, I_STONE_AXE, 1},
    {{I_IRON,   I_IRON,   _, I_IRON,   I_STICK, _, _, I_STICK, _}, I_IRON_AXE, 1},
};
#undef _

static bool matchShaped(const ItemStack grid[9], const Shaped& r) {
    int gr0 = 9, gr1 = -1, gc0 = 9, gc1 = -1, rr0 = 9, rr1 = -1, rc0 = 9, rc1 = -1;
    for (int i = 0; i < 9; i++) {
        if (!grid[i].empty()) {
            gr0 = std::min(gr0, i / 3); gr1 = std::max(gr1, i / 3);
            gc0 = std::min(gc0, i % 3); gc1 = std::max(gc1, i % 3);
        }
        if (r.pat[i] != 0) {
            rr0 = std::min(rr0, i / 3); rr1 = std::max(rr1, i / 3);
            rc0 = std::min(rc0, i % 3); rc1 = std::max(rc1, i % 3);
        }
    }
    if (gr1 < 0 || rr1 < 0) return false;
    if (gr1 - gr0 != rr1 - rr0 || gc1 - gc0 != rc1 - rc0) return false; // different shape
    for (int dr = 0; dr <= gr1 - gr0; dr++)
        for (int dc = 0; dc <= gc1 - gc0; dc++) {
            const ItemStack& g = grid[(gr0 + dr) * 3 + (gc0 + dc)];
            uint8_t have = g.empty() ? 0 : g.id;
            if (have != r.pat[(rr0 + dr) * 3 + (rc0 + dc)]) return false;
        }
    return true;
}

bool craftMatch(const ItemStack grid[9], uint8_t& outId, uint8_t& outCount) {
    for (const Shaped& s : SHAPED)
        if (matchShaped(grid, s)) { outId = s.out; outCount = s.count; return true; }

    uint8_t types[9];
    int nt = 0;
    for (int i = 0; i < 9; i++)
        if (!grid[i].empty()) types[nt++] = grid[i].id;
    if (nt == 0) return false;
    std::sort(types, types + nt);
    for (const Recipe& r : RECIPES) {
        if (r.n != nt) continue;
        uint8_t want[9];
        for (int i = 0; i < r.n; i++) want[i] = r.in[i];
        std::sort(want, want + r.n);
        bool eq = true;
        for (int i = 0; i < r.n; i++)
            if (want[i] != types[i]) { eq = false; break; }
        if (eq) { outId = r.out; outCount = r.count; return true; }
    }
    return false;
}

void craftConsume(ItemStack grid[9]) {
    for (int i = 0; i < 9; i++)
        if (!grid[i].empty() && --grid[i].count == 0) grid[i] = ItemStack{};
}

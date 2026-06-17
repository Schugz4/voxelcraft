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

bool craftMatch(const ItemStack grid[9], uint8_t& outId, uint8_t& outCount) {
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

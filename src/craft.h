// Crafting: shapeless recipe matching over a 3x3 grid (counts in a slot don't matter;
// each craft consumes one item from every filled slot, Minecraft-style).
#pragma once
#include "player.h" // ItemStack

// If the grid's filled slots match a recipe, returns true and the result id/count.
bool craftMatch(const ItemStack grid[9], uint8_t& outId, uint8_t& outCount);
// Consume one item from each filled slot (call once per craft).
void craftConsume(ItemStack grid[9]);

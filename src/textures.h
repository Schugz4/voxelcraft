// Procedurally generated pixel-art textures: block atlas + cloud layer.
#pragma once

// 256x256 RGBA atlas of 16x16 tiles (see Tile enum in blocks.h). Returns GL texture id.
unsigned createAtlasTexture(unsigned seed);
// 128x128 tileable cloud alpha texture. Returns GL texture id.
unsigned createCloudTexture(unsigned seed);

constexpr int ATLAS_TILES = 16;  // tiles per row/column
constexpr float TILE_UV = 1.0f / ATLAS_TILES;

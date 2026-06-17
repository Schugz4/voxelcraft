// Chunk meshing: builds GPU geometry with per-vertex smooth light + ambient occlusion.
#pragma once
#include "world.h"

void meshInitGL();
unsigned meshSharedEBO();
// Rebuild geometry for one chunk (requires all 8 horizontal neighbors >= LIT).
void meshChunk(World& w, Chunk* c);
bool chunkMeshable(World& w, Chunk* c);
// Scan around the player and (re)mesh up to `budget` chunks, nearest first.
void meshUpdate(World& w, double px, double pz, int renderDist, int budget);

// Vertex layout: x,y,z (chunk-local), u,v, skyLight, blockLight  -> 7 floats.
constexpr int VERT_FLOATS = 7;

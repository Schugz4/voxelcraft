# VoxelCraft

A playable Minecraft-style voxel game written from scratch in C++17. No engine, no
asset files, no third-party libraries — it talks directly to Xlib/GLX and OpenGL 3.3,
and every texture is generated procedurally at startup.

## Build & run

### Linux

```sh
make          # needs g++, libx11-dev, libgl-dev (present on most desktop installs)
./voxelcraft
```

### Windows

A prebuilt **`voxelcraft.exe`** is included. It is statically linked — just
double-click it (or run it from a terminal for the log output and CLI flags).
It needs nothing installed: only the standard Windows DLLs (`opengl32`, `gdi32`,
`user32`, `kernel32`, `msvcrt`) plus an OpenGL 3.3 driver, which every modern GPU
driver provides. A small console window opens alongside the game for logs; close
either to quit.

To rebuild the `.exe` from Linux with a MinGW-w64 cross-compiler:

```sh
make windows                                  # uses the MinGW prefix in the Makefile
make windows MINGW=x86_64-w64-mingw32-g++     # or your system's cross-g++
```

Use a **POSIX-threads** MinGW build (the game uses `std::thread`). On Windows
itself, the same `make windows` works under MSYS2 with `MINGW=g++`.

The world is saved to `world.dat` next to the executable on exit and every 60 s.
Delete it (or run with `--new`) for a fresh world — note that exiting a
`--new` session overwrites the previous save.

## Controls

| Input | Action |
|---|---|
| Mouse | look around |
| WASD | move |
| Space | jump / swim up |
| Double-Space or F | toggle flying (Space/Shift = up/down) |
| Ctrl | sprint |
| Shift | sneak (slow) / fly down |
| Left click | mine block (hold), or hit the mob you're aiming at |
| Right click | place block, or eat held food |
| Middle click | pick block into the hotbar (creative) |
| 1–9 / mouse wheel | select hotbar slot |
| **E** | **open / close the crafting screen** |
| **G** | **toggle Survival / Creative** |
| **Ctrl+N** | **switch to Creative mode** |
| T (hold) | fast-forward the day/night cycle |
| + / − | render distance (4–16 chunks) |
| F2 | save a screenshot PNG |
| F11 | fullscreen |
| Esc | release mouse; Esc again quits (click to re-capture) |

## Features

- **Survival and Creative modes** (toggle with **G**, default new worlds are survival):
  - *Survival*: health (10 hearts) and hunger (10 drumsticks) with a HUD. Mining blocks
    drops collectable items into a finite inventory (stacks of up to 64); placing
    consumes them. Grass drops dirt, stone drops cobblestone, leaves sometimes drop
    apples. Hold right-click with food to eat and restore hunger; you heal while
    well-fed. Fall damage, drowning (air bubbles when underwater), and starvation can
    hurt or kill you — dying respawns you at spawn. No flying.
  - *Creative*: invincible, instant block breaking, infinite blocks, and flight.
- **Passive mobs**: cows and pigs wander and graze on grassy surfaces in daylight,
  hopping over ledges and avoiding cliffs and water. Left-click to hit them (with
  knockback); they flee when struck and drop raw beef / porkchop (edible) when killed.
- **Crafting** (press **E**): a 3×3 crafting grid with your inventory and a result slot,
  click-to-move stacks (left = whole stack, right = one / half). Shaped and shapeless
  recipes: log → 4 planks, 2 planks → 4 sticks, stick + coal → 4 torches, 4 cobblestone
  → 4 bricks. Coal ore drops coal, and iron ore drops a smelted iron ingot directly
  (there's no furnace).
- **Tools** — swords, pickaxes, and axes in wood, stone, and iron (crafted from the
  material + sticks in the usual shapes). **Swords and axes deal much more damage to
  animals** (iron sword 8, iron axe 9, vs 3 bare-handed). Pickaxes mine stone/ore far
  faster and axes mine wood faster (up to 6× with iron); each tool only speeds up its
  own block type.
- **Held-item view**: the item you're holding is shown in first person and swings when
  you use it. Eating food plays an animation — the food jabs toward your mouth with
  crumbs flying — while it's consumed.
- Infinite procedurally generated world: rolling plains, forests, deserts with cacti,
  snowy pine lands, mountains, beaches, oceans, winding cave tunnels and caverns,
  coal/iron/diamond ore, bedrock floor.
- Minecraft-style lighting engine: flood-fill skylight + block light with smooth
  per-vertex interpolation and ambient occlusion. Caves are genuinely dark — carry
  torches (slot 8) or glowstone (slot 9).
- Day/night cycle with sun, moon, stars, sunset colors, and drifting blocky clouds.
- Water with translucent rendering and swimming (Space to surface, jump out at edges).
- Progressive block breaking: hold left-click to mine — blocks take time based on
  hardness (dirt is quick, stone/ore slow, plants instant, bedrock unbreakable) and
  a 10-stage cracking overlay animates on the block as it breaks, just like Minecraft.
- 23 block types; build with anything via middle-click pick-block.
- Physics: gravity, jumping, sprinting (FOV kick), sneaking, swimming, flying.
- World persistence (modified chunks + player state, RLE-compressed `world.dat`).
- Multithreaded chunk generation that streams around you as you explore.

## CLI flags

```
--seed N                         world seed for a new world
--new                            ignore the existing save
--survival | --creative          start a new world in that mode (default survival)
--rd N                           initial render distance (4-16)
--time 0..1                      set time of day (0.0 sunrise, 0.25 noon, 0.5 sunset)
--screenshot out.png [x y z yaw pitch]   load, render one frame, save PNG, exit
--breakstage 0..9                with --screenshot, draw a crack overlay on the aimed block
--hp N / --food N                with --screenshot, set the HUD health/hunger bars
--bench SECONDS                  automated fly-through benchmark, prints fps
--selftest [edits]               lighting-engine consistency check
--fullbright                     debug: render everything fully lit
```

## Code layout

```
src/platform_x11.cpp  Linux window, GLX 3.3 context, input (no GLFW/SDL)
src/platform_win32.cpp Windows window, WGL 3.3 context, raw-input mouse (no GLFW/SDL)
src/glfn.*            OpenGL entry point loader (GLX on Linux, WGL on Windows)
src/textures.cpp      procedural 16x16 pixel-art texture atlas + clouds
src/noise.*           Perlin/fBm noise, hashing
src/world.*           chunks, terrain gen, lighting engine, raycast, save/load
src/mesh.*            chunk mesher: face culling, AO, smooth light, greedy buffers
src/player.*          movement physics, collision, swimming, flying
src/render.*          shaders, sky/sun/clouds, chunk & HUD drawing, PNG writer
src/main.cpp          game loop and interaction
```

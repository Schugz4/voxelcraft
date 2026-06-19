// VoxelCraft: a playable Minecraft-style voxel game. Entry point + game loop.
#include "platform.h"
#include "glfn.h"
#include "vmath.h"
#include "world.h"
#include "mesh.h"
#include "player.h"
#include "mob.h"
#include "craft.h"
#include "render.h"
#include "textures.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <cmath>
#include <thread>
#include <vector>
#include <array>
#include <algorithm>
#include <string>

// Legacy player blob (pre-survival); detected by size to migrate old saves.
struct PlayerSaveV1 {
    double x, y, z;
    float yaw, pitch;
    uint8_t flying, slot;
    uint8_t hotbar[9];
    float dayTime;
    uint8_t pad[1];
};
// Current player blob: adds game mode, vitals, and stack counts.
struct PlayerSave {
    uint32_t tag;        // 'VXP2'
    double x, y, z;
    float yaw, pitch;
    uint8_t mode, slot, flying, pad0;
    float health, hunger, saturation, air, dayTime;
    uint8_t invId[9], invCount[9];
};
static const uint32_t PSAVE_TAG = 0x32505856u; // 'VXP2'

static const char* SAVE_PATH = "world.dat";
static const double DAY_LENGTH = 600.0; // seconds per full day cycle

static void printControls() {
    std::puts(
        "VoxelCraft controls:\n"
        "  Mouse        look            |  Left click   mine block / hit a cow or pig\n"
        "  WASD         move            |  Right click  place block / eat food\n"
        "  Space        jump / swim up  |  Middle click pick block (creative)\n"
        "  Ctrl         sprint          |  1-9 / wheel  select hotbar slot\n"
        "  Shift        sneak / fly down|  G            toggle Survival / Creative\n"
        "  E            crafting screen |  T (hold)     fast-forward time\n"
        "  Ctrl+N       switch to Creative|  F / 2x Space toggle fly (creative)\n"
        "  +/-          render distance |  F2 screenshot, F11 fullscreen\n"
        "  Survival: mine blocks to collect drops, manage health & hunger, eat apples\n"
        "            (drop from leaves). Falling and drowning hurt; eat to heal.\n"
        "  Esc          release mouse (again: quit). Click to recapture.\n");
}

int main(int argc, char** argv) {
    uint64_t seed = (uint64_t)std::time(nullptr) * 2654435761u ^ 0x9E3779B97F4A7C15ull;
    bool freshWorld = false, fullbright = false;
    bool screenshotMode = false;
    std::string screenshotPath;
    bool havePose = false;
    double poseX = 0, poseY = 0, poseZ = 0;
    float poseYaw = 0, posePitch = 0;
    float forcedTime = -1.f;
    int renderDist = 8;
    int selftestEdits = 0;
    double benchSeconds = 0;
    int breakStageArg = -1; // debug: --breakstage N forces a crack overlay in screenshots
    int forceMode = -1;     // -1 = default(survival), 0 = survival, 1 = creative
    float dbgHealth = -1, dbgFood = -1; // debug HUD values for screenshots
    bool dropDemo = false;              // debug: spawn item billboards in a screenshot
    bool mobDemo = false;               // debug: spawn a cow + pig in a screenshot
    bool craftDemo = false;             // debug: render the crafting screen in a screenshot
    bool eatDemo = false;               // debug: render the eating animation in a screenshot
    std::vector<std::array<int, 4>> placements; // debug: --place x y z id

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--seed" && i + 1 < argc) seed = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--new") freshWorld = true;
        else if (a == "--fullbright") fullbright = true;
        else if (a == "--rd" && i + 1 < argc) renderDist = std::atoi(argv[++i]);
        else if (a == "--time" && i + 1 < argc) forcedTime = (float)std::atof(argv[++i]);
        else if (a == "--selftest") selftestEdits = (i + 1 < argc && argv[i + 1][0] != '-')
                                                        ? std::atoi(argv[++i]) : 600;
        else if (a == "--bench" && i + 1 < argc) benchSeconds = std::atof(argv[++i]);
        else if (a == "--breakstage" && i + 1 < argc) breakStageArg = std::atoi(argv[++i]);
        else if (a == "--creative") forceMode = MODE_CREATIVE;
        else if (a == "--survival") forceMode = MODE_SURVIVAL;
        else if (a == "--hp" && i + 1 < argc) dbgHealth = (float)std::atof(argv[++i]);
        else if (a == "--food" && i + 1 < argc) dbgFood = (float)std::atof(argv[++i]);
        else if (a == "--dropdemo") dropDemo = true;
        else if (a == "--mobdemo") mobDemo = true;
        else if (a == "--craftdemo") craftDemo = true;
        else if (a == "--eatdemo") eatDemo = true;
        else if (a == "--place" && i + 4 < argc) {
            placements.push_back({std::atoi(argv[i + 1]), std::atoi(argv[i + 2]),
                                  std::atoi(argv[i + 3]), std::atoi(argv[i + 4])});
            i += 4;
        }
        else if (a == "--screenshot" && i + 1 < argc) {
            screenshotMode = true;
            screenshotPath = argv[++i];
            if (i + 5 < argc && (argv[i + 1][0] != '-' || std::isdigit(argv[i + 1][1]))) {
                poseX = std::atof(argv[++i]); poseY = std::atof(argv[++i]);
                poseZ = std::atof(argv[++i]);
                poseYaw = (float)std::atof(argv[++i]); posePitch = (float)std::atof(argv[++i]);
                havePose = true;
            }
        } else if (a == "--help" || a == "-h") {
            std::printf("usage: %s [--seed N] [--new] [--rd N] [--selftest [edits]]\n"
                        "          [--screenshot out.png [x y z yawDeg pitchDeg]] [--time 0..1]\n"
                        "          [--survival|--creative] [--breakstage 0..9] [--place x y z id]\n"
                        "          [--hp N] [--food N] [--fullbright]\n", argv[0]);
            return 0;
        }
    }
    renderDist = renderDist < 4 ? 4 : (renderDist > 16 ? 16 : renderDist);

    if (selftestEdits > 0) {
        int bad = worldSelfTest(12345, selftestEdits, true);
        return bad ? 1 : 0;
    }

    // ---- world setup (before GL so the seed can come from the save file)
    World world;
    std::vector<uint8_t> blob;
    bool loaded = false;
    if (!freshWorld && world.loadWorld(SAVE_PATH, blob)) {
        loaded = true;
        seed = world.seed;
        std::printf("Loaded world.dat (seed %llu, %zu modified chunks)\n",
                    (unsigned long long)seed, world.savedChunks.size());
    }
    int hw = (int)std::thread::hardware_concurrency();
    int workers = hw > 4 ? (hw - 2 > 6 ? 6 : hw - 2) : 2;
    world.init(seed, workers);

    if (!platInit(1280, 720, "VoxelCraft")) return 1;
    if (!loadGLFunctions()) { platShutdown(); return 1; }
    std::printf("OpenGL: %s | %s\n", (const char*)glGetString(GL_VERSION),
                (const char*)glGetString(GL_RENDERER));
    if (!renderInit((unsigned)seed)) { platShutdown(); return 1; }
    printControls();

    // ---- player setup
    static const uint8_t CREATIVE_BAR[9] = {B_GRASS, B_DIRT, B_STONE, B_COBBLE, B_PLANKS,
                                            B_LOG, B_GLASS, B_TORCH, B_GLOWSTONE};
    Player p;
    float dayTime = 0.10f;
    if (loaded && blob.size() == sizeof(PlayerSave) &&
        *reinterpret_cast<const uint32_t*>(blob.data()) == PSAVE_TAG) {
        PlayerSave ps;
        std::memcpy(&ps, blob.data(), sizeof ps);
        p.pos = {ps.x, ps.y, ps.z};
        p.yaw = ps.yaw; p.pitch = ps.pitch;
        p.mode = ps.mode ? MODE_CREATIVE : MODE_SURVIVAL;
        p.flying = ps.flying != 0;
        p.slot = ps.slot % 9;
        p.health = ps.health; p.hunger = ps.hunger;
        p.saturation = ps.saturation; p.air = ps.air;
        for (int i = 0; i < 9; i++) p.inv[i] = {ps.invId[i], ps.invCount[i]};
        dayTime = ps.dayTime;
    } else if (loaded && blob.size() == sizeof(PlayerSaveV1)) {
        // migrate a pre-survival world: keep it creative with its old hotbar
        PlayerSaveV1 ps;
        std::memcpy(&ps, blob.data(), sizeof ps);
        p.pos = {ps.x, ps.y, ps.z};
        p.yaw = ps.yaw; p.pitch = ps.pitch;
        p.mode = MODE_CREATIVE;
        p.flying = ps.flying != 0;
        p.slot = ps.slot % 9;
        for (int i = 0; i < 9; i++) p.inv[i] = {ps.hotbar[i], 99};
        dayTime = ps.dayTime;
    } else {
        int sx = 8, sz = 8;
        for (auto& [dx, dz] : spiralOffsets()) {
            int x = 8 + dx * 16, z = 8 + dz * 16;
            if (world.terrainHeight(x, z) > SEA_LEVEL + 1) { sx = x; sz = z; break; }
        }
        p.pos = {sx + 0.5, world.terrainHeight(sx, sz) + 1.05, sz + 0.5};
        p.mode = forceMode == MODE_CREATIVE ? MODE_CREATIVE : MODE_SURVIVAL;
        if (p.creative())
            for (int i = 0; i < 9; i++) p.inv[i] = {CREATIVE_BAR[i], 99};
        // survival starts with an empty inventory
    }
    if (forceMode >= 0) {  // CLI override (also for screenshots)
        p.mode = forceMode ? MODE_CREATIVE : MODE_SURVIVAL;
        if (p.creative() && p.inv[0].empty())
            for (int i = 0; i < 9; i++) p.inv[i] = {CREATIVE_BAR[i], 99};
    }
    p.lastY = p.pos.y;
    if (havePose) {
        p.pos = {poseX, poseY, poseZ};
        p.yaw = poseYaw * 0.01745329f;
        p.pitch = posePitch * 0.01745329f;
    }
    if (dbgHealth >= 0) p.health = dbgHealth;
    if (dbgFood >= 0) p.hunger = dbgFood;
    if (forcedTime >= 0.f) dayTime = forcedTime;
    world.genChunkSync((int)std::floor(p.pos.x) >> 4, (int)std::floor(p.pos.z) >> 4);

    std::vector<Mob> mobs;
    mobsInit(seed);

    // ---- screenshot mode: stream the world in, render once, save, exit
    if (screenshotMode) {
        double t0 = platTime();
        Input in;
        while (platTime() - t0 < 30.0) {
            platPoll(in);
            world.update(p.pos.x, p.pos.z, renderDist);
            for (auto it = placements.begin(); it != placements.end();)
                if (world.setBlock((*it)[0], (*it)[1], (*it)[2], (uint8_t)(*it)[3]))
                    it = placements.erase(it);
                else ++it;
            meshUpdate(world, p.pos.x, p.pos.z, renderDist, 64);
            bool done = world.pendingGenJobs() == 0 && placements.empty();
            if (done) {
                int pcx = (int)std::floor(p.pos.x) >> 4, pcz = (int)std::floor(p.pos.z) >> 4;
                for (auto& [dx, dz] : spiralOffsets()) {
                    if (dx * dx + dz * dz > renderDist * renderDist) break;
                    Chunk* c = world.getChunk(pcx + dx, pcz + dz);
                    if (!c || c->state != ChunkState::MESHED) { done = false; break; }
                }
            }
            if (done) break;
        }
        DayState day = computeDay(dayTime);
        if (fullbright) { day.dayFactor = 1.f; day.nightFactor = 0.f; }
        RayHit shot;
        int shotStage = -1;
        if (breakStageArg >= 0) {
            shot = world.raycast(p.eyePos(), p.forward(), 6.0f);
            if (shot.hit) shotStage = breakStageArg > 9 ? 9 : breakStageArg;
        }
        Vec3d eye = p.eyePos();
        bool eyeWater = world.getBlock((int)std::floor(eye.x), (int)std::floor(eye.y),
                                       (int)std::floor(eye.z)) == B_WATER;
        std::vector<DroppedItem> demoDrops;
        if (dropDemo) {
            const uint8_t ids[] = {I_APPLE, I_IRON, I_COAL, I_STICK, B_LOG};
            Vec3 f = p.forward();
            for (int i = 0; i < 5; i++) {
                Vec3 r = vcross(f, Vec3(0, 1, 0)).norm();
                DroppedItem d;
                d.pos = {eye.x + f.x * 2.4 + r.x * (i - 2) * 0.55,
                         eye.y + f.y * 2.4 - 0.35,
                         eye.z + f.z * 2.4 + r.z * (i - 2) * 0.55};
                d.id = ids[i]; d.count = 1; d.pickupDelay = 999.f;
                demoDrops.push_back(d);
            }
        }
        if (mobDemo) {                       // place a cow and a pig in front for a portrait
            Vec3 f(std::cos(p.yaw), 0, std::sin(p.yaw));
            Vec3 r = vcross(f, Vec3(0, 1, 0)).norm();
            auto groundY = [&](int x, int z) -> int { // top-down, skip trees/canopy
                for (int y = CHUNK_Y - 2; y > 1; y--) {
                    uint8_t b = world.getBlock(x, y, z);
                    if (b == B_GRASS || b == B_DIRT || b == B_SNOWGRASS || b == B_SAND) return y + 1;
                    if (blockSolid(b)) return -1;
                }
                return -1;
            };
            for (int i = 0; i < 2; i++) {
                int gx = (int)std::floor(p.pos.x + f.x * 3.5 + r.x * (i ? 0.9 : -0.9));
                int gz = (int)std::floor(p.pos.z + f.z * 3.5 + r.z * (i ? 0.9 : -0.9));
                int gy = groundY(gx, gz);
                if (gy < 0) gy = world.surfaceY(gx, gz);
                world.setBlock(gx, gy, gz, B_AIR);          // clear any plant above feet
                world.setBlock(gx, gy + 1, gz, B_AIR);
                Mob m;
                m.type = i ? MOB_PIG : MOB_COW;
                m.pos = {gx + 0.5, (double)gy, gz + 0.5};
                m.yaw = p.yaw + 3.14159f; // face the camera
                m.health = mobMaxHealth(m.type);
                mobs.push_back(m);
            }
        }
        for (int i = 0; i < 2; i++) {
            renderScene(world, p, day, renderDist, 75.f, platWidth(), platHeight(),
                        shot, platTime(), eyeWater, shotStage);
            renderMobs(mobs, world, p, day, 75.f, platWidth(), platHeight());
            renderDroppedItems(demoDrops, world, p, day, 75.f, platWidth(), platHeight(), platTime());
            renderUI(p, platWidth(), platHeight(), false, eyeWater);
            platSwap();
        }
        renderScene(world, p, day, renderDist, 75.f, platWidth(), platHeight(),
                    shot, platTime(), eyeWater, shotStage);
        renderMobs(mobs, world, p, day, 75.f, platWidth(), platHeight());
        renderDroppedItems(demoDrops, world, p, day, 75.f, platWidth(), platHeight(), platTime());
        if (eatDemo)
            renderHeldItem(I_APPLE, true, 0.17f, -1.f, 0.f, 0.f, platTime(), platWidth(), platHeight());
        renderUI(p, platWidth(), platHeight(), false, eyeWater);
        if (craftDemo) {
            ItemStack g[9] = {}, invd[9] = {}, curs = {I_IRON, 9};
            g[0] = {I_IRON, 1}; g[1] = {I_IRON, 1}; g[2] = {I_IRON, 1}; // iron pickaxe recipe
            g[4] = {I_STICK, 1}; g[7] = {I_STICK, 1};
            invd[0] = {I_WOOD_SWORD, 1}; invd[1] = {I_STONE_SWORD, 1}; invd[2] = {I_IRON_SWORD, 1};
            invd[3] = {I_WOOD_PICK, 1};  invd[4] = {I_STONE_PICK, 1};  invd[5] = {I_IRON_PICK, 1};
            invd[6] = {I_WOOD_AXE, 1};   invd[7] = {I_STONE_AXE, 1};   invd[8] = {I_IRON_AXE, 1};
            renderCraft(g, invd, curs, platWidth() / 2 + 60, platHeight() / 2, platWidth(), platHeight());
        }
        bool ok = savePNG(screenshotPath.c_str(), platWidth(), platHeight());
        std::printf("screenshot %s: %s\n", screenshotPath.c_str(), ok ? "written" : "FAILED");
        world.shutdown();
        platShutdown();
        return ok ? 0 : 1;
    }

    bool wantMouse = !benchSeconds;
    Input in;
    double benchStart = platTime(), benchFrames = 0, benchWorst = 0;
    double prev = platTime();
    double nextPlace = 0, nextBreak = 0, nextTitle = 0, nextSave = prev + 60.0;
    double nextAttack = 0, nextMobSpawn = prev + 1.0;
    float fovCur = 75.f;
    double fpsAccum = 0; int fpsFrames = 0; int fpsShown = 0;
    bool justCaptured = false;
    // progressive mining state
    bool mining = false;
    int mineX = 0, mineY = 0, mineZ = 0;
    double mineTime = 0;       // seconds spent on the current block
    int breakStage = -1;       // 0..9 crack overlay, -1 = none
    float eatTime = 0;         // seconds right-click held on food
    float swingT = 2.f;        // held-item swing animation phase (>=1 = idle)
    bool craftOpen = false;    // crafting screen (E)
    ItemStack craftGrid[9] = {};
    ItemStack cursor = {};     // stack held on the mouse in the crafting screen
    std::vector<DroppedItem> drops;
    uint32_t rngState = 0x9E3779B9u ^ (uint32_t)seed;
    auto frand = [&]() {
        rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
        return (rngState & 0xFFFFFF) / 16777216.f;
    };
    auto spawnDrop = [&](double x, double y, double z, uint8_t id, int count) {
        DroppedItem d;
        d.pos = {x, y, z};
        float ang = frand() * 6.2831853f, sp = 0.6f + frand() * 0.8f;
        d.vel = {std::cos(ang) * sp, 2.0f + frand() * 1.0f, std::sin(ang) * sp};
        d.id = id; d.count = (uint8_t)count; d.pickupDelay = 0.5f;
        drops.push_back(d);
    };
    auto updateDrops = [&](float dt) {
        for (auto& it : drops) {
            if (it.dead) continue;
            it.age += dt;
            if (it.age > 300.f) { it.dead = true; continue; }
            if (it.pickupDelay > 0) it.pickupDelay -= dt;
            it.vel.y -= 26.f * dt;
            if (it.vel.y < -45.f) it.vel.y = -45.f;
            it.vel.x *= (1.f - std::min(1.f, 6.f * dt));
            it.vel.z *= (1.f - std::min(1.f, 6.f * dt));
            int bx = (int)std::floor(it.pos.x), bz = (int)std::floor(it.pos.z);
            const double rad = 0.14; // item half-extent; rests this far above the block top
            double ny = it.pos.y + it.vel.y * dt;
            if (it.vel.y <= 0) {
                int below = (int)std::floor(ny - rad);          // block under the item's base
                if (blockSolid(world.getBlock(bx, below, bz))) {
                    ny = below + 1 + rad + 1e-4;                // stable rest, clear of the ground
                    it.vel.y = 0;
                }
            }
            it.pos.y = ny;
            int yc = (int)std::floor(it.pos.y + 0.1);
            double nx = it.pos.x + it.vel.x * dt;
            if (!blockSolid(world.getBlock((int)std::floor(nx), yc, bz))) it.pos.x = nx; else it.vel.x = 0;
            double nz = it.pos.z + it.vel.z * dt;
            if (!blockSolid(world.getBlock(bx, yc, (int)std::floor(nz)))) it.pos.z = nz; else it.vel.z = 0;
            if (it.pickupDelay <= 0 && p.mode == MODE_SURVIVAL) {
                double dx = it.pos.x - p.pos.x, dy = it.pos.y - (p.pos.y + 0.9), dz = it.pos.z - p.pos.z;
                if (dx * dx + dy * dy + dz * dz < 1.6 * 1.6) {
                    int left = invAdd(p, it.id, it.count);
                    if (left == 0) it.dead = true; else it.count = (uint8_t)left;
                }
            }
        }
        drops.erase(std::remove_if(drops.begin(), drops.end(),
                                   [](const DroppedItem& d) { return d.dead; }), drops.end());
    };

    auto closeCraft = [&]() {       // return grid + cursor items to the inventory
        for (int i = 0; i < 9; i++)
            if (!craftGrid[i].empty()) {
                int left = invAdd(p, craftGrid[i].id, craftGrid[i].count);
                if (left == 0) craftGrid[i] = ItemStack{}; else craftGrid[i].count = (uint8_t)left;
            }
        if (!cursor.empty()) {
            int left = invAdd(p, cursor.id, cursor.count);
            if (left == 0) cursor = ItemStack{}; else cursor.count = (uint8_t)left;
        }
        craftOpen = false;
        wantMouse = true;
    };

    auto saveAll = [&]() {
        PlayerSave ps = {};
        ps.tag = PSAVE_TAG;
        ps.x = p.pos.x; ps.y = p.pos.y; ps.z = p.pos.z;
        ps.yaw = p.yaw; ps.pitch = p.pitch;
        ps.mode = (uint8_t)p.mode;
        ps.flying = p.flying ? 1 : 0;
        ps.slot = (uint8_t)p.slot;
        ps.health = p.health; ps.hunger = p.hunger;
        ps.saturation = p.saturation; ps.air = p.air;
        ps.dayTime = dayTime;
        for (int i = 0; i < 9; i++) { ps.invId[i] = p.inv[i].id; ps.invCount[i] = p.inv[i].count; }
        std::vector<uint8_t> b(sizeof ps);
        std::memcpy(b.data(), &ps, sizeof ps);
        world.saveWorld(SAVE_PATH, b);
    };

    while (!platShouldClose()) {
        double now = platTime();
        float dt = (float)(now - prev);
        prev = now;
        if (dt > 0.05f) dt = 0.05f;

        platPoll(in);

        if (in.pressed[K_ESC]) {
            if (craftOpen) closeCraft();
            else if (platCaptured()) wantMouse = false;
            else break;
        }
        if (!platCaptured() && in.mbPressed[0] && !benchSeconds && !craftOpen) {
            wantMouse = true;
            justCaptured = true;
        }
        if (!platFocused()) wantMouse = false; // require a click after alt-tab
        if (wantMouse != platCaptured()) platSetCapture(wantMouse);
        bool active = platCaptured();
        if (benchSeconds > 0) {
            active = true;
            p.flying = true;
            in.down[K_W] = true;
            p.yaw += dt * 0.12f;
            benchFrames++;
            if (dt > benchWorst && benchFrames > 5) benchWorst = dt;
            if (now - benchStart > benchSeconds) {
                std::printf("bench: %.0f frames in %.1fs -> %.1f fps avg, worst frame %.1f ms\n",
                            benchFrames, now - benchStart,
                            benchFrames / (now - benchStart), benchWorst * 1000.0);
                world.shutdown();
                platShutdown();
                return 0;
            }
        }

        // ---- crafting screen interaction (mouse released, world frozen for the player)
        if (craftOpen) {
            CraftLayout cl = craftLayout(platWidth(), platHeight());
            int mx = in.mouseX, my = in.mouseY;
            auto hit = [&](const SlotRect& s) {
                return mx >= s.x && mx < s.x + s.w && my >= s.y && my < s.y + s.h;
            };
            auto slotClick = [&](ItemStack& slot, bool right) {
                if (!right) {                                  // left: pick up / drop / merge / swap
                    if (cursor.empty()) { cursor = slot; slot = ItemStack{}; }
                    else if (slot.empty()) { slot = cursor; cursor = ItemStack{}; }
                    else if (slot.id == cursor.id) {
                        int mv = std::min((int)cursor.count, MAX_STACK - slot.count);
                        slot.count = (uint8_t)(slot.count + mv);
                        cursor.count = (uint8_t)(cursor.count - mv);
                        if (cursor.count == 0) cursor = ItemStack{};
                    } else { ItemStack t = slot; slot = cursor; cursor = t; }
                } else {                                       // right: take half / place one
                    if (cursor.empty()) {
                        if (!slot.empty()) {
                            int half = (slot.count + 1) / 2;
                            cursor = {slot.id, (uint8_t)half};
                            slot.count = (uint8_t)(slot.count - half);
                            if (slot.count == 0) slot = ItemStack{};
                        }
                    } else if (slot.empty()) {
                        slot = {cursor.id, 1};
                        if (--cursor.count == 0) cursor = ItemStack{};
                    } else if (slot.id == cursor.id && slot.count < MAX_STACK) {
                        slot.count++;
                        if (--cursor.count == 0) cursor = ItemStack{};
                    }
                }
            };
            auto outputClick = [&]() {
                uint8_t oid, oc;
                if (!craftMatch(craftGrid, oid, oc)) return;
                if (cursor.empty()) { cursor = {oid, oc}; craftConsume(craftGrid); }
                else if (cursor.id == oid && cursor.count + oc <= MAX_STACK) {
                    cursor.count = (uint8_t)(cursor.count + oc);
                    craftConsume(craftGrid);
                }
            };
            for (int b = 0; b < 2; b++)
                if (in.mbPressed[b]) {
                    bool handled = false;
                    for (int i = 0; i < 9 && !handled; i++)
                        if (hit(cl.grid[i])) { slotClick(craftGrid[i], b == 1); handled = true; }
                    for (int i = 0; i < 9 && !handled; i++)
                        if (hit(cl.inv[i])) { slotClick(p.inv[i], b == 1); handled = true; }
                    if (!handled && hit(cl.out)) outputClick();
                }
        }

        if (active) playerLook(p, in.mouseDX, in.mouseDY);
        for (int k = 0; k < 9; k++)
            if (in.pressed[K_1 + k]) p.slot = k;
        if (in.wheel) p.slot = ((p.slot - in.wheel) % 9 + 9) % 9;
        if (in.pressed[K_F] && p.creative()) { p.flying = !p.flying; p.vel.y = 0; }
        if (in.pressed[K_G]) {                 // toggle Survival <-> Creative
            p.mode = p.creative() ? MODE_SURVIVAL : MODE_CREATIVE;
            p.flying = false;
            p.health = 20; p.hunger = 20; p.saturation = 5; p.air = 1;
            p.exhaustion = 0; p.hurtFlash = 0;
            mining = false; mineTime = 0;
            std::printf("Game mode: %s\n", p.creative() ? "Creative" : "Survival");
        }
        if (in.down[K_CTRL] && in.pressed[K_N] && !p.creative()) { // Ctrl+N -> Creative
            p.mode = MODE_CREATIVE;
            p.flying = false;
            p.health = 20; p.hunger = 20; p.saturation = 5; p.air = 1;
            p.exhaustion = 0; p.hurtFlash = 0;
            mining = false; mineTime = 0;
            std::printf("Game mode: Creative\n");
        }
        if (in.pressed[K_E]) {                 // open/close crafting screen
            if (craftOpen) closeCraft();
            else { craftOpen = true; wantMouse = false; mining = false; mineTime = 0; }
        }
        if (in.pressed[K_F11]) platToggleFullscreen();
        if (in.pressed[K_PLUS] && renderDist < 16) renderDist++;
        if (in.pressed[K_MINUS] && renderDist > 4) renderDist--;
        if (in.pressed[K_F2]) {
            char name[64];
            std::snprintf(name, sizeof name, "screenshot_%ld.png", (long)std::time(nullptr));
            savePNG(name, platWidth(), platHeight());
            std::printf("saved %s\n", name);
        }

        dayTime = (float)std::fmod(dayTime + dt / DAY_LENGTH + (in.down[K_T] ? dt * 0.05 : 0), 1.0);

        if (active) playerPhysics(p, world, in, dt, now);
        if (active && p.mode == MODE_SURVIVAL) {
            playerSurvivalTick(p, world, dt);
            if (p.health <= 0.f) {              // death -> respawn at spawn, keep inventory
                int sx = 8, sz = 8;
                for (auto& [dx, dz] : spiralOffsets()) {
                    int x = 8 + dx * 16, z = 8 + dz * 16;
                    if (world.terrainHeight(x, z) > SEA_LEVEL + 1) { sx = x; sz = z; break; }
                }
                p.pos = {sx + 0.5, world.surfaceY(sx, sz) + 0.05, sz + 0.5};
                p.vel = {0, 0, 0};
                p.health = 20; p.hunger = 20; p.saturation = 5; p.air = 1;
                p.fallDistance = 0; p.landImpact = 0; p.lastY = p.pos.y;
                p.exhaustion = 0; p.hurtFlash = 0;
                std::printf("You died! Respawned at spawn.\n");
            }
        }

        // ---- block / mob interaction
        Vec3 fwd = p.forward();
        Vec3d eyeP = p.eyePos();
        RayHit ray = world.raycast(eyeP, fwd, 5.0f);
        double blockDist = 1e9;
        if (ray.hit) {
            double dx = ray.x + 0.5 - eyeP.x, dy = ray.y + 0.5 - eyeP.y, dz = ray.z + 0.5 - eyeP.z;
            blockDist = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        float mobDist = 0;
        int mobIdx = mobRaycast(mobs, eyeP, fwd, 3.6f, mobDist);
        bool mobTargeted = mobIdx >= 0 && mobDist < blockDist;
        breakStage = -1;
        if (active && !justCaptured) {
            if (in.mbDown[0] && swingT >= 1.f) swingT = 0.f; // swing the held item
            bool targetable = ray.hit && ray.id != B_BEDROCK;
            // ---- left click: attack a mob, else break a block
            if (mobTargeted) {
                mining = false; mineTime = 0;
                if (in.mbDown[0] && now >= nextAttack) {
                    nextAttack = now + 0.45;
                    Mob& mb = mobs[mobIdx];
                    mb.health -= attackDamage(p.held()); // swords/axes hit animals harder
                    mb.hurtFlash = 0.30f; mb.panic = 4.f;
                    double kx = mb.pos.x - p.pos.x, kz = mb.pos.z - p.pos.z;
                    double kl = std::sqrt(kx * kx + kz * kz);
                    if (kl < 1e-3) { kx = std::cos(p.yaw); kz = std::sin(p.yaw); kl = 1; }
                    mb.vel.x += (float)(kx / kl) * 5.f;
                    mb.vel.z += (float)(kz / kl) * 5.f;
                    mb.vel.y = 5.f;
                    p.exhaustion += 0.1f;
                    if (mb.health <= 0.f) {
                        if (!p.creative()) {
                            uint8_t meat = mb.type == MOB_COW ? I_BEEF : I_PORKCHOP;
                            int n = 1 + (int)(frand() * 1.99f);
                            for (int q = 0; q < n; q++)
                                spawnDrop(mb.pos.x, mb.pos.y + 0.4, mb.pos.z, meat, 1);
                        }
                        mb.dead = true;
                    }
                }
            } else if (p.creative()) {
                mining = false; mineTime = 0;
                if (in.mbDown[0] && targetable && (in.mbPressed[0] || now >= nextBreak)) {
                    world.setBlock(ray.x, ray.y, ray.z, B_AIR);
                    nextBreak = now + 0.20;
                }
            } else if (in.mbDown[0] && targetable && BLOCKS[ray.id].breakTime < 1e8f) {
                if (!mining || mineX != ray.x || mineY != ray.y || mineZ != ray.z) {
                    mining = true; mineX = ray.x; mineY = ray.y; mineZ = ray.z; mineTime = 0;
                }
                mineTime += dt;
                float bt = BLOCKS[ray.id].breakTime / mineMultiplier(p.held(), ray.id);
                if (bt <= 0.0001f || mineTime >= bt) {
                    uint8_t broken = world.getBlock(mineX, mineY, mineZ);
                    world.setBlock(mineX, mineY, mineZ, B_AIR);
                    p.exhaustion += 0.6f;
                    uint8_t drop = blockDrop(broken);
                    if (broken == B_LEAVES &&
                        hash3i(mineX, mineY, mineZ, (uint32_t)seed ^ 0xA9911u) % 100 < 6)
                        drop = I_APPLE;
                    if (drop != B_AIR) spawnDrop(mineX + 0.5, mineY + 0.5, mineZ + 0.5, drop, 1);
                    mining = false; mineTime = 0;
                } else {
                    int s = (int)(mineTime / bt * BREAK_STAGES);
                    breakStage = s < 0 ? 0 : (s > 9 ? 9 : s);
                }
            } else { mining = false; mineTime = 0; }

            // ---- right click: eat held food, else place a block
            uint8_t held = p.inv[p.slot].id;
            bool isFood = itemFoodPoints(held) > 0;
            if (in.mbPressed[1]) nextPlace = now;
            if (in.mbDown[1] && isFood && !p.creative() && p.hunger < 20.f && p.inv[p.slot].count > 0) {
                eatTime += dt;
                if (eatTime >= 1.2f) {
                    eatTime = 0;
                    int fp = itemFoodPoints(held);
                    p.hunger = std::min(20.f, p.hunger + fp);
                    p.saturation = std::min(p.hunger, p.saturation + fp * 0.6f);
                    if (--p.inv[p.slot].count == 0) p.inv[p.slot] = ItemStack{};
                }
            } else if (in.mbDown[1] && now >= nextPlace && ray.hit) {
                uint8_t id = held;
                bool have = itemPlaceable(id) && (p.creative() || p.inv[p.slot].count > 0);
                if (have) {
                    int tx, ty, tz;
                    if (BLOCKS[ray.id].replaceable) { tx = ray.x; ty = ray.y; tz = ray.z; }
                    else { tx = ray.x + ray.nx; ty = ray.y + ray.ny; tz = ray.z + ray.nz; }
                    uint8_t cur = world.getBlock(tx, ty, tz);
                    bool freeCell = cur == B_AIR || BLOCKS[cur].replaceable;
                    bool fits = !BLOCKS[id].solid || !blockIntersectsPlayer(p, tx, ty, tz);
                    bool supported = !BLOCKS[id].cross || blockSolid(world.getBlock(tx, ty - 1, tz));
                    if (freeCell && fits && supported && ty >= 0 && ty < CHUNK_Y) {
                        world.setBlock(tx, ty, tz, id);
                        if (!p.creative() && --p.inv[p.slot].count == 0) p.inv[p.slot] = ItemStack{};
                        nextPlace = now + 0.22;
                    }
                }
            }
            if (!in.mbDown[1]) eatTime = 0;

            // ---- middle click: pick block into hotbar (creative only)
            if (in.mbPressed[2] && ray.hit && p.creative()) p.inv[p.slot] = ItemStack{ray.id, 99};
        } else {
            mining = false; mineTime = 0; eatTime = 0;
        }
        justCaptured = false;

        updateDrops(dt);
        mobsUpdate(mobs, world, p.pos, dt);
        if (now >= nextMobSpawn) { mobsTrySpawn(mobs, world, p.pos); nextMobSpawn = now + 1.2; }
        world.update(p.pos.x, p.pos.z, renderDist);
        meshUpdate(world, p.pos.x, p.pos.z, renderDist, 10);

        // ---- render
        p.sprinting = p.sprinting && active;
        float fovTarget = 75.f + (p.sprinting ? 8.f : 0.f);
        fovCur += (fovTarget - fovCur) * std::min(1.f, 10.f * dt);

        DayState day = computeDay(dayTime);
        if (fullbright) { day.dayFactor = 1.f; day.nightFactor = 0.f; }
        Vec3d eye = p.eyePos();
        bool eyeWater = world.getBlock((int)std::floor(eye.x), (int)std::floor(eye.y),
                                       (int)std::floor(eye.z)) == B_WATER;

        if (swingT < 1.f) swingT += dt * 4.5f;
        renderScene(world, p, day, renderDist, fovCur, platWidth(), platHeight(),
                    ray, now, eyeWater, breakStage);
        renderMobs(mobs, world, p, day, fovCur, platWidth(), platHeight());
        renderDroppedItems(drops, world, p, day, fovCur, platWidth(), platHeight(), now);
        if (active && !craftOpen)
            renderHeldItem(p.held(), eatTime > 0.001f, eatTime, swingT < 1.f ? swingT : -1.f,
                           p.bobPhase, p.bobAmp, now, platWidth(), platHeight());
        renderUI(p, platWidth(), platHeight(), !active && !craftOpen, eyeWater);
        if (craftOpen)
            renderCraft(craftGrid, p.inv, cursor, in.mouseX, in.mouseY, platWidth(), platHeight());
        platSwap();

        // ---- housekeeping
        fpsAccum += dt; fpsFrames++;
        if (now >= nextTitle) {
            nextTitle = now + 0.5;
            if (fpsAccum > 0) fpsShown = (int)(fpsFrames / fpsAccum + 0.5);
            fpsAccum = 0; fpsFrames = 0;
            char title[256];
            const char* held = itemName(p.held());
            char vitals[48] = "";
            if (p.mode == MODE_SURVIVAL)
                std::snprintf(vitals, sizeof vitals, " | HP %.0f/20 Food %.0f/20",
                              p.health, p.hunger);
            std::snprintf(title, sizeof title,
                          "VoxelCraft | %s | %d fps | XYZ %.0f %.0f %.0f | %s%s%s | RD %d%s",
                          p.creative() ? "Creative" : "Survival", fpsShown,
                          p.pos.x, p.pos.y, p.pos.z, held, vitals,
                          p.flying ? " | flying" : "", renderDist,
                          platCaptured() ? "" : " | PAUSED - click to play, Esc quits");
            platSetTitle(title);
        }
        if (now >= nextSave) {
            nextSave = now + 60.0;
            saveAll();
        }
    }

    if (craftOpen) closeCraft(); // return any in-grid items before saving
    saveAll();
    std::printf("World saved to %s\n", SAVE_PATH);
    world.shutdown();
    platShutdown();
    return 0;
}

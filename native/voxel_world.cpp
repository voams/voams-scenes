#include "voams_world.h"
#include "voams_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

// ============================================================================
// Voxel World — Playable Chunk-Meshed 3D Sandbox using voams_world.h
// Controls:
//   WASD / Arrows : Move
//   Space         : Jump (real gravity + AABB voxel collision!)
//   Click + Drag  : Look around
//   F / E         : Break / Place voxel block
//   1 - 4         : Select block material (Grass, Stone, Sand, Glow Crystal)
//   0             : Respawn at center
// ============================================================================

namespace {

constexpr int WX = 40;
constexpr int WY = 20;
constexpr int WZ = 40;
constexpr int NUM_TYPES = 4; // 1=Grass, 2=Stone, 3=Sand, 4=Crystal

enum BlockType : uint8_t {
    BLOCK_AIR     = 0,
    BLOCK_GRASS   = 1,
    BLOCK_STONE   = 2,
    BLOCK_SAND    = 3,
    BLOCK_CRYSTAL = 4,
};

struct BlockMeta {
    const char* name;
    VoamsMaterial3D mat;
};

const BlockMeta BLOCK_PALETTE[NUM_TYPES] = {
    {"Grass",   {voams_rgba(0.24f, 0.62f, 0.30f, 1.0f), 0.02f, 0.86f, voams_rgba(0,0,0,0), false}},
    {"Stone",   {voams_rgba(0.46f, 0.49f, 0.54f, 1.0f), 0.06f, 0.78f, voams_rgba(0,0,0,0), false}},
    {"Sand",    {voams_rgba(0.82f, 0.74f, 0.52f, 1.0f), 0.00f, 0.92f, voams_rgba(0,0,0,0), false}},
    {"Crystal", {voams_rgba(0.24f, 0.82f, 1.00f, 1.0f), 0.25f, 0.16f, voams_rgba(0.18f, 0.75f, 1.0f, 1.15f), false}},
};

// 6 cube faces with outward normals and CCW winding
struct FaceDef {
    int dx, dy, dz;
    float nx, ny, nz;
    float v[4][3];
};

constexpr FaceDef FACES[6] = {
    { 1, 0, 0,  1, 0, 0, {{1,0,1},{1,0,0},{1,1,0},{1,1,1}}},
    {-1, 0, 0, -1, 0, 0, {{0,0,0},{0,0,1},{0,1,1},{0,1,0}}},
    { 0, 1, 0,  0, 1, 0, {{0,1,1},{1,1,1},{1,1,0},{0,1,0}}},
    { 0,-1, 0,  0,-1, 0, {{0,0,0},{1,0,0},{1,0,1},{0,0,1}}},
    { 0, 0, 1,  0, 0, 1, {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}},
    { 0, 0,-1,  0, 0,-1, {{1,0,0},{0,0,0},{0,1,0},{1,1,0}}},
};

struct VoxelState {
    std::array<uint8_t, WX * WY * WZ> grid{};
    std::array<uint32_t, NUM_TYPES> chunk_meshes{};
    bool mesh_dirty = true;
    const Voams3DAPI* r3d = nullptr;
    const VoamsAudioOutAPI* audio = nullptr;

    // Player physics powered by voams_world.h
    VoamsVec3 feet_pos{WX * 0.5f, 10.0f, WZ * 0.5f};
    VoamsRigidBody body{};
    float yaw = 0.65f;
    float pitch = -0.18f;
    int selected_block = BLOCK_CRYSTAL;
    VoamsGlobalState globals{};

    // Input state
    bool k_w = false, k_s = false, k_a = false, k_d = false;
    bool grab_requested = false;
    bool grab_applied = false;
    int blocks_placed = 0;
    int blocks_broken = 0;

    inline bool in_bounds(int x, int y, int z) const {
        return x >= 0 && x < WX && y >= 0 && y < WY && z >= 0 && z < WZ;
    }
    inline uint8_t get(int x, int y, int z) const {
        if (!in_bounds(x, y, z)) return BLOCK_AIR;
        return grid[y * (WX * WZ) + z * WX + x];
    }
    inline void set(int x, int y, int z, uint8_t v) {
        if (!in_bounds(x, y, z)) return;
        grid[y * (WX * WZ) + z * WX + x] = v;
        mesh_dirty = true;
    }
};

void generate_terrain(VoxelState* s) {
    s->grid.fill(BLOCK_AIR);
    for (int z = 0; z < WZ; ++z) {
        for (int x = 0; x < WX; ++x) {
            float fx = (x - WX * 0.5f) * 0.16f;
            float fz = (z - WZ * 0.5f) * 0.16f;
            float hills = 3.2f * std::sin(fx) * std::cos(fz)
                        + 1.6f * std::sin(fx * 2.1f + 0.7f)
                        + 1.2f * std::cos(fz * 1.9f - 0.5f);
            // Flatten small central spawn plaza
            float dist_c = std::hypot(x - WX * 0.5f, z - WZ * 0.5f);
            float flatten = std::clamp((dist_c - 3.0f) / 6.0f, 0.0f, 1.0f);
            int h = std::clamp(static_cast<int>(std::round(5.0f + hills * flatten)), 2, WY - 5);

            for (int y = 0; y <= h; ++y) {
                uint8_t b = BLOCK_STONE;
                if (y == h) b = (h <= 3) ? BLOCK_SAND : BLOCK_GRASS;
                else if (y >= h - 1) b = (h <= 4) ? BLOCK_SAND : BLOCK_GRASS;
                s->set(x, y, z, b);
            }
        }
    }

    // Place a couple of glowing crystal pillars as landmarks
    int cx = WX / 2, cz = WZ / 2;
    for (int dy = 0; dy < 3; ++dy) {
        s->set(cx + 5, 6 + dy, cz + 4, BLOCK_CRYSTAL);
        s->set(cx - 5, 6 + dy, cz + 5, BLOCK_CRYSTAL);
    }
    s->mesh_dirty = true;
}

void respawn_player(VoxelState* s) {
    int cx = WX / 2, cz = WZ / 2;
    int top_y = 6;
    for (int y = WY - 1; y >= 0; --y) {
        if (s->get(cx, y, cz) != BLOCK_AIR) { top_y = y + 1; break; }
    }
    s->feet_pos = {cx + 0.5f, static_cast<float>(top_y) + 0.2f, cz + 0.5f};
    s->body.vel = {0.0f, 0.0f, 0.0f};
    s->body.grounded = false;
    s->yaw = 0.65f;
    s->pitch = -0.18f;
}

void rebuild_chunk_meshes(VoxelState* s) {
    if (!s->r3d) return;
    for (int t = 0; t < NUM_TYPES; ++t) {
        if (s->chunk_meshes[t]) {
            s->r3d->destroy_mesh(s->r3d->userdata, s->chunk_meshes[t]);
            s->chunk_meshes[t] = 0;
        }
        std::vector<VoamsVertex3D> verts;
        std::vector<uint32_t> indices;
        verts.reserve(8192);
        indices.reserve(12288);

        uint8_t want = static_cast<uint8_t>(t + 1);
        for (int y = 0; y < WY; ++y) {
            for (int z = 0; z < WZ; ++z) {
                for (int x = 0; x < WX; ++x) {
                    if (s->get(x, y, z) != want) continue;
                    for (int f = 0; f < 6; ++f) {
                        const auto& fd = FACES[f];
                        // Hidden-face culling: skip faces touching another solid voxel!
                        if (s->get(x + fd.dx, y + fd.dy, z + fd.dz) != BLOCK_AIR) continue;
                        uint32_t base = static_cast<uint32_t>(verts.size());
                        for (int k = 0; k < 4; ++k) {
                            verts.push_back({
                                static_cast<float>(x) + fd.v[k][0],
                                static_cast<float>(y) + fd.v[k][1],
                                static_cast<float>(z) + fd.v[k][2],
                                fd.nx, fd.ny, fd.nz,
                                (k == 1 || k == 2) ? 1.0f : 0.0f,
                                (k >= 2) ? 1.0f : 0.0f
                            });
                        }
                        indices.push_back(base + 0);
                        indices.push_back(base + 1);
                        indices.push_back(base + 2);
                        indices.push_back(base + 0);
                        indices.push_back(base + 2);
                        indices.push_back(base + 3);
                    }
                }
            }
        }
        if (!indices.empty()) {
            s->chunk_meshes[t] = s->r3d->create_mesh(
                s->r3d->userdata,
                verts.data(), static_cast<int>(verts.size()),
                indices.data(), static_cast<int>(indices.size()));
        }
    }
    s->mesh_dirty = false;
}

bool raycast_voxel(const VoxelState* s, VoamsVec3 origin, VoamsVec3 dir,
                   int& hit_x, int& hit_y, int& hit_z,
                   int& prev_x, int& prev_y, int& prev_z) {
    constexpr float MAX_DIST = 7.5f;
    constexpr float STEP = 0.06f;
    prev_x = static_cast<int>(std::floor(origin.x));
    prev_y = static_cast<int>(std::floor(origin.y));
    prev_z = static_cast<int>(std::floor(origin.z));

    for (float d = 0.05f; d < MAX_DIST; d += STEP) {
        int ix = static_cast<int>(std::floor(origin.x + dir.x * d));
        int iy = static_cast<int>(std::floor(origin.y + dir.y * d));
        int iz = static_cast<int>(std::floor(origin.z + dir.z * d));
        if (s->get(ix, iy, iz) != BLOCK_AIR) {
            hit_x = ix; hit_y = iy; hit_z = iz;
            return true;
        }
        prev_x = ix; prev_y = iy; prev_z = iz;
    }
    return false;
}

void get_look_dir(const VoxelState* s, VoamsVec3& fwd, VoamsVec3& right) {
    float cy = std::cos(s->yaw), sy = std::sin(s->yaw);
    float cp = std::cos(s->pitch), sp = std::sin(s->pitch);
    fwd = {sy * cp, sp, cy * cp};
    right = {-cy, 0.0f, sy};
}

void try_modify_voxel(VoxelState* s, bool place) {
    VoamsVec3 eye = {s->feet_pos.x, s->feet_pos.y + 1.55f, s->feet_pos.z};
    VoamsVec3 fwd, right;
    get_look_dir(s, fwd, right);
    int hx, hy, hz, px, py, pz;
    if (!raycast_voxel(s, eye, fwd, hx, hy, hz, px, py, pz)) return;
    if (place) {
        if (!s->in_bounds(px, py, pz)) return;
        // Avoid placing block inside the player collider
        VoamsAABB player = VoamsAABB::from_center_half(
            {s->feet_pos.x, s->feet_pos.y + 0.85f, s->feet_pos.z},
            {0.32f, 0.85f, 0.32f});
        VoamsAABB block = {
            {static_cast<float>(px), static_cast<float>(py), static_cast<float>(pz)},
            {static_cast<float>(px + 1), static_cast<float>(py + 1), static_cast<float>(pz + 1)}
        };
        if (player.overlaps(block)) return;
        s->set(px, py, pz, static_cast<uint8_t>(s->selected_block));
        ++s->blocks_placed;
        s->globals.set_int("placed", s->blocks_placed);
        if (s->audio) s->audio->play_tone(s->audio->userdata, VOAMS_WAVE_TRIANGLE, 420.0f, 0.07f, 0.20f, 0.0f);
    } else {
        s->set(hx, hy, hz, BLOCK_AIR);
        ++s->blocks_broken;
        s->globals.set_int("broken", s->blocks_broken);
        if (s->audio) s->audio->play_tone(s->audio->userdata, VOAMS_WAVE_NOISE, 180.0f, 0.06f, 0.16f, 0.0f);
    }
}

void* vw_create() {
    auto* s = new VoxelState();
    generate_terrain(s);
    respawn_player(s);
    return s;
}

void vw_destroy(void* state) {
    auto* s = static_cast<VoxelState*>(state);
    if (s && s->r3d) {
        for (uint32_t m : s->chunk_meshes) {
            if (m) s->r3d->destroy_mesh(s->r3d->userdata, m);
        }
    }
    delete s;
}

void vw_command(void* state, const char* cmd, const char* /*arg*/) {
    auto* s = static_cast<VoxelState*>(state);
    if (!s || !cmd) return;
    std::string c(cmd);
    if (c == "reset") {
        generate_terrain(s);
        respawn_player(s);
    } else if (c == "mode") {
        s->selected_block = (s->selected_block % NUM_TYPES) + 1;
    }
}

bool vw_on_key(void* state, int keycode, bool pressed, bool repeat, uint32_t /*mods*/) {
    auto* s = static_cast<VoxelState*>(state);
    if (!s) return false;
    if (keycode == 'w' || keycode == 0x40000052) { s->k_w = pressed; return true; }
    if (keycode == 's' || keycode == 0x40000051) { s->k_s = pressed; return true; }
    if (keycode == 'a' || keycode == 0x40000050) { s->k_a = pressed; return true; }
    if (keycode == 'd' || keycode == 0x4000004F) { s->k_d = pressed; return true; }
    if (keycode == ' ') {
        if (pressed && !repeat && s->body.try_jump(8.6f) && s->audio) {
            s->audio->play_tone(s->audio->userdata, VOAMS_WAVE_SINE, 260.0f, 0.09f, 0.16f, 0.0f);
        }
        return true;
    }
    if (!pressed || repeat) return false;
    if (keycode == 'f') { try_modify_voxel(s, false); return true; }
    if (keycode == 'e') { try_modify_voxel(s, true); return true; }
    if (keycode == '0') { respawn_player(s); return true; }
    if (keycode >= '1' && keycode <= '4') {
        s->selected_block = keycode - '0';
        return true;
    }
    return false;
}

bool vw_on_mouse(void* state, int button, bool pressed, float /*x*/, float /*y*/, float /*wheel_y*/) {
    auto* s = static_cast<VoxelState*>(state);
    if (!s || !pressed) return false;
    if (button == 1) {
        // Left-click locks & hides the cursor for true first-person camera look!
        s->grab_requested = true;
        return true;
    }
    if (button == 3) {
        // Right-click releases the cursor cleanly
        s->grab_requested = false;
        return true;
    }
    return false;
}

void vw_render(void* state, const VoamsContext* ctx) {
    auto* s = static_cast<VoxelState*>(state);
    if (!s || !ctx || !ctx->r3d || !ctx->canvas) return;
    s->r3d = ctx->r3d;
    s->audio = ctx->audio_out;

    if (s->mesh_dirty) {
        rebuild_chunk_meshes(s);
    }

    // First-person mouse grab & free look (hides cursor like any 3D walkthrough/app!)
    if (ctx->set_mouse_grab && s->grab_requested != s->grab_applied) {
        ctx->set_mouse_grab(ctx->engine_ud, s->grab_requested);
        s->grab_applied = s->grab_requested;
    } else if (!ctx->mouse_grabbed && s->grab_applied) {
        // Released externally (e.g. Esc / Tab)
        s->grab_requested = false;
        s->grab_applied = false;
    }
    if (ctx->mouse_grabbed) {
        // First-person camera: fwd=(sin,0,cos), right=(-cos,0,sin), d(fwd)/dyaw = -right -> subtract dx!
        s->yaw -= ctx->mouse_dx * 0.0032f;
        s->pitch = std::clamp(s->pitch - ctx->mouse_dy * 0.0032f, -1.45f, 1.45f);
    }

    // Physics step via VoamsRigidBody (gravity + axis-separated AABB voxel collision)
    float dt = std::clamp(ctx->dt, 0.0001f, 0.05f);
    if (!ctx->paused) {
        float sy = std::sin(s->yaw), cy = std::cos(s->yaw);
        float fx = sy, fz = cy;
        float rx = -cy, rz = sy;
        float mx = 0.0f, mz = 0.0f;
        if (s->k_w) { mx += fx; mz += fz; }
        if (s->k_s) { mx -= fx; mz -= fz; }
        if (s->k_d) { mx += rx; mz += rz; }
        if (s->k_a) { mx -= rx; mz -= rz; }
        float len = std::hypot(mx, mz);
        constexpr float SPEED = 6.2f;
        if (len > 1e-4f) {
            s->body.vel.x = (mx / len) * SPEED;
            s->body.vel.z = (mz / len) * SPEED;
        } else {
            s->body.vel.x *= std::exp(-dt * 14.0f);
            s->body.vel.z *= std::exp(-dt * 14.0f);
        }
        s->body.apply_gravity(dt);
        s->body.move_and_collide_grid(
            s->feet_pos, {0.32f, 0.0f, 0.32f}, 1.72f, dt,
            [&](int x, int y, int z) { return s->get(x, y, z) != BLOCK_AIR; });

        if (s->feet_pos.y < -12.0f) respawn_player(s);
    }

    VoamsVec3 eye = {s->feet_pos.x, s->feet_pos.y + 1.55f, s->feet_pos.z};
    VoamsVec3 fwd, right;
    get_look_dir(s, fwd, right);
    VoamsVec3 target = {eye.x + fwd.x, eye.y + fwd.y, eye.z + fwd.z};

    auto* g = ctx->r3d;
    g->begin_3d(g->userdata, ctx->width, ctx->height, true);
    g->set_sky(g->userdata,
               voams_rgba(0.08f, 0.16f, 0.34f, 1.0f),
               voams_rgba(0.32f, 0.46f, 0.64f, 1.0f),
               voams_rgba(0.06f, 0.08f, 0.11f, 1.0f),
               !ctx->transparent);
    g->set_camera(g->userdata, eye, target, {0.0f, 1.0f, 0.0f}, 68.0f, 0.1f, 120.0f);

    VoamsLight3D lights[2] = {
        {{0.65f, 0.90f, 0.42f}, voams_rgba(1.0f, 0.96f, 0.88f, 2.2f), true},
        {{-0.55f, 0.40f, -0.60f}, voams_rgba(0.45f, 0.65f, 0.95f, 0.9f), true},
    };
    g->set_lights(g->userdata, lights, 2);

    for (int t = 0; t < NUM_TYPES; ++t) {
        if (!s->chunk_meshes[t]) continue;
        g->draw_mesh(g->userdata, s->chunk_meshes[t],
                     {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f},
                     BLOCK_PALETTE[t].mat);
    }
    g->end_3d(g->userdata);

    // Subtle crosshair & compact bottom bar
    const auto* c = ctx->canvas;
    float cx = ctx->width * 0.5f, cy = ctx->height * 0.5f;
    c->draw_line(cx - 7.0f, cy, cx + 7.0f, cy, 1.5f, voams_rgba(1.0f, 1.0f, 1.0f, 0.72f));
    c->draw_line(cx, cy - 7.0f, cx, cy + 7.0f, 1.5f, voams_rgba(1.0f, 1.0f, 1.0f, 0.72f));

    char buf[128];
    const char* look_hint = ctx->mouse_grabbed ? "Esc: Unlock Mouse" : "Click: Lock Mouse";
    std::snprintf(buf, sizeof(buf), "[%d] %s  |  %s  |  WASD Move  Space Jump  F Break  E Place  0 Respawn",
                  s->selected_block, BLOCK_PALETTE[s->selected_block - 1].name, look_hint);
    float tw = static_cast<float>(std::strlen(buf)) * 8.0f * 1.05f;
    float bx = (ctx->width - tw) * 0.5f - 10.0f;
    float by = static_cast<float>(ctx->height) - 34.0f;
    c->rect(bx, by, tw + 20.0f, 22.0f, voams_rgba(0.03f, 0.04f, 0.07f, 0.72f));
    c->draw_text(bx + 10.0f, by + 7.0f, 1.05f, voams_rgba(0.88f, 0.94f, 1.0f, 0.92f), buf);
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "Voxel World (3D Sandbox)",
    "Walkable chunk-meshed 3D voxel world with gravity, AABB collision, jumping & block place/break (voams_world.h demo)",
    false,
    false,
    false,
    false,
    vw_create,
    vw_destroy,
    vw_render,
    vw_command,
    vw_on_key,
    vw_on_mouse,
    "Grass | Stone | Sand | Crystal"
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

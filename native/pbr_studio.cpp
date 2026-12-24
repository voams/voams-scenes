#include "voams_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

constexpr float TAU_F = 6.28318530718f;

void parse_hex_rgb(const std::string& raw, float out[3]) {
    std::string h = raw;
    if (!h.empty() && h[0] == '#') h = h.substr(1);
    if (h.size() != 6) return;
    char* end = nullptr;
    unsigned long v = std::strtoul(h.c_str(), &end, 16);
    if (!end || *end != '\0') return;
    out[0] = static_cast<float>((v >> 16) & 0xFF) / 255.0f;
    out[1] = static_cast<float>((v >> 8) & 0xFF) / 255.0f;
    out[2] = static_cast<float>(v & 0xFF) / 255.0f;
}

struct PbrStudioState {
    const Voams3DAPI* api = nullptr;
    bool initialized = false;

    uint32_t m_knot = 0;
    uint32_t m_gem = 0;
    uint32_t m_torus = 0;
    uint32_t m_sphere = 0;
    uint32_t m_cube = 0;
    uint32_t m_plane = 0;
    uint32_t m_custom_obj = 0;

    int mesh_mode = 0; // 0=Knot, 1=Gem, 2=Torus, 3=PBR Row, 4=Custom OBJ
    float metallic = 0.88f;
    float roughness = 0.16f;
    float albedo[3] = {0.878f, 0.663f, 0.345f};       // Brushed gold (#e0a958)
    float accent_light[3] = {0.231f, 0.510f, 0.965f}; // Cobalt blue (#3b82f6)
    bool wireframe = false;
    bool show_stage = true;

    std::string pending_obj_path;
    bool obj_dirty = false;

    ~PbrStudioState() {
        if (api) {
            void* ud = api->userdata;
            if (m_knot)       api->destroy_mesh(ud, m_knot);
            if (m_gem)        api->destroy_mesh(ud, m_gem);
            if (m_torus)      api->destroy_mesh(ud, m_torus);
            if (m_sphere)     api->destroy_mesh(ud, m_sphere);
            if (m_cube)       api->destroy_mesh(ud, m_cube);
            if (m_plane)      api->destroy_mesh(ud, m_plane);
            if (m_custom_obj) api->destroy_mesh(ud, m_custom_obj);
        }
    }

    bool ensure_init(const Voams3DAPI* r3d) {
        if (initialized) return true;
        if (!r3d) return false;
        api = r3d;
        void* ud = api->userdata;

        m_knot   = api->create_primitive(ud, VOAMS_PRIM_TORUS_KNOT, 180, 32);
        m_gem    = api->create_primitive(ud, VOAMS_PRIM_GEM, 0, 0);
        m_torus  = api->create_primitive(ud, VOAMS_PRIM_TORUS, 72, 32);
        m_sphere = api->create_primitive(ud, VOAMS_PRIM_SPHERE, 48, 32);
        m_cube   = api->create_primitive(ud, VOAMS_PRIM_CUBE, 0, 0);
        m_plane  = api->create_primitive(ud, VOAMS_PRIM_PLANE, 4, 4);
        initialized = true;
        return true;
    }
};

void* pbr_create() {
    return new PbrStudioState();
}

void pbr_destroy(void* ptr) {
    delete static_cast<PbrStudioState*>(ptr);
}

void pbr_command(void* ptr, const char* cmd, const char* arg) {
    auto* st = static_cast<PbrStudioState*>(ptr);
    std::string c = cmd ? cmd : "";
    std::string a = arg ? arg : "";

    if (c == "mode") {
        int max_m = st->m_custom_obj ? 5 : 4;
        st->mesh_mode = (st->mesh_mode + 1) % max_m;
    } else if (c == "reset" || c == "action") {
        st->wireframe = !st->wireframe;
    } else if (c == "set") {
        size_t eq = a.find('=');
        if (eq == std::string::npos) return;
        std::string k = a.substr(0, eq);
        std::string v = a.substr(eq + 1);
        auto is_true = [](const std::string& s) {
            return s == "true" || s == "1" || s == "yes" || s == "on";
        };
        if (k == "obj_file") {
            st->pending_obj_path = v;
            st->obj_dirty = true;
            if (!v.empty()) st->mesh_mode = 4;
        } else if (k == "mesh") {
            if (v == "Torus Knot" || v == "0") st->mesh_mode = 0;
            else if (v == "Faceted Gem" || v == "1") st->mesh_mode = 1;
            else if (v == "Torus" || v == "2") st->mesh_mode = 2;
            else if (v == "PBR Material Row" || v == "3") st->mesh_mode = 3;
            else if (v == "Custom .OBJ" || v == "4") st->mesh_mode = 4;
        } else if (k == "metallic") {
            st->metallic = std::clamp(std::strtof(v.c_str(), nullptr), 0.0f, 1.0f);
        } else if (k == "roughness") {
            st->roughness = std::clamp(std::strtof(v.c_str(), nullptr), 0.04f, 1.0f);
        } else if (k == "albedo") {
            parse_hex_rgb(v, st->albedo);
        } else if (k == "accent_light") {
            parse_hex_rgb(v, st->accent_light);
        } else if (k == "wireframe") {
            st->wireframe = is_true(v);
        } else if (k == "show_stage") {
            st->show_stage = is_true(v);
        }
    }
}

void pbr_render(void* ptr, const VoamsContext* ctx) {
    auto* st = static_cast<PbrStudioState*>(ptr);
    const Voams3DAPI* g = ctx->r3d;
    if (!st->ensure_init(g)) return;

    void* ud = g->userdata;

    // Hot-load any newly selected .obj model on the GL thread
    if (st->obj_dirty) {
        st->obj_dirty = false;
        if (st->m_custom_obj) {
            g->destroy_mesh(ud, st->m_custom_obj);
            st->m_custom_obj = 0;
        }
        if (!st->pending_obj_path.empty()) {
            st->m_custom_obj = g->load_obj(ud, st->pending_obj_path.c_str());
        }
    }

    const bool transp = ctx->transparent || ctx->is_overlay;
    g->begin_3d(ud, ctx->width, ctx->height, true);

    // Standard 3D spherical orbit camera (drag right -> front of object turns right, drag down -> looks from above)
    float yaw = ctx->orbit_yaw + ctx->orbit_auto_time * 0.36f;
    float pitch = std::clamp(0.28f + ctx->orbit_pitch, -1.25f, 1.25f);
    float dist = 4.2f / std::clamp(ctx->zoom, 0.30f, 3.5f);
    VoamsVec3 eye = voams_vec3(
        -std::sin(yaw) * std::cos(pitch) * dist,
        std::sin(pitch) * dist + 0.15f,
        std::cos(yaw) * std::cos(pitch) * dist
    );
    g->set_camera(ud, eye, voams_vec3(0.0f, 0.0f, 0.0f), voams_vec3(0.0f, 1.0f, 0.0f), 45.0f, 0.1f, 60.0f);

    // Deep linear studio sky & IBL reflections (skybox hidden automatically in transparent/OBS mode!)
    g->set_sky(ud,
               voams_rgba(0.008f, 0.012f, 0.028f, 1.0f),
               voams_rgba(0.022f, 0.028f, 0.052f, 1.0f),
               voams_rgba(0.005f, 0.006f, 0.010f, 1.0f),
               !transp);

    // 3 real-time dynamic lights: studio key sun + 2 orbiting audio-reactive point lights
    float lt = ctx->time * 0.75f;
    float beat_boost = 1.0f + ctx->beat * 0.85f + ctx->bass * 0.45f;
    VoamsVec3 p1 = voams_vec3(std::cos(lt) * 2.65f, 0.75f + 0.35f * std::sin(lt * 1.4f), std::sin(lt) * 2.65f);
    VoamsVec3 p2 = voams_vec3(std::cos(lt + TAU_F * 0.5f) * 2.45f, 0.55f + 0.40f * std::cos(lt * 1.1f), std::sin(lt + TAU_F * 0.5f) * 2.45f);

    VoamsLight3D lights[3] = {
        {voams_vec3(0.55f, 0.85f, 0.65f), voams_rgba(1.00f, 0.96f, 0.90f, 3.6f * ctx->intensity), true},
        {p1, voams_rgba(st->accent_light[0], st->accent_light[1], st->accent_light[2], 9.5f * beat_boost * ctx->intensity), false},
        {p2, voams_rgba(0.96f, 0.30f, 0.56f, 8.0f * beat_boost * ctx->intensity), false},
    };
    g->set_lights(ud, lights, 3);

    // Studio floor & subtle ring pedestal (hidden in transparent OBS mode!)
    if (st->show_stage && !transp) {
        VoamsMaterial3D floor_mat{
            voams_rgba(0.11f, 0.12f, 0.15f, 1.0f),
            0.22f, 0.36f,
            voams_rgba(0, 0, 0, 0),
            false
        };
        g->draw_mesh(ud, st->m_plane, voams_vec3(0.0f, -1.22f, 0.0f), voams_vec3(0, 0, 0), voams_vec3(28.0f, 1.0f, 28.0f), floor_mat);

        VoamsMaterial3D ped_mat{
            voams_rgba(0.14f, 0.155f, 0.19f, 1.0f),
            0.75f, 0.24f,
            voams_rgba(0, 0, 0, 0),
            st->wireframe
        };
        g->draw_mesh(ud, st->m_torus, voams_vec3(0.0f, -1.16f, 0.0f), voams_vec3(0, 0, 0), voams_vec3(1.55f, 0.18f, 1.55f), ped_mat);
    }

    // Centerpiece PBR Hero Material
    VoamsMaterial3D hero_mat{
        voams_rgba(st->albedo[0], st->albedo[1], st->albedo[2], 1.0f),
        st->metallic,
        st->roughness,
        voams_rgba(st->accent_light[0], st->accent_light[1], st->accent_light[2], 0.05f + 0.12f * ctx->beat),
        st->wireframe
    };

    float bob = std::sin(ctx->time * 1.4f) * 0.08f;
    float spin = ctx->time * 0.45f;
    float pulse = 1.0f + 0.04f * ctx->beat;

    if (st->mesh_mode == 3) {
        // PBR Material Calibration Row: 5 spheres spanning Roughness 0.06 -> 0.90!
        for (int i = 0; i < 5; ++i) {
            float f = static_cast<float>(i) / 4.0f;
            float x = (f - 0.5f) * 3.6f;
            VoamsMaterial3D m = hero_mat;
            m.roughness = 0.06f + f * 0.84f;
            g->draw_mesh(ud, st->m_sphere, voams_vec3(x, bob * std::cos(f * 3.14f), 0.0f),
                         voams_vec3(0, spin, 0), voams_vec3(0.38f, 0.38f, 0.38f), m);
        }
    } else {
        uint32_t mesh = st->m_knot;
        VoamsVec3 sc = voams_vec3(1.15f * pulse, 1.15f * pulse, 1.15f * pulse);
        if (st->mesh_mode == 1) {
            mesh = st->m_gem;
            sc = voams_vec3(1.05f * pulse, 1.05f * pulse, 1.05f * pulse);
        } else if (st->mesh_mode == 2) {
            mesh = st->m_torus;
            sc = voams_vec3(1.18f * pulse, 1.18f * pulse, 1.18f * pulse);
        } else if (st->mesh_mode == 4 && st->m_custom_obj) {
            mesh = st->m_custom_obj;
            sc = voams_vec3(1.10f * pulse, 1.10f * pulse, 1.10f * pulse);
        }
        g->draw_mesh(ud, mesh, voams_vec3(0.0f, 0.05f + bob, 0.0f),
                     voams_vec3(0.0f, 0.0f, 0.0f), sc, hero_mat);
    }

    // Physical glowing 3D light orbs orbiting in world space!
    VoamsMaterial3D orb1{
        voams_rgba(st->accent_light[0], st->accent_light[1], st->accent_light[2], 1.0f),
        0.1f, 0.2f,
        voams_rgba(st->accent_light[0], st->accent_light[1], st->accent_light[2], 2.8f * beat_boost),
        false
    };
    VoamsMaterial3D orb2{
        voams_rgba(0.96f, 0.30f, 0.56f, 1.0f),
        0.1f, 0.2f,
        voams_rgba(0.96f, 0.30f, 0.56f, 2.5f * beat_boost),
        false
    };
    g->draw_mesh(ud, st->m_sphere, p1, voams_vec3(0, 0, 0), voams_vec3(0.095f, 0.095f, 0.095f), orb1);
    g->draw_mesh(ud, st->m_sphere, p2, voams_vec3(0, 0, 0), voams_vec3(0.085f, 0.085f, 0.085f), orb2);

    // Subtle orbiting brushed-chrome satellite cubes
    VoamsMaterial3D chrome{
        voams_rgba(0.90f, 0.92f, 0.96f, 1.0f),
        0.96f, 0.09f,
        voams_rgba(0, 0, 0, 0),
        st->wireframe
    };
    for (int k = 0; k < 3; ++k) {
        float ka = -ctx->time * 0.55f + k * (TAU_F / 3.0f);
        VoamsVec3 sp = voams_vec3(std::cos(ka) * 1.95f, -0.35f + 0.28f * std::sin(ka * 2.0f), std::sin(ka) * 1.95f);
        g->draw_mesh(ud, st->m_cube, sp, voams_vec3(ka, ka * 1.3f, 0.0f), voams_vec3(0.11f, 0.11f, 0.11f), chrome);
    }

    g->end_3d(ud);
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "3D PBR Studio & .OBJ Viewer",
    "Hardware 3D Cook-Torrance PBR renderer with dynamic lights, studio IBL & Wavefront .obj model loader (drag orbit, scroll zoom, M mesh, Enter wireframe)",
    false, // prefers_transparent
    true,  // supports_zoom
    true,  // supports_orbit
    true,  // needs_audio
    pbr_create,
    pbr_destroy,
    pbr_render,
    pbr_command,
    nullptr,
    nullptr,
    "Torus Knot | Faceted Gem | Smooth Sphere | Torus | Custom .OBJ"
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

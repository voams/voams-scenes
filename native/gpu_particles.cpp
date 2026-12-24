#include "voams_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int MAX_PARTICLES = 500000;
constexpr int DEFAULT_PARTICLES = 200000;

struct GpuParticle {
    float px, py, pz, life;
    float vx, vy, vz, heat;
};

constexpr const char* COMPUTE_SRC = R"GLSL(
#version 430 core
layout(local_size_x = 256, local_size_y = 1, local_size_z = 1) in;

struct Particle {
    vec4 pos; // xyz = position, w = seed/phase
    vec4 vel; // xyz = velocity, w = normalized speed/heat
};

layout(std430, binding = 0) buffer ParticleBuf {
    Particle particles[];
};

uniform int   uCount;
uniform int   uMode;
uniform float uDt;
uniform float uTime;
uniform float uTurbulence;
uniform float uGravity;
uniform float uBass;
uniform float uMid;
uniform float uTreble;
uniform float uBeat;
uniform int   uReset;

vec3 hash31(float p) {
    vec3 p3 = fract(vec3(p) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xxy + p3.yzz) * p3.zyx);
}

// Fast analytic 3D divergence-free curl field (smooth swirling liquid filaments!)
vec3 curlField(vec3 p, float t) {
    vec3 q = p * 0.95;
    float a = t * 0.55;
    vec3 s1 = sin(q.yzx * 1.45 + vec3(a, -a * 0.8, a * 0.6));
    vec3 c1 = cos(q.zxy * 1.45 - vec3(a * 0.7, a, -a * 0.9));
    vec3 s2 = sin(q.zxy * 2.85 + vec3(-a * 1.1, a * 0.9, a * 1.3));
    vec3 c2 = cos(q.yzx * 2.85 + vec3(a * 0.5, -a * 1.2, a * 0.7));
    return (s1 * c1) * 1.35 + (s2 * c2) * 0.55;
}

void respawnParticle(uint id, inout Particle pt) {
    vec3 rnd = hash31(float(id) * 0.00173 + fract(uTime * 0.13) * 17.0);
    float theta = rnd.x * 6.2831853;
    float phi = acos(2.0 * rnd.y - 1.0);
    if (uMode == 1) {
        // Spiral galaxy disk initialization
        float r = 0.25 + pow(rnd.z, 0.65) * 2.65;
        float arm = floor(rnd.x * 3.0) * 2.094395 + r * 1.65 + (rnd.y - 0.5) * 0.55;
        pt.pos.xyz = vec3(cos(arm) * r, (rnd.y - 0.5) * 0.22 * exp(-r * 0.4), sin(arm) * r);
        float v_orb = sqrt(max(0.25, uGravity * 2.2) / (r + 0.25));
        pt.vel.xyz = vec3(-sin(arm), 0.0, cos(arm)) * v_orb;
    } else if (uMode == 2) {
        // Strange attractor seed cloud
        pt.pos.xyz = (rnd - 0.5) * 2.2;
        pt.vel.xyz = vec3(0.0);
    } else {
        float r = 0.35 + pow(rnd.z, 0.5) * 2.15;
        pt.pos.xyz = vec3(sin(phi) * cos(theta), cos(phi), sin(phi) * sin(theta)) * r;
        pt.vel.xyz = vec3(0.0);
    }
    pt.pos.w = fract(rnd.x + rnd.y * 0.37);
    pt.vel.w = 0.2;
}

void main() {
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint(uCount)) return;

    Particle pt = particles[id];
    if (uReset != 0) {
        respawnParticle(id, pt);
        particles[id] = pt;
        return;
    }

    float dt = clamp(uDt, 0.0001, 0.025);
    vec3 p = pt.pos.xyz;
    vec3 v = pt.vel.xyz;
    float r = length(p);

    if (uMode == 0) {
        // Mode 0: 3D Curl-Noise Liquid Swarm
        vec3 curl = curlField(p * (0.75 + 0.15 * uMid), uTime);
        vec3 acc = curl * (2.6 * uTurbulence * (1.0 + 0.65 * uBass));
        // Gentle orbital swirl + central restoring gravity
        acc += vec3(-p.z, 0.0, p.x) * (0.45 * uGravity / (r + 0.45));
        acc -= p * (0.55 * uGravity * max(0.0, r - 0.45));
        // Audio beat outward ripple
        if (uBeat > 0.05) {
            acc += normalize(p + vec3(1e-4)) * (uBeat * 2.8 * exp(-abs(r - 1.35) * 1.4));
        }
        v = (v + acc * dt) * exp(-dt * 1.45);
        p += v * dt;
        if (length(p) > 4.2) respawnParticle(id, pt);
        else { pt.pos.xyz = p; pt.vel.xyz = v; }
    } else if (uMode == 1) {
        // Mode 1: Gravitational Spiral Galaxy / N-Body Vortex
        float invR = 1.0 / max(0.24, r);
        vec3 dir = -p * invR;
        vec3 grav = dir * (uGravity * 2.8 * invR * invR);
        // Subtle spiral-arm turbulence + disk flattening
        vec3 swirl = curlField(p * 0.8, uTime * 0.4) * (0.55 * uTurbulence);
        grav.y -= p.y * 1.85;
        vec3 tang = normalize(vec3(-p.z, 0.0, p.x) + vec3(1e-4));
        float targetOrb = sqrt(max(0.2, uGravity * 2.6) * invR);
        v += (grav + swirl + tang * (targetOrb - dot(v, tang)) * 0.65) * dt;
        v += normalize(p + vec3(1e-4)) * (uBeat * 1.4 * dt);
        v *= exp(-dt * 0.18);
        p += v * dt;
        if (r > 4.6 || r < 0.08) respawnParticle(id, pt);
        else { pt.pos.xyz = p; pt.vel.xyz = v; }
    } else if (uMode == 2) {
        // Mode 2: 3D Aizawa Chaotic Strange Attractor Cloud
        float a = 0.95;
        float b = 0.70;
        float c = 0.60;
        float d = 3.50 + uBass * 0.45;
        float e = 0.25;
        float f = 0.10;
        vec3 q = p * 0.68;
        vec3 dq = vec3(
            (q.z - b) * q.x - d * q.y,
            d * q.x + (q.z - b) * q.y,
            c + a * q.z - (q.z * q.z * q.z) / 3.0 - (q.x * q.x + q.y * q.y) * (1.0 + e * q.z) + f * q.z * q.x * q.x * q.x
        );
        float stepDt = dt * (0.75 + 0.35 * uTurbulence);
        q += dq * stepDt;
        v = dq * 1.4;
        p = q / 0.68;
        if (length(p) > 4.5 || isnan(p.x)) respawnParticle(id, pt);
        else { pt.pos.xyz = p; pt.vel.xyz = v; }
    } else {
        // Mode 3: 3D Audio Cymatics / Harmonic Sphere
        float theta = atan(p.z, p.x);
        float phi = acos(clamp(p.y / max(0.001, r), -1.0, 1.0));
        float wave = sin(phi * 6.0 + uTime * 2.2) * cos(theta * 5.0 - uTime * 1.5);
        float wave2 = cos(phi * 9.0 - uTime * 1.7) * sin(theta * 7.0 + uTime * 1.9);
        float targetR = 1.65 + (0.38 + 0.35 * uBass) * wave + (0.22 + 0.30 * uTreble) * wave2;
        vec3 radial = normalize(p + vec3(1e-4));
        vec3 curl = curlField(p * 1.1, uTime) * (1.25 * uTurbulence);
        vec3 acc = radial * ((targetR - r) * (6.5 * max(0.3, uGravity))) + curl;
        v = (v + acc * dt) * exp(-dt * 2.8);
        p += v * dt;
        pt.pos.xyz = p;
        pt.vel.xyz = v;
    }

    pt.vel.w = clamp(length(pt.vel.xyz) * 0.42, 0.0, 1.0);
    particles[id] = pt;
}
)GLSL";

constexpr const char* RENDER_VS = R"GLSL(
#version 430 core

struct Particle {
    vec4 pos;
    vec4 vel;
};

layout(std430, binding = 0) readonly buffer ParticleBuf {
    Particle particles[];
};

uniform vec2  uResolution;
uniform vec4  uOrbit;      // yaw, pitch, autoTime, zoom
uniform float uPointSize;
uniform vec3  uColorA;
uniform vec3  uColorB;
uniform float uIntensity;
uniform float uBeat;

out vec3  vColor;
out float vAlpha;

mat2 rot2(float a) {
    float c = cos(a), s = sin(a);
    return mat2(c, -s, s, c);
}

void main() {
    Particle pt = particles[gl_VertexID];
    vec3 p = pt.pos.xyz;

    float yaw = uOrbit.x + uOrbit.z * 0.24;
    float pitch = clamp(uOrbit.y + 0.22, -1.35, 1.35);
    p.xz *= rot2(-yaw);
    p.yz *= rot2(pitch);

    float camDist = 5.6 / clamp(uOrbit.w, 0.30, 3.8);
    float z = camDist - p.z;
    if (z < 0.25) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        gl_PointSize = 0.0;
        vColor = vec3(0.0);
        vAlpha = 0.0;
        return;
    }

    float fov = 1.65;
    float aspect = uResolution.x / max(1.0, uResolution.y);
    vec2 ndc = vec2((p.x * fov) / (z * aspect), (p.y * fov) / z);
    gl_Position = vec4(ndc, 0.0, 1.0);

    float depthScale = clamp(4.6 / z, 0.35, 2.4);
    gl_PointSize = clamp(uPointSize * depthScale * (1.0 + 0.20 * uBeat), 1.0, 14.0);

    float heat = clamp(pt.vel.w, 0.0, 1.0);
    vec3 baseCol = mix(uColorA, uColorB, smoothstep(0.05, 0.78, heat));
    baseCol = mix(baseCol, vec3(1.0, 0.96, 0.88), pow(heat, 2.2) * 0.72);

    vColor = baseCol * uIntensity * (1.15 + 0.65 * depthScale);
    vAlpha = clamp(0.26 + 0.44 * heat, 0.20, 0.78) * clamp(depthScale * 0.85, 0.35, 1.0);
}
)GLSL";

constexpr const char* RENDER_FS = R"GLSL(
#version 430 core
in vec3  vColor;
in float vAlpha;
out vec4 fragColor;

void main() {
    vec2 p = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(p, p);
    if (r2 > 1.0) discard;
    float glow = exp(-r2 * 4.5);
    fragColor = vec4(vColor * glow, vAlpha * glow);
}
)GLSL";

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

struct GpuParticlesState {
    const VoamsComputeAPI* api = nullptr;
    uint32_t cs_prog = 0;
    uint32_t gfx_prog = 0;
    uint32_t ssbo = 0;
    bool initialized = false;
    bool init_failed = false;
    std::string err_msg;

    int mode = 0;
    int particle_count = DEFAULT_PARTICLES;
    float turbulence = 1.0f;
    float gravity = 1.25f;
    float point_size = 2.4f;
    float color_a[3] = {0.231f, 0.510f, 0.965f}; // #3b82f6
    float color_b[3] = {0.957f, 0.247f, 0.369f}; // #f43f5e
    bool need_reset = true;

    ~GpuParticlesState() {
        if (api) {
            if (ssbo) api->destroy_ssbo(api->userdata, ssbo);
            if (cs_prog) api->destroy_program(api->userdata, cs_prog);
            if (gfx_prog) api->destroy_program(api->userdata, gfx_prog);
        }
    }

    bool ensure_init(const VoamsComputeAPI* comp) {
        if (initialized) return true;
        if (init_failed || !comp) return false;
        api = comp;

        if (!api->available(api->userdata)) {
            init_failed = true;
            err_msg = "OpenGL 4.3 Compute Shaders unavailable on this GPU";
            return false;
        }

        char err[512] = {0};
        cs_prog = api->create_compute(api->userdata, COMPUTE_SRC, err, sizeof(err));
        if (!cs_prog) {
            init_failed = true;
            err_msg = std::string("Compute shader error: ") + err;
            return false;
        }
        gfx_prog = api->create_graphics(api->userdata, RENDER_VS, RENDER_FS, err, sizeof(err));
        if (!gfx_prog) {
            init_failed = true;
            err_msg = std::string("Render shader error: ") + err;
            return false;
        }

        // Allocate full MAX_PARTICLES SSBO once on GPU so particle_count slider adjusts instantly!
        std::vector<GpuParticle> init_data(MAX_PARTICLES);
        for (int i = 0; i < MAX_PARTICLES; ++i) {
            float fi = static_cast<float>(i);
            float theta = std::fmod(fi * 2.3999632f, 6.2831853f);
            float u = std::fmod(fi * 0.6180339f, 1.0f) * 2.0f - 1.0f;
            float r = 0.4f + 1.85f * std::cbrt(std::fmod(fi * 0.7548776f, 1.0f));
            float s = std::sqrt(std::max(0.0f, 1.0f - u * u));
            init_data[i] = {
                r * s * std::cos(theta),
                r * u,
                r * s * std::sin(theta),
                std::fmod(fi * 0.137f, 1.0f),
                0.0f, 0.0f, 0.0f, 0.25f
            };
        }
        ssbo = api->create_ssbo(api->userdata, sizeof(GpuParticle) * MAX_PARTICLES, init_data.data());
        if (!ssbo) {
            init_failed = true;
            err_msg = "Failed to allocate GPU SSBO";
            return false;
        }

        initialized = true;
        need_reset = true;
        return true;
    }
};

void* gp_create() {
    return new GpuParticlesState();
}

void gp_destroy(void* ptr) {
    delete static_cast<GpuParticlesState*>(ptr);
}

void gp_command(void* ptr, const char* cmd, const char* arg) {
    auto* st = static_cast<GpuParticlesState*>(ptr);
    std::string c = cmd ? cmd : "";
    std::string a = arg ? arg : "";

    if (c == "mode") {
        st->mode = (st->mode + 1) % 4;
        st->need_reset = true;
    } else if (c == "reset" || c == "action") {
        st->need_reset = true;
    } else if (c == "set") {
        size_t eq = a.find('=');
        if (eq == std::string::npos) return;
        std::string k = a.substr(0, eq);
        std::string v = a.substr(eq + 1);
        if (k == "mode") {
            int nm = st->mode;
            if (v == "Curl Liquid Swarm" || v == "0") nm = 0;
            else if (v == "Spiral Galaxy" || v == "1") nm = 1;
            else if (v == "Strange Attractor" || v == "2") nm = 2;
            else if (v == "Harmonic Sphere" || v == "3") nm = 3;
            if (nm != st->mode) {
                st->mode = nm;
                st->need_reset = true;
            }
        } else if (k == "particle_count") {
            st->particle_count = std::clamp(std::atoi(v.c_str()), 10000, MAX_PARTICLES);
        } else if (k == "turbulence") {
            st->turbulence = std::clamp(std::strtof(v.c_str(), nullptr), 0.0f, 3.0f);
        } else if (k == "gravity") {
            st->gravity = std::clamp(std::strtof(v.c_str(), nullptr), 0.0f, 4.0f);
        } else if (k == "point_size") {
            st->point_size = std::clamp(std::strtof(v.c_str(), nullptr), 1.0f, 6.0f);
        } else if (k == "color_a") {
            parse_hex_rgb(v, st->color_a);
        } else if (k == "color_b") {
            parse_hex_rgb(v, st->color_b);
        }
    }
}

void gp_render(void* ptr, const VoamsContext* ctx) {
    auto* st = static_cast<GpuParticlesState*>(ptr);
    const VoamsCanvasAPI* c = ctx->canvas;
    const float W = static_cast<float>(ctx->width);
    const float H = static_cast<float>(ctx->height);

    if (!ctx->transparent && !ctx->is_overlay) {
        c->rect(0, 0, W, H, voams_rgba(0.012f, 0.014f, 0.024f, 1.0f));
    }

    if (!st->ensure_init(ctx->compute)) {
        c->draw_text_centered(W * 0.5f, H * 0.5f - 8.0f, 1.3f,
                              voams_rgba(0.95f, 0.45f, 0.48f, 1.0f),
                              st->err_msg.empty() ? "Compute API unavailable" : st->err_msg.c_str());
        return;
    }

    const VoamsComputeAPI* g = ctx->compute;
    void* ud = g->userdata;
    g->bind_ssbo(ud, 0, st->ssbo);

    // 1. Run OpenGL 4.3 Compute Shader physics step (frozen cleanly when Space/paused!)
    if (!ctx->paused || st->need_reset) {
        int dispatch_n = st->need_reset ? MAX_PARTICLES : st->particle_count;
        uint32_t groups = static_cast<uint32_t>((dispatch_n + 255) / 256);

        g->use_program(ud, st->cs_prog);
        g->uniform_1i(ud, st->cs_prog, "uCount", dispatch_n);
        g->uniform_1i(ud, st->cs_prog, "uMode", st->mode);
        g->uniform_1f(ud, st->cs_prog, "uDt", ctx->dt * ctx->speed);
        g->uniform_1f(ud, st->cs_prog, "uTime", ctx->time);
        g->uniform_1f(ud, st->cs_prog, "uTurbulence", st->turbulence);
        g->uniform_1f(ud, st->cs_prog, "uGravity", st->gravity);
        g->uniform_1f(ud, st->cs_prog, "uBass", ctx->bass);
        g->uniform_1f(ud, st->cs_prog, "uMid", ctx->mid);
        g->uniform_1f(ud, st->cs_prog, "uTreble", ctx->treble);
        g->uniform_1f(ud, st->cs_prog, "uBeat", ctx->beat);
        g->uniform_1i(ud, st->cs_prog, "uReset", st->need_reset ? 1 : 0);
        g->dispatch(ud, groups, 1, 1);
        st->need_reset = false;
    }

    // 2. Render all 200k-500k GPU particles directly from SSBO in 1 single draw call!
    g->use_program(ud, st->gfx_prog);
    g->uniform_2f(ud, st->gfx_prog, "uResolution", W, H);
    g->uniform_4f(ud, st->gfx_prog, "uOrbit", ctx->orbit_yaw, ctx->orbit_pitch, ctx->orbit_auto_time, ctx->zoom);
    g->uniform_1f(ud, st->gfx_prog, "uPointSize", st->point_size);
    g->uniform_3f(ud, st->gfx_prog, "uColorA", st->color_a[0], st->color_a[1], st->color_a[2]);
    g->uniform_3f(ud, st->gfx_prog, "uColorB", st->color_b[0], st->color_b[1], st->color_b[2]);
    g->uniform_1f(ud, st->gfx_prog, "uIntensity", ctx->intensity);
    g->uniform_1f(ud, st->gfx_prog, "uBeat", ctx->beat);
    g->draw_points(ud, st->particle_count, true);
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "GPU Compute Particles (200k-500k SSBO)",
    "OpenGL 4.3 Compute Shader 3D particle physics (Curl Swarm, Spiral Galaxy, Strange Attractor, Harmonic Sphere) — drag orbit, scroll zoom, M mode, Space freeze",
    false, // prefers_transparent
    true,  // supports_zoom
    true,  // supports_orbit
    true,  // needs_audio
    gp_create,
    gp_destroy,
    gp_render,
    gp_command,
    nullptr,
    nullptr,
    "Curl Liquid Swarm | Spiral Galaxy | Strange Attractor | Harmonic Sphere"
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

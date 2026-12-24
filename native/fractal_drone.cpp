#include "voams_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>

// ============================================================================
// Fractal Drone — First-Person 3D Fractal Fly-Through (Mandelbox / Apollonian)
// Controls:
//   Click + Drag : Look around (FPS / drone camera angle)
//   W / Up       : Add forward thrust
//   S / Down     : Brake / reverse thrust
//   G            : Toggle cruise auto-fly
//   M            : Switch world (Apollonian Sponge | Mandelbox)
//   0            : Reset camera position & speed
// ============================================================================

namespace {

constexpr const char* VS_SRC = R"GLSL(
#version 330 core
out vec2 vUV;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

constexpr const char* FS_SRC = R"GLSL(
#version 330 core
out vec4 fragColor;

uniform vec2  uResolution;
uniform vec3  uCamPos;
uniform vec3  uCamFwd;
uniform vec3  uCamRight;
uniform vec3  uCamUp;
uniform int   uMode;      // 0 = Apollonian Sponge, 1 = Mandelbox
uniform float uTime;
uniform float uIntensity;

vec3 palette(float t, vec3 a, vec3 b, vec3 c, vec3 d) {
    return a + b * cos(6.2831853 * (c * t + d));
}

float deApollonian(vec3 p, out float trap) {
    float s = 1.0;
    trap = 1e5;
    for (int i = 0; i < 8; ++i) {
        p = -1.0 + 2.0 * fract(0.5 * p + 0.5);
        float r2 = dot(p, p);
        trap = min(trap, r2);
        float k = (1.18 + 0.03 * sin(uTime * 0.25)) / max(r2, 1e-4);
        p *= k;
        s *= k;
    }
    return (0.24 * abs(p.y)) / max(s, 1e-4);
}

float deMandelbox(vec3 p, out float trap) {
    vec3 z = p;
    float dr = 1.0;
    float scale = 2.65;
    trap = 1e5;
    for (int i = 0; i < 9; ++i) {
        z = clamp(z, -1.0, 1.0) * 2.0 - z;
        float r2 = dot(z, z);
        trap = min(trap, r2);
        if (r2 < 0.25) {
            float t = 4.0;
            z *= t;
            dr *= t;
        } else if (r2 < 1.0) {
            float t = 1.0 / max(r2, 1e-5);
            z *= t;
            dr *= t;
        }
        z = z * scale + p;
        dr = dr * abs(scale) + 1.0;
    }
    return length(z) / max(abs(dr), 1e-5);
}

float mapDE(vec3 p, out float trap) {
    if (uMode == 1) return deMandelbox(p * 1.15, trap) / 1.15;
    return deApollonian(p * 0.85, trap) / 0.85;
}

vec3 calcNormal(vec3 p) {
    float e = 0.002;
    float t;
    vec2 k = vec2(1.0, -1.0);
    return normalize(
        k.xyy * mapDE(p + k.xyy * e, t) +
        k.yyx * mapDE(p + k.yyx * e, t) +
        k.yxy * mapDE(p + k.yxy * e, t) +
        k.xxx * mapDE(p + k.xxx * e, t)
    );
}

void main() {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / max(1.0, uResolution.y);
    vec3 rd = normalize(uCamFwd * 1.45 + uCamRight * p.x + uCamUp * p.y);
    vec3 bg = mix(vec3(0.003, 0.005, 0.012), vec3(0.010, 0.016, 0.036), clamp(rd.y * 0.5 + 0.5, 0.0, 1.0));

    float t = 0.04;
    float trap = 0.0;
    bool hit = false;
    int steps = 0;

    for (int i = 0; i < 76; ++i) {
        steps = i;
        float d = mapDE(uCamPos + rd * t, trap);
        if (d < 0.0014 * (1.0 + t * 0.5)) {
            hit = true;
            break;
        }
        t += d * 0.88;
        if (t > 10.0) break;
    }

    vec3 col = bg;
    if (hit) {
        vec3 pos = uCamPos + rd * t;
        vec3 n = calcNormal(pos);
        float ao = clamp(1.0 - float(steps) / 76.0, 0.12, 1.0);
        vec3 l1 = normalize(vec3(0.55, 0.78, 0.45));
        float diff = 0.18 + 0.95 * max(dot(n, l1), 0.0);
        float spec = pow(max(dot(n, normalize(l1 - rd)), 0.0), 28.0);
        float fres = pow(1.0 - max(dot(n, -rd), 0.0), 3.0);

        vec3 pal = (uMode == 1)
            ? palette(trap * 0.52 + 0.18, vec3(0.45, 0.42, 0.48), vec3(0.42, 0.36, 0.30), vec3(1.0), vec3(0.05, 0.25, 0.52))
            : palette(trap * 0.85 + 0.10, vec3(0.42, 0.46, 0.52), vec3(0.45, 0.40, 0.38), vec3(1.0), vec3(0.00, 0.33, 0.62));

        vec3 surf = pal * diff * ao + vec3(1.0, 0.95, 0.90) * spec * 0.55 * ao
                  + vec3(0.28, 0.76, 1.0) * fres * 0.45 * ao;
        float fog = smoothstep(2.5, 9.5, t);
        col = mix(surf, bg, fog);
    } else {
        float glow = float(steps) / 76.0;
        col += vec3(0.08, 0.24, 0.55) * pow(glow, 3.2) * 0.14;
    }

    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    col = pow(max(col, vec3(0.0)), vec3(1.0 / 2.2));
    fragColor = vec4(col * uIntensity, 1.0);
}
)GLSL";

struct DroneState {
    bool gpu_ready = false;
    bool failed = false;
    uint32_t prog = 0;
    const VoamsComputeAPI* compute = nullptr;

    int mode = 0; // 0 = Apollonian Sponge, 1 = Mandelbox
    float pos[3] = {0.0f, 0.28f, -1.2f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    float thrust = 0.32f; // current forward speed (W adds, S removes)
    bool cruise = true;
    bool w_held = false;
    bool s_held = false;

    bool grab_requested = false;
    bool grab_applied = false;
};

void reset_drone(DroneState* s) {
    if (s->mode == 1) {
        s->pos[0] = 0.0f; s->pos[1] = 0.25f; s->pos[2] = -3.4f;
        s->yaw = 0.0f; s->pitch = -0.05f;
        s->thrust = 0.22f;
    } else {
        s->pos[0] = 0.0f; s->pos[1] = 0.28f; s->pos[2] = -1.2f;
        s->yaw = 0.0f; s->pitch = 0.0f;
        s->thrust = 0.30f;
    }
}

void* fd_create() {
    auto* s = new DroneState();
    reset_drone(s);
    return s;
}

void fd_destroy(void* state) {
    auto* s = static_cast<DroneState*>(state);
    if (s && s->compute && s->prog) {
        s->compute->destroy_program(s->compute->userdata, s->prog);
    }
    delete s;
}

void fd_command(void* state, const char* cmd, const char* /*arg*/) {
    auto* s = static_cast<DroneState*>(state);
    if (!s || !cmd) return;
    std::string c(cmd);
    if (c == "mode") {
        s->mode = (s->mode + 1) % 2;
        reset_drone(s);
    } else if (c == "reset") {
        reset_drone(s);
    }
}

bool fd_on_key(void* state, int keycode, bool pressed, bool repeat, uint32_t /*mods*/) {
    auto* s = static_cast<DroneState*>(state);
    if (!s) return false;
    if (keycode == 'w' || keycode == 0x40000052 /*UP*/) {
        s->w_held = pressed;
        return true;
    }
    if (keycode == 's' || keycode == 0x40000051 /*DOWN*/) {
        s->s_held = pressed;
        return true;
    }
    if (!pressed || repeat) return false;
    if (keycode == 'g') {
        s->cruise = !s->cruise;
        return true;
    }
    if (keycode == '0') {
        reset_drone(s);
        return true;
    }
    return false;
}

bool fd_on_mouse(void* state, int button, bool pressed, float /*x*/, float /*y*/, float wheel_y) {
    auto* s = static_cast<DroneState*>(state);
    if (!s) return false;
    if (button == 0 && std::fabs(wheel_y) > 0.001f) {
        s->thrust = std::clamp(s->thrust + wheel_y * 0.12f, -1.2f, 2.2f);
        return true;
    }
    if (!pressed) return false;
    if (button == 1) {
        s->grab_requested = true;
        return true;
    }
    if (button == 3) {
        s->grab_requested = false;
        return true;
    }
    return false;
}

void fd_render(void* state, const VoamsContext* ctx) {
    auto* s = static_cast<DroneState*>(state);
    if (!s || !ctx || !ctx->canvas || !ctx->compute) return;

    if (!s->gpu_ready && !s->failed) {
        s->compute = ctx->compute;
        if (!s->compute->draw_fullscreen) {
            s->failed = true;
        } else {
            char err[1024] = {};
            s->prog = s->compute->create_graphics(s->compute->userdata, VS_SRC, FS_SRC, err, sizeof(err));
            if (!s->prog) {
                std::cerr << "[fractal_drone] shader error: " << err << "\n";
                s->failed = true;
            } else {
                s->gpu_ready = true;
            }
        }
    }
    if (s->failed) return;

    // First-person drone mouse grab & look (d(fwd)/dyaw = -right -> subtract dx!)
    if (ctx->set_mouse_grab && s->grab_requested != s->grab_applied) {
        ctx->set_mouse_grab(ctx->engine_ud, s->grab_requested);
        s->grab_applied = s->grab_requested;
    } else if (!ctx->mouse_grabbed && s->grab_applied) {
        s->grab_requested = false;
        s->grab_applied = false;
    }
    if (ctx->mouse_grabbed) {
        s->yaw -= ctx->mouse_dx * 0.0035f;
        s->pitch = std::clamp(s->pitch - ctx->mouse_dy * 0.0035f, -1.35f, 1.35f);
    }

    float dt = std::clamp(ctx->dt, 0.0001f, 0.05f);
    if (!ctx->paused) {
        if (s->w_held) s->thrust = std::min(2.2f, s->thrust + dt * 1.1f);
        if (s->s_held) s->thrust = std::max(-1.2f, s->thrust - dt * 1.1f);
    }

    float cy = std::cos(s->yaw), sy = std::sin(s->yaw);
    float cp = std::cos(s->pitch), sp = std::sin(s->pitch);
    float fwd[3] = {sy * cp, sp, cy * cp};
    // Right = normalize(cross(fwd, world_up))
    float rx = -cy, rz = sy;
    float rlen = std::hypot(rx, rz);
    float right[3] = {rlen > 1e-4f ? rx / rlen : 1.0f, 0.0f, rlen > 1e-4f ? rz / rlen : 0.0f};
    // Up = cross(right, fwd)
    float up[3] = {
        right[1] * fwd[2] - right[2] * fwd[1],
        right[2] * fwd[0] - right[0] * fwd[2],
        right[0] * fwd[1] - right[1] * fwd[0]
    };

    if (!ctx->paused && s->cruise) {
        s->pos[0] += fwd[0] * s->thrust * dt * ctx->speed;
        s->pos[1] += fwd[1] * s->thrust * dt * ctx->speed;
        s->pos[2] += fwd[2] * s->thrust * dt * ctx->speed;
    }

    auto* c = s->compute;
    c->use_program(c->userdata, s->prog);
    c->uniform_2f(c->userdata, s->prog, "uResolution", static_cast<float>(ctx->width), static_cast<float>(ctx->height));
    c->uniform_3f(c->userdata, s->prog, "uCamPos", s->pos[0], s->pos[1], s->pos[2]);
    c->uniform_3f(c->userdata, s->prog, "uCamFwd", fwd[0], fwd[1], fwd[2]);
    c->uniform_3f(c->userdata, s->prog, "uCamRight", right[0], right[1], right[2]);
    c->uniform_3f(c->userdata, s->prog, "uCamUp", up[0], up[1], up[2]);
    c->uniform_1i(c->userdata, s->prog, "uMode", s->mode);
    c->uniform_1f(c->userdata, s->prog, "uTime", ctx->time);
    c->uniform_1f(c->userdata, s->prog, "uIntensity", ctx->intensity);
    c->draw_fullscreen(c->userdata);

    // Subtle thrust readout in bottom-right corner
    char buf[96];
    const char* look_hint = ctx->mouse_grabbed ? "Esc Unlock" : "Click Lock";
    std::snprintf(buf, sizeof(buf), "THRUST %+.2f (W/S)  |  %s  |  %s",
                  s->thrust, look_hint, s->mode == 1 ? "Mandelbox" : "Apollonian");
    float tw = static_cast<float>(std::strlen(buf)) * 8.0f * 1.1f;
    ctx->canvas->rect(static_cast<float>(ctx->width) - tw - 28.0f, static_cast<float>(ctx->height) - 34.0f,
                      tw + 16.0f, 22.0f, voams_rgba(0.02f, 0.03f, 0.06f, 0.72f));
    ctx->canvas->draw_text(static_cast<float>(ctx->width) - tw - 20.0f, static_cast<float>(ctx->height) - 27.0f,
                           1.1f, voams_rgba(0.84f, 0.92f, 1.0f, 0.92f), buf);
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "Fractal Drone (Apollonian / Mandelbox)",
    "First-person 3D fractal drone fly-through — drag to look, W/S thrust, scroll speed, G cruise, M switch world",
    false,
    false,
    false,
    false,
    fd_create,
    fd_destroy,
    fd_render,
    fd_command,
    fd_on_key,
    fd_on_mouse,
    "Apollonian Sponge | Mandelbox"
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

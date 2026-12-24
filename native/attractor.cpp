#include "voams_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace {

struct Vec3 {
    float x, y, z;
};

struct AttractorState {
    static constexpr int TRAIL = 2000;
    std::array<Vec3, TRAIL> pts{};
    Vec3 cur{0.1f, 0.0f, 0.0f};
    int head = 0;
    int filled = 0;
    float rot_y = 0.0f;
    float rot_x = 0.35f;

    AttractorState() {
        // Warm up Lorenz attractor so the butterfly is immediately visible on frame 1
        for (int i = 0; i < TRAIL; ++i) {
            step(0.0055f, 28.0f);
        }
    }

    void step(float h, float rho) {
        constexpr float sigma = 10.0f;
        constexpr float beta = 8.0f / 3.0f;
        // RK2 midpoint integration for silky numerical stability
        auto deriv = [&](Vec3 p) -> Vec3 {
            return {
                sigma * (p.y - p.x),
                p.x * (rho - p.z) - p.y,
                p.x * p.y - beta * p.z
            };
        };
        Vec3 k1 = deriv(cur);
        Vec3 mid{cur.x + k1.x * h * 0.5f, cur.y + k1.y * h * 0.5f, cur.z + k1.z * h * 0.5f};
        Vec3 k2 = deriv(mid);
        cur.x += k2.x * h;
        cur.y += k2.y * h;
        cur.z += k2.z * h;

        // Guard against divergence
        if (!std::isfinite(cur.x) || std::fabs(cur.x) > 120.0f) {
            cur = {0.1f, 0.0f, 0.0f};
        }
        pts[head] = cur;
        head = (head + 1) % TRAIL;
        if (filled < TRAIL) ++filled;
    }
};

VoamsColor palette_col(float t, float a) {
    constexpr float TAU = 6.28318530718f;
    float r = 0.5f + 0.5f * std::cos(TAU * (t + 0.00f));
    float g = 0.5f + 0.5f * std::cos(TAU * (t + 0.33f));
    float b = 0.5f + 0.5f * std::cos(TAU * (t + 0.67f));
    return voams_rgba(r, g, b, a);
}

void* attr_create() {
    return new AttractorState();
}

void attr_destroy(void* state) {
    delete static_cast<AttractorState*>(state);
}

void attr_render(void* state_ptr, const VoamsContext* ctx) {
    auto* st = static_cast<AttractorState*>(state_ptr);
    const VoamsCanvasAPI* c = ctx->canvas;
    const float W = static_cast<float>(ctx->width);
    const float H = static_cast<float>(ctx->height);

    if (!ctx->transparent && !ctx->is_overlay) {
        c->rect(0, 0, W, H, voams_rgba(0.010f, 0.012f, 0.024f, 1.0f));
    }

    // Audio-modulated Lorenz rho parameter & integration speed
    float rho = 28.0f + ctx->bass * 6.5f + std::sin(ctx->time * 0.3f) * 2.0f;
    if (!ctx->paused) {
        int substeps = 4 + static_cast<int>(ctx->volume * 8.0f);
        for (int i = 0; i < substeps; ++i) {
            st->step(0.0045f * ctx->speed, rho);
        }
    }

    // Click-and-drag orbit + toggleable auto-rotate (press G to pause/resume auto-spin)
    float ry = ctx->orbit_yaw + ctx->orbit_auto_time * 0.32f;
    float rx = st->rot_x + ctx->orbit_pitch;

    float cy_r = std::cos(ry), sy_r = std::sin(ry);
    float cx_r = std::cos(rx), sx_r = std::sin(rx);
    float scale = std::min(W, H) * 0.0155f * (1.0f + 0.08f * ctx->beat) * ctx->intensity * ctx->zoom;
    float ox = W * 0.5f;
    float oy = H * 0.52f;

    auto project = [&](Vec3 p) -> std::pair<float, float> {
        // Center Lorenz butterfly around z ~ 25
        float x = p.x;
        float y = p.y;
        float z = p.z - 25.0f;
        // Rotate Y then X (standard orbit: drag right -> front moves right, drag down -> front tilts down)
        float x1 = x * cy_r + z * sy_r;
        float z1 = -x * sy_r + z * cy_r;
        float y2 = y * cx_r - z1 * sx_r;
        float z2 = y * sx_r + z1 * cx_r;
        float persp = 68.0f / (68.0f - z2 * 0.65f);
        return {ox + x1 * scale * persp, oy - y2 * scale * persp};
    };

    c->additive(true);
    int n = st->filled;
    if (n > 2) {
        auto [px, py] = project(st->pts[st->head % n]);
        for (int i = 1; i < n; ++i) {
            int idx = (st->head + i) % n;
            auto [nx, ny] = project(st->pts[idx]);
            float age = static_cast<float>(i) / static_cast<float>(n);
            float alpha = age * age * 0.85f;
            float thick = 1.2f + age * (2.4f + ctx->beat * 1.8f);
            VoamsColor col = palette_col(age * 0.85f + ctx->time * 0.07f, alpha);
            c->draw_line(px, py, nx, ny, thick, col);
            px = nx;
            py = ny;
        }
        // Bright glowing particle head
        c->circle(px, py, 6.0f + ctx->beat * 6.0f, voams_rgba(0.85f, 0.98f, 1.0f, 0.95f), 20);
        c->circle(px, py, 16.0f + ctx->beat * 12.0f, voams_rgba(0.35f, 0.85f, 1.0f, 0.25f), 24);
    }
    c->additive(false);

    // Minimal math equation tag in top-left corner
    char eq[128];
    std::snprintf(eq, sizeof(eq), "LORENZ ATTRACTOR   sigma=10.0  rho=%.1f  beta=2.67", rho);
    c->draw_text(22, 22, 1.35f, voams_rgba(0.55f, 0.88f, 1.0f, 0.85f), eq);
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "3D Lorenz Strange Attractor",
    "Real-time RK2 3D chaotic strange attractor (click-drag to orbit, scroll to zoom)",
    false,
    true,  // supports_zoom
    true,  // supports_orbit
    true,  // needs_audio
    attr_create,
    attr_destroy,
    attr_render,
    nullptr
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

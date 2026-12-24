#include "voams_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

constexpr float PI_F = 3.14159265359f;
constexpr float TAU_F = 6.28318530718f;

struct HudState {
    static constexpr int HIST = 120;
    std::array<float, HIST> cpu_hist{};
    std::array<float, HIST> ram_hist{};
    std::array<float, HIST> vol_hist{};
    int head = 0;
    float sample_accum = 0.0f;
};

void draw_panel(const VoamsCanvasAPI* c, float x, float y, float w, float h, VoamsColor accent, bool transparent) {
    float bg_a = transparent ? 0.55f : 0.78f;
    c->rect(x, y, w, h, voams_rgba(0.03f, 0.05f, 0.09f, bg_a));
    c->rect_outline(x, y, w, h, 1.5f, voams_rgba(accent.r, accent.g, accent.b, 0.45f));
    // Corner ticks
    float t = 12.0f;
    c->rect(x, y, t, 2.5f, accent);
    c->rect(x, y, 2.5f, t, accent);
    c->rect(x + w - t, y, t, 2.5f, accent);
    c->rect(x + w - 2.5f, y, 2.5f, t, accent);
    c->rect(x, y + h - 2.5f, t, 2.5f, accent);
    c->rect(x, y + h - t, 2.5f, t, accent);
    c->rect(x + w - t, y + h - 2.5f, t, 2.5f, accent);
    c->rect(x + w - 2.5f, y + h - t, 2.5f, t, accent);
}

void draw_radial_gauge(const VoamsCanvasAPI* c, float cx, float cy, float r,
                       float value, const char* label, VoamsColor accent) {
    value = std::clamp(value, 0.0f, 1.0f);
    float a0 = PI_F * 0.75f;
    float span = PI_F * 1.5f;
    c->arc(cx, cy, r, 7.0f, a0, a0 + span, voams_rgba(0.18f, 0.25f, 0.34f, 0.55f), 48);
    c->arc(cx, cy, r, 7.0f, a0, a0 + span * value, accent, 48);

    char pct[32];
    std::snprintf(pct, sizeof(pct), "%3.0f%%", value * 100.0f);
    c->draw_text_centered(cx, cy - 10.0f, 1.8f, voams_rgba(0.95f, 0.98f, 1.0f, 1.0f), pct);
    c->draw_text_centered(cx, cy + r * 0.48f, 1.3f, accent, label);
}

void draw_sparkline(const VoamsCanvasAPI* c, float x, float y, float w, float h,
                    const std::array<float, HudState::HIST>& hist, int head, VoamsColor col) {
    c->rect(x, y, w, h, voams_rgba(0.02f, 0.04f, 0.07f, 0.5f));
    c->rect_outline(x, y, w, h, 1.0f, voams_rgba(col.r, col.g, col.b, 0.25f));

    float pts[HudState::HIST * 2];
    for (int i = 0; i < HudState::HIST; ++i) {
        int idx = (head + i) % HudState::HIST;
        float t = static_cast<float>(i) / static_cast<float>(HudState::HIST - 1);
        float v = std::clamp(hist[idx], 0.0f, 1.0f);
        pts[i * 2]     = x + t * w;
        pts[i * 2 + 1] = y + h - v * (h - 6.0f) - 3.0f;
    }
    c->draw_polyline(pts, HudState::HIST, 2.0f, col, false);
}

void* hud_create() {
    return new HudState();
}

void hud_destroy(void* state) {
    delete static_cast<HudState*>(state);
}

void hud_render(void* state_ptr, const VoamsContext* ctx) {
    auto* st = static_cast<HudState*>(state_ptr);
    const VoamsCanvasAPI* c = ctx->canvas;
    const float W = static_cast<float>(ctx->width);
    const float H = static_cast<float>(ctx->height);

    st->sample_accum += ctx->dt;
    if (st->sample_accum >= 0.08f) {
        st->sample_accum = 0.0f;
        st->cpu_hist[st->head] = ctx->cpu_usage;
        st->ram_hist[st->head] = ctx->ram_usage;
        st->vol_hist[st->head] = ctx->volume;
        st->head = (st->head + 1) % HudState::HIST;
    }

    const VoamsColor cyan   = voams_rgba(0.22f, 0.90f, 1.0f, 1.0f);
    const VoamsColor mint   = voams_rgba(0.25f, 1.0f, 0.68f, 1.0f);
    const VoamsColor pink   = voams_rgba(1.0f, 0.35f, 0.72f, 1.0f);
    const VoamsColor amber  = voams_rgba(1.0f, 0.78f, 0.25f, 1.0f);

    // Subtle dark tactical backdrop when opaque & not an overlay layer
    if (!ctx->transparent && !ctx->is_overlay) {
        c->rect(0, 0, W, H, voams_rgba(0.015f, 0.022f, 0.038f, 1.0f));
        // Subtle background coordinate grid
        for (float gx = 40.0f; gx < W; gx += 40.0f) {
            c->draw_line(gx, 0, gx, H, 1.0f, voams_rgba(0.15f, 0.35f, 0.55f, 0.08f));
        }
        for (float gy = 40.0f; gy < H; gy += 40.0f) {
            c->draw_line(0, gy, W, gy, 1.0f, voams_rgba(0.15f, 0.35f, 0.55f, 0.08f));
        }
    }

    // 1. TOP-LEFT: Digital Clock & System Status
    draw_panel(c, 24, 24, 320, 112, cyan, ctx->transparent);
    char clk[64];
    std::snprintf(clk, sizeof(clk), "%02d:%02d:%02d", ctx->hour, ctx->minute, ctx->second);
    c->draw_text(42, 40, 3.6f, voams_rgba(0.92f, 0.99f, 1.0f, 1.0f), clk);

    char date_buf[96];
    int up_h = static_cast<int>(ctx->uptime_sec) / 3600;
    int up_m = (static_cast<int>(ctx->uptime_sec) % 3600) / 60;
    std::snprintf(date_buf, sizeof(date_buf), "%04d-%02d-%02d  |  UP %dh %02dm",
                  ctx->year, ctx->month, ctx->day, up_h, up_m);
    c->draw_text(42, 84, 1.4f, cyan, date_buf);

    char load_buf[64];
    std::snprintf(load_buf, sizeof(load_buf), "LOAD AVG: %.2f   BEAT: %.2f", ctx->load_avg, ctx->beat);
    c->draw_text(42, 108, 1.25f, voams_rgba(0.68f, 0.85f, 0.95f, 0.9f), load_buf);

    // 2. LEFT: CPU & RAM Gauges + Sparklines
    draw_panel(c, 24, 154, 320, 278, mint, ctx->transparent);
    c->draw_text(40, 168, 1.4f, mint, "SYSTEM TELEMETRY");
    draw_radial_gauge(c, 106, 246, 46.0f, ctx->cpu_usage, "CPU", cyan);
    draw_radial_gauge(c, 260, 246, 46.0f, ctx->ram_usage, "RAM", pink);

    c->draw_text(40, 316, 1.15f, cyan, "CPU HISTORY");
    draw_sparkline(c, 40, 330, 288, 36, st->cpu_hist, st->head, cyan);
    c->draw_text(40, 374, 1.15f, pink, "RAM HISTORY");
    draw_sparkline(c, 40, 388, 288, 32, st->ram_hist, st->head, pink);

    // 3. TOP-RIGHT: Live External UDP / File Data Telemetry
    float rw = 330.0f;
    float rx = W - rw - 24.0f;
    float rh = 240.0f;
    draw_panel(c, rx, 24, rw, rh, amber, ctx->transparent);
    c->draw_text(rx + 16, 38, 1.4f, amber, "LIVE DATA STREAM (UDP :9876)");

    if (ctx->label_count == 0) {
        c->draw_text(rx + 16, 74, 1.25f, voams_rgba(0.75f, 0.82f, 0.90f, 0.85f), "Waiting for live packets...");
        c->draw_text(rx + 16, 104, 1.15f, voams_rgba(0.55f, 0.72f, 0.85f, 0.85f), "Try in terminal:");
        c->draw_text(rx + 16, 126, 1.1f, cyan, "echo \"temp=64 rpm=4200\" |");
        c->draw_text(rx + 16, 144, 1.1f, cyan, "  nc -u -w0 127.0.0.1 9876");
        c->draw_text(rx + 16, 180, 1.15f, voams_rgba(0.55f, 0.72f, 0.85f, 0.85f), "Or run: ./scripts/send_data.sh");
    } else {
        int max_rows = std::min(ctx->label_count, 7);
        for (int i = 0; i < max_rows; ++i) {
            float ly = 68.0f + static_cast<float>(i) * 26.0f;
            std::string line = std::string(ctx->labels[i].key) + ": " + ctx->labels[i].value;
            if (line.size() > 30) line = line.substr(0, 30);
            c->draw_text(rx + 16, ly, 1.3f, voams_rgba(0.95f, 0.97f, 1.0f, 0.95f), line.c_str());

            // If numeric, draw sleek inline bar
            char* end = nullptr;
            float num = std::strtof(ctx->labels[i].value, &end);
            if (end != ctx->labels[i].value && *end == '\0') {
                float norm = (num > 1.0f) ? std::clamp(num / 100.0f, 0.0f, 1.0f) : std::clamp(num, 0.0f, 1.0f);
                c->rect(rx + 16, ly + 15.0f, rw - 32.0f, 4.0f, voams_rgba(0.2f, 0.25f, 0.35f, 0.6f));
                c->rect(rx + 16, ly + 15.0f, (rw - 32.0f) * norm, 4.0f, amber);
            }
        }
    }

    // 4. CENTER: Rotating Sci-Fi Reticle + Radial Audio Spectrum
    float cx = W * 0.5f;
    float cy = H * 0.46f;
    float base_r = std::min(W, H) * 0.17f + ctx->beat * 12.0f;

    c->additive(true);
    c->arc(cx, cy, base_r * 1.18f, 2.0f, ctx->time * 0.4f, ctx->time * 0.4f + PI_F * 1.3f,
           voams_rgba(0.2f, 0.85f, 1.0f, 0.55f), 48);
    c->arc(cx, cy, base_r * 1.26f, 1.5f, -ctx->time * 0.6f, -ctx->time * 0.6f + PI_F * 0.9f,
           voams_rgba(1.0f, 0.35f, 0.72f, 0.45f), 48);

    constexpr int RBARS = 64;
    for (int i = 0; i < RBARS; ++i) {
        float ang = TAU_F * static_cast<float>(i) / static_cast<float>(RBARS) - PI_F * 0.5f;
        int bin = (i * ctx->audio_bins) / RBARS;
        float mag = ctx->spectrum ? ctx->spectrum[bin] : 0.0f;
        float r0 = base_r;
        float r1 = base_r + 6.0f + mag * 92.0f * ctx->intensity;
        float ca = std::cos(ang), sa = std::sin(ang);
        float t = static_cast<float>(i) / static_cast<float>(RBARS);
        VoamsColor col = voams_rgba(0.18f + 0.82f * t, 0.95f - 0.55f * t, 1.0f, 0.75f + 0.25f * mag);
        c->draw_line(cx + ca * r0, cy + sa * r0, cx + ca * r1, cy + sa * r1, 3.0f, col);
    }

    // Live circular audio waveform inside the reticle
    if (ctx->waveform && ctx->audio_bins >= 64) {
        float wpts[128 * 2];
        for (int i = 0; i < 128; ++i) {
            float ang = TAU_F * static_cast<float>(i) / 128.0f;
            float wv = ctx->waveform[(i * ctx->audio_bins) / 128];
            float rr = base_r * 0.62f + wv * 26.0f * ctx->intensity;
            wpts[i * 2]     = cx + std::cos(ang) * rr;
            wpts[i * 2 + 1] = cy + std::sin(ang) * rr;
        }
        c->draw_polyline(wpts, 128, 2.0f, voams_rgba(0.35f, 1.0f, 0.82f, 0.85f), true);
    }
    c->additive(false);

    // 5. BOTTOM-RIGHT: Live Oscilloscope Wave Card
    float ow = 330.0f;
    float oh = 110.0f;
    float ox = W - ow - 24.0f;
    float oy = H - oh - 24.0f;
    draw_panel(c, ox, oy, ow, oh, cyan, ctx->transparent);
    c->draw_text(ox + 14, oy + 12, 1.2f, cyan, "AUDIO OSCILLOSCOPE");
    if (ctx->waveform && ctx->audio_bins >= 64) {
        float pts[128 * 2];
        for (int i = 0; i < 128; ++i) {
            float t = static_cast<float>(i) / 127.0f;
            float wv = ctx->waveform[(i * ctx->audio_bins) / 128];
            pts[i * 2]     = ox + 14.0f + t * (ow - 28.0f);
            pts[i * 2 + 1] = oy + oh * 0.58f + wv * (oh * 0.34f);
        }
        c->draw_polyline(pts, 128, 2.0f, mint, false);
    }
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "Cyber Telemetry HUD",
    "Real-time system gauges, sparklines, audio radar & UDP live data overlay",
    true,
    false, // supports_zoom (pixel-exact HUD)
    false, // supports_orbit
    true,  // needs_audio (has radial spectrum & oscilloscope)
    hud_create,
    hud_destroy,
    hud_render,
    nullptr
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

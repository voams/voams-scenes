#include "voams_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr float PI_F = 3.14159265359f;
constexpr float TAU_F = 6.28318530718f;

enum class TimerMode { Speedrun = 0, Pomodoro = 1, Countdown = 2 };

struct SplitEntry {
    int index = 0;
    double total_sec = 0.0;
    double segment_sec = 0.0;
};

struct TimerState {
    TimerMode mode = TimerMode::Speedrun;
    bool running = false;
    double elapsed = 0.0;

    std::vector<SplitEntry> splits;

    bool pomo_break = false;
    int pomo_sessions = 0;
    double pomo_focus_sec = 25.0 * 60.0;
    double pomo_break_sec = 5.0 * 60.0;

    double countdown_total = 5.0 * 60.0;

    void reset() {
        running = false;
        elapsed = 0.0;
        splits.clear();
        pomo_break = false;
    }

    void record_split() {
        if (!running) {
            running = true;
            return;
        }
        double prev_total = splits.empty() ? 0.0 : splits.back().total_sec;
        splits.push_back({static_cast<int>(splits.size()) + 1, elapsed, elapsed - prev_total});
        if (splits.size() > 10) {
            splits.erase(splits.begin());
        }
    }

    void cycle_mode() {
        int m = (static_cast<int>(mode) + 1) % 3;
        mode = static_cast<TimerMode>(m);
        reset();
    }
};

void format_time(double sec, bool show_ms, char* out, size_t n) {
    if (sec < 0.0) sec = 0.0;
    int total_ms = static_cast<int>(sec * 1000.0);
    int ms = total_ms % 1000;
    int s = (total_ms / 1000) % 60;
    int m = (total_ms / 60000) % 60;
    int h = total_ms / 3600000;
    if (show_ms) {
        if (h > 0) std::snprintf(out, n, "%d:%02d:%02d.%02d", h, m, s, ms / 10);
        else std::snprintf(out, n, "%02d:%02d.%03d", m, s, ms);
    } else {
        if (h > 0) std::snprintf(out, n, "%d:%02d:%02d", h, m, s);
        else std::snprintf(out, n, "%02d:%02d", m, s);
    }
}

float text_w(const char* s, float scale) {
    return static_cast<float>(std::strlen(s)) * 8.0f * scale;
}

void* timer_create() {
    return new TimerState();
}

void timer_destroy(void* ptr) {
    delete static_cast<TimerState*>(ptr);
}

void timer_command(void* ptr, const char* cmd, const char* arg) {
    auto* st = static_cast<TimerState*>(ptr);
    std::string c = cmd ? cmd : "";
    std::string a = arg ? arg : "";
    if (c == "split" || c == "action") {
        if (st->mode == TimerMode::Speedrun) {
            st->record_split();
        } else {
            st->running = !st->running;
        }
    } else if (c == "start") {
        st->running = true;
    } else if (c == "pause") {
        st->running = !st->running;
    } else if (c == "reset") {
        st->reset();
    } else if (c == "mode") {
        st->cycle_mode();
    } else if (c == "timer") {
        double secs = std::strtod(a.c_str(), nullptr);
        if (secs >= 5.0) {
            st->mode = TimerMode::Countdown;
            st->countdown_total = secs;
            st->reset();
            st->running = true;
        }
    } else if (c == "set") {
        size_t eq = a.find('=');
        if (eq != std::string::npos) {
            std::string k = a.substr(0, eq);
            std::string v = a.substr(eq + 1);
            if (k == "mode") {
                int m = static_cast<int>(std::strtol(v.c_str(), nullptr, 10));
                if (v == "Speedrun") m = 0;
                else if (v == "Pomodoro") m = 1;
                else if (v == "Countdown") m = 2;
                st->mode = static_cast<TimerMode>(std::clamp(m, 0, 2));
                st->reset();
            } else if (k == "focus_minutes") {
                double mins = std::clamp(std::strtod(v.c_str(), nullptr), 1.0, 180.0);
                st->pomo_focus_sec = mins * 60.0;
            } else if (k == "break_minutes") {
                double mins = std::clamp(std::strtod(v.c_str(), nullptr), 1.0, 60.0);
                st->pomo_break_sec = mins * 60.0;
            } else if (k == "countdown_seconds") {
                double secs = std::clamp(std::strtod(v.c_str(), nullptr), 5.0, 86400.0);
                st->countdown_total = secs;
            }
        }
    }
}

void timer_render(void* ptr, const VoamsContext* ctx) {
    auto* st = static_cast<TimerState*>(ptr);
    const VoamsCanvasAPI* c = ctx->canvas;
    const float W = static_cast<float>(ctx->width);
    const float H = static_cast<float>(ctx->height);

    if (!ctx->transparent && !ctx->is_overlay) {
        c->rect(0, 0, W, H, voams_rgba(0.055f, 0.058f, 0.072f, 1.0f));
    }

    if (st->running) {
        st->elapsed += static_cast<double>(ctx->dt);
    }

    const float bg_a = (ctx->transparent || ctx->is_overlay) ? 0.80f : 0.94f;
    const VoamsColor card_bg = voams_rgba(0.082f, 0.088f, 0.106f, bg_a);
    const VoamsColor border  = voams_rgba(0.20f, 0.22f, 0.26f, 0.95f);
    const VoamsColor text    = voams_rgba(0.93f, 0.94f, 0.96f, 1.0f);
    const VoamsColor muted   = voams_rgba(0.56f, 0.60f, 0.66f, 1.0f);
    const VoamsColor blue    = voams_rgba(0.30f, 0.56f, 0.96f, 1.0f);
    const VoamsColor green   = voams_rgba(0.26f, 0.84f, 0.56f, 1.0f);
    const VoamsColor coral   = voams_rgba(0.94f, 0.36f, 0.44f, 1.0f);
    const VoamsColor amber   = voams_rgba(0.95f, 0.72f, 0.24f, 1.0f);

    if (st->mode == TimerMode::Speedrun) {
        const char* hdr = st->running ? "SPEEDRUN   RUNNING" : "SPEEDRUN   READY";
        const char* empty_hint = "Press Enter (or UDP cmd=split) to start & split";
        const char* footer = "Enter: Split  |  Space: Pause  |  Bksp: Reset  |  M: Mode";

        char big[64];
        format_time(st->elapsed, true, big, sizeof(big));

        // Dynamically measure panel width so NO text ever overflows the border!
        float pad = 26.0f;
        float content_w = std::max({
            text_w(big, 4.5f),
            text_w(empty_hint, 1.2f),
            text_w(footer, 1.15f),
            440.0f
        });
        float pw = std::min(W - 40.0f, content_w + pad * 2.0f);
        float rows_h = static_cast<float>(std::max<size_t>(1, st->splits.size())) * 26.0f;
        float ph = 204.0f + rows_h;
        float px = (W - pw) * 0.5f;
        float py = (H - ph) * 0.5f;

        VoamsColor accent = st->running ? green : blue;
        c->rect(px, py, pw, ph, card_bg);
        c->rect(px, py, pw, 3.0f, accent);
        c->rect_outline(px, py, pw, ph, 1.0f, border);

        c->draw_text(px + pad, py + 18, 1.25f, accent, hdr);
        c->draw_text_centered(px + pw * 0.5f, py + 52, 4.5f, text, big);

        // Table divider & column headers
        float tbl_y = py + 114.0f;
        c->draw_line(px + pad, tbl_y, px + pw - pad, tbl_y, 1.0f, border);
        c->draw_text(px + pad, tbl_y + 12, 1.15f, muted, "SPLIT");
        c->draw_text(px + pw * 0.40f, tbl_y + 12, 1.15f, muted, "SEGMENT");
        c->draw_text(px + pw * 0.72f, tbl_y + 12, 1.15f, muted, "TOTAL");

        if (st->splits.empty()) {
            c->draw_text_centered(px + pw * 0.5f, tbl_y + 42, 1.2f, muted, empty_hint);
        } else {
            float ly = tbl_y + 38.0f;
            for (const auto& sp : st->splits) {
                char idx_s[16], seg[32], tot[32];
                std::snprintf(idx_s, sizeof(idx_s), "#%02d", sp.index);
                format_time(sp.segment_sec, true, seg, sizeof(seg));
                format_time(sp.total_sec, true, tot, sizeof(tot));
                std::string seg_str = std::string("+") + seg;
                c->draw_text(px + pad, ly, 1.25f, muted, idx_s);
                c->draw_text(px + pw * 0.40f, ly, 1.25f, green, seg_str.c_str());
                c->draw_text(px + pw * 0.72f, ly, 1.25f, text, tot);
                ly += 26.0f;
            }
        }

        c->draw_line(px + pad, py + ph - 38.0f, px + pw - pad, py + ph - 38.0f, 1.0f, border);
        c->draw_text_centered(px + pw * 0.5f, py + ph - 24.0f, 1.15f, muted, footer);
    } else {
        double target = (st->mode == TimerMode::Pomodoro)
            ? (st->pomo_break ? st->pomo_break_sec : st->pomo_focus_sec)
            : st->countdown_total;
        double remaining = target - st->elapsed;

        if (st->mode == TimerMode::Pomodoro && remaining <= 0.0) {
            if (!st->pomo_break) ++st->pomo_sessions;
            st->pomo_break = !st->pomo_break;
            st->elapsed = 0.0;
            target = st->pomo_break ? st->pomo_break_sec : st->pomo_focus_sec;
            remaining = target;
        }

        bool finished = (remaining <= 0.0);
        if (finished) remaining = 0.0;
        float progress = static_cast<float>(std::clamp(remaining / std::max(1.0, target), 0.0, 1.0));

        VoamsColor accent = (st->mode == TimerMode::Pomodoro)
            ? (st->pomo_break ? green : coral)
            : (finished ? coral : amber);

        float cx = W * 0.5f;
        float cy = H * 0.47f;
        float radius = std::clamp(std::min(W, H) * 0.27f, 120.0f, 210.0f);

        c->circle(cx, cy, radius + 22.0f, card_bg, 72);
        c->arc(cx, cy, radius + 22.0f, 1.5f, 0.0f, TAU_F, border, 72);
        c->arc(cx, cy, radius, 10.0f, 0.0f, TAU_F, voams_rgba(0.18f, 0.20f, 0.25f, 0.70f), 72);

        float start_a = -PI_F * 0.5f;
        float pulse = finished ? (0.45f + 0.55f * std::sin(ctx->time * 8.0f)) : 1.0f;
        c->arc(cx, cy, radius, 10.0f, start_a, start_a + TAU_F * progress,
               voams_rgba(accent.r, accent.g, accent.b, 0.95f * pulse), 72);

        const char* header = (st->mode == TimerMode::Pomodoro)
            ? (st->pomo_break ? "POMODORO  BREAK" : "POMODORO  FOCUS")
            : (finished ? "COUNTDOWN COMPLETE" : "COUNTDOWN");
        c->draw_text_centered(cx, cy - radius * 0.46f, 1.35f, accent, header);

        char tbuf[64];
        format_time(remaining, false, tbuf, sizeof(tbuf));
        c->draw_text_centered(cx, cy - 22.0f, 4.8f, text, tbuf);

        char sub[96];
        if (st->mode == TimerMode::Pomodoro) {
            std::snprintf(sub, sizeof(sub), "%s   Sessions: %d",
                          st->running ? "Running" : "Paused", st->pomo_sessions);
        } else {
            std::snprintf(sub, sizeof(sub), "%s   UDP: timer=600",
                          st->running ? "Running" : "Paused");
        }
        c->draw_text_centered(cx, cy + radius * 0.36f, 1.25f, muted, sub);

        const char* footer = "Enter/Space: Start-Pause  |  Bksp: Reset  |  M: Mode";
        float fw = text_w(footer, 1.15f) + 32.0f;
        float fy = cy + radius + 36.0f;
        c->rect(cx - fw * 0.5f, fy - 8.0f, fw, 28.0f, card_bg);
        c->rect_outline(cx - fw * 0.5f, fy - 8.0f, fw, 28.0f, 1.0f, border);
        c->draw_text_centered(cx, fy + 1.0f, 1.15f, muted, footer);
    }
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "Timer HUD (Speedrun / Pomodoro / Countdown)",
    "Clean Speedrun split timer, Pomodoro ring & Countdown via hotkeys or UDP",
    true,  // prefers_transparent
    false, // supports_zoom
    false, // supports_orbit
    false, // needs_audio
    timer_create,
    timer_destroy,
    timer_render,
    timer_command,
    nullptr,
    nullptr,
    "Speedrun | Pomodoro | Countdown"
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

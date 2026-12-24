#include "voams_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace {

constexpr float TAU_F = 6.28318530718f;

struct Confetti {
    float x, y;
    float vx, vy;
    float size;
    float life;
    float max_life;
    VoamsColor color;
};

struct AlertEvent {
    std::string kind;   // FOLLOW, SUB, DONO, RAID, ALERT
    std::string title;
    std::string message;
    VoamsColor accent;
};

struct ChatMessage {
    std::string user;
    std::string text;
    VoamsColor user_col;
    float age = 0.0f;
};

struct StreamAlertState {
    std::deque<AlertEvent> queue;
    bool active = false;
    AlertEvent current{};
    float alert_timer = 0.0f;
    float alert_duration = 5.0f;

    std::vector<Confetti> confetti;
    std::deque<ChatMessage> chat;
    uint32_t rng = 0x1337BEEFu;
    int demo_idx = 0;

    float rand01() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<float>(rng & 0xFFFFu) / 65535.0f;
    }

    VoamsColor color_for_kind(const std::string& k) {
        if (k == "SUB")    return voams_rgba(0.68f, 0.35f, 1.0f, 1.0f);
        if (k == "DONO")   return voams_rgba(1.0f, 0.78f, 0.22f, 1.0f);
        if (k == "RAID")   return voams_rgba(1.0f, 0.30f, 0.55f, 1.0f);
        if (k == "FOLLOW") return voams_rgba(0.22f, 0.92f, 1.0f, 1.0f);
        return voams_rgba(0.28f, 1.0f, 0.68f, 1.0f);
    }

    void spawn_confetti(float cx, float cy, VoamsColor primary) {
        VoamsColor palette[4] = {
            primary,
            voams_rgba(0.25f, 0.92f, 1.0f, 1.0f),
            voams_rgba(1.0f, 0.35f, 0.75f, 1.0f),
            voams_rgba(1.0f, 0.85f, 0.25f, 1.0f)
        };
        for (int i = 0; i < 90; ++i) {
            float ang = rand01() * TAU_F;
            float spd = 140.0f + rand01() * 440.0f;
            Confetti p{};
            p.x = cx + (rand01() - 0.5f) * 260.0f;
            p.y = cy + (rand01() - 0.5f) * 40.0f;
            p.vx = std::cos(ang) * spd;
            p.vy = std::sin(ang) * spd - 180.0f;
            p.size = 4.0f + rand01() * 6.0f;
            p.max_life = 1.6f + rand01() * 1.8f;
            p.life = p.max_life;
            p.color = palette[i % 4];
            confetti.push_back(p);
        }
    }

    void push_alert(const std::string& raw) {
        // Format: TYPE|TITLE|MESSAGE   (or plain text)
        AlertEvent ev{};
        size_t p1 = raw.find('|');
        if (p1 == std::string::npos) {
            ev.kind = "ALERT";
            ev.title = raw.empty() ? "NEW ALERT!" : raw;
            ev.message = "Triggered live over UDP :9876";
        } else {
            ev.kind = raw.substr(0, p1);
            size_t p2 = raw.find('|', p1 + 1);
            if (p2 == std::string::npos) {
                ev.title = raw.substr(p1 + 1);
                ev.message = "";
            } else {
                ev.title = raw.substr(p1 + 1, p2 - p1 - 1);
                ev.message = raw.substr(p2 + 1);
            }
        }
        for (char& ch : ev.kind) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        ev.accent = color_for_kind(ev.kind);
        queue.push_back(std::move(ev));
    }

    void push_chat(const std::string& raw) {
        ChatMessage m{};
        size_t sep = raw.find(':');
        if (sep != std::string::npos && sep < 28) {
            m.user = raw.substr(0, sep);
            m.text = raw.substr(sep + 1);
            while (!m.text.empty() && m.text[0] == ' ') m.text.erase(m.text.begin());
        } else {
            m.user = "STREAM";
            m.text = raw;
        }
        static const VoamsColor cols[5] = {
            voams_rgba(0.30f, 0.92f, 1.0f, 1.0f),
            voams_rgba(1.0f, 0.42f, 0.78f, 1.0f),
            voams_rgba(0.35f, 1.0f, 0.65f, 1.0f),
            voams_rgba(1.0f, 0.80f, 0.28f, 1.0f),
            voams_rgba(0.75f, 0.55f, 1.0f, 1.0f)
        };
        m.user_col = cols[(chat.size() + m.user.size()) % 5];
        chat.push_back(std::move(m));
        while (chat.size() > 7) chat.pop_front();
    }

    void fire_demo() {
        static const char* DEMOS[4] = {
            "FOLLOW|CyberFox|Welcome to the stream!",
            "SUB|LunaDev|Subscribed for 6 months!",
            "DONO|Alex ($20)|That Black Hole shader is fire!",
            "RAID|SynthCrew|42 raiders just landed!"
        };
        static const char* CHATS[4] = {
            "CyberFox: Yoo love the custom OpenGL overlay!",
            "LunaDev: Drop the GitHub link pls",
            "Alex: Zoom into the Mandelbrot next!",
            "SynthCrew: RAID HYPE!!"
        };
        push_alert(DEMOS[demo_idx % 4]);
        push_chat(CHATS[demo_idx % 4]);
        ++demo_idx;
    }
};

void* alert_create() {
    auto* st = new StreamAlertState();
    st->push_chat("VOAMS: Ready on UDP :9876 — press Enter for a demo alert or run ./scripts/send_alert.sh");
    return st;
}

void alert_destroy(void* ptr) {
    delete static_cast<StreamAlertState*>(ptr);
}

void alert_command(void* ptr, const char* cmd, const char* arg) {
    auto* st = static_cast<StreamAlertState*>(ptr);
    std::string c = cmd ? cmd : "";
    std::string a = arg ? arg : "";
    if (c == "alert") {
        st->push_alert(a);
    } else if (c == "chat") {
        st->push_chat(a);
    } else if (c == "action" || c == "mode" || c == "demo") {
        st->fire_demo();
    } else if (c == "reset") {
        st->queue.clear();
        st->active = false;
        st->confetti.clear();
        st->chat.clear();
    }
}

void alert_render(void* ptr, const VoamsContext* ctx) {
    auto* st = static_cast<StreamAlertState*>(ptr);
    const VoamsCanvasAPI* c = ctx->canvas;
    const float W = static_cast<float>(ctx->width);
    const float H = static_cast<float>(ctx->height);
    const float dt = ctx->dt;

    if (!ctx->transparent && !ctx->is_overlay) {
        c->rect(0, 0, W, H, voams_rgba(0.015f, 0.020f, 0.034f, 1.0f));
    }

    // Pop next queued alert
    if (!st->active && !st->queue.empty()) {
        st->current = st->queue.front();
        st->queue.pop_front();
        st->active = true;
        st->alert_timer = 0.0f;
        st->spawn_confetti(W * 0.5f, 128.0f, st->current.accent);
    }

    // Update & render active alert banner + expanding shockwave
    if (st->active) {
        st->alert_timer += dt;
        float t = st->alert_timer;
        float dur = st->alert_duration;
        if (t >= dur) {
            st->active = false;
        } else {
            // Smooth ease-out slide-in & ease-in fade-out
            float in_t = std::clamp(t / 0.45f, 0.0f, 1.0f);
            float ease_in = 1.0f - std::pow(1.0f - in_t, 3.0f);
            float out_t = std::clamp((dur - t) / 0.45f, 0.0f, 1.0f);
            float vis = ease_in * out_t;

            float bw = std::min(W - 60.0f, 620.0f);
            float bh = 114.0f;
            float bx = (W - bw) * 0.5f;
            float by = 48.0f - (1.0f - ease_in) * 65.0f;
            VoamsColor acc = st->current.accent;

            // Shockwave ring on arrival
            if (t < 1.1f) {
                float p = t / 1.1f;
                float rr = 40.0f + p * 340.0f;
                c->additive(true);
                c->arc(W * 0.5f, by + bh * 0.5f, rr, 6.0f * (1.0f - p), 0.0f, TAU_F,
                       voams_rgba(acc.r, acc.g, acc.b, (1.0f - p) * 0.75f), 64);
                c->additive(false);
            }

            // Neon banner body
            c->rect(bx, by, bw, bh, voams_rgba(0.03f, 0.045f, 0.085f, 0.88f * vis));
            c->rect_outline(bx, by, bw, bh, 2.5f, voams_rgba(acc.r, acc.g, acc.b, 0.95f * vis));

            // Glowing kind pill badge at top center
            std::string badge = " " + st->current.kind + " ";
            float pill_w = static_cast<float>(badge.size()) * 8.0f * 1.4f + 16.0f;
            c->rect(W * 0.5f - pill_w * 0.5f, by - 14.0f, pill_w, 26.0f,
                    voams_rgba(acc.r, acc.g, acc.b, 0.95f * vis));
            c->draw_text_centered(W * 0.5f, by - 7.0f, 1.4f, voams_rgba(0.02f, 0.03f, 0.06f, vis), badge.c_str());

            // Main alert title & sub-message
            c->draw_text_centered(W * 0.5f, by + 26.0f, 2.6f, voams_rgba(0.96f, 0.99f, 1.0f, vis),
                                  st->current.title.c_str());
            if (!st->current.message.empty()) {
                c->draw_text_centered(W * 0.5f, by + 68.0f, 1.45f,
                                      voams_rgba(acc.r * 0.6f + 0.4f, acc.g * 0.6f + 0.4f, acc.b * 0.6f + 0.4f, vis),
                                      st->current.message.c_str());
            }

            // Bottom countdown progress strip
            float prog = 1.0f - (t / dur);
            c->rect(bx + 3, by + bh - 6.0f, (bw - 6.0f) * prog, 4.0f,
                    voams_rgba(acc.r, acc.g, acc.b, 0.9f * vis));
        }
    }

    // Update & render glowing confetti burst
    if (!st->confetti.empty()) {
        c->additive(true);
        for (size_t i = 0; i < st->confetti.size(); ) {
            auto& p = st->confetti[i];
            p.life -= dt;
            if (p.life <= 0.0f) {
                st->confetti.erase(st->confetti.begin() + static_cast<long>(i));
                continue;
            }
            p.vy += 420.0f * dt; // gravity
            p.vx *= std::exp(-dt * 1.2f);
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            float a = std::clamp(p.life / p.max_life, 0.0f, 1.0f);
            c->rect(p.x - p.size * 0.5f, p.y - p.size * 0.5f, p.size, p.size * 0.65f,
                    voams_rgba(p.color.r, p.color.g, p.color.b, a));
            ++i;
        }
        c->additive(false);
    }

    // Bottom-right sleek live chat feed
    if (!st->chat.empty()) {
        float cw = std::min(W * 0.48f, 520.0f);
        float ch = 30.0f + static_cast<float>(st->chat.size()) * 24.0f;
        float cx = W - cw - 20.0f;
        float cy = H - ch - 20.0f;
        float bg_a = (ctx->transparent || ctx->is_overlay) ? 0.65f : 0.84f;

        c->rect(cx, cy, cw, ch, voams_rgba(0.03f, 0.045f, 0.085f, bg_a));
        c->rect_outline(cx, cy, cw, ch, 1.5f, voams_rgba(0.28f, 0.85f, 1.0f, 0.55f));
        c->draw_text(cx + 12, cy + 8, 1.2f, voams_rgba(0.35f, 0.92f, 1.0f, 0.95f),
                     "LIVE CHAT / EVENTS  (Enter: Demo Alert)");

        float ly = cy + 28.0f;
        for (auto& msg : st->chat) {
            msg.age += dt;
            std::string u = msg.user + ": ";
            float uw = static_cast<float>(u.size()) * 8.0f * 1.25f;
            c->draw_text(cx + 12, ly, 1.25f, msg.user_col, u.c_str());
            std::string body = msg.text;
            size_t max_chars = static_cast<size_t>(std::max(8.0f, (cw - 24.0f - uw) / (8.0f * 1.25f)));
            if (body.size() > max_chars) body = body.substr(0, max_chars - 2) + "..";
            c->draw_text(cx + 12 + uw, ly, 1.25f, voams_rgba(0.92f, 0.95f, 0.98f, 0.95f), body.c_str());
            ly += 24.0f;
        }
    }
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "Stream Alerts & Chat Ticker",
    "Animated neon alerts, confetti, shockwaves & live chat feed via UDP :9876",
    true,  // prefers_transparent
    false, // supports_zoom
    false, // supports_orbit
    false, // needs_audio
    alert_create,
    alert_destroy,
    alert_render,
    alert_command,
    nullptr,
    nullptr,
    "Trigger Demo Alert"
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

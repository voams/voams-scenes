#include "voams_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr float PI_F = 3.14159265358979323846f;
constexpr int NUM_KEYS = 15; // C .. D+1 (9 white + 6 black)

struct KeyDef {
    int semitone;       // 0..14 relative to base C
    bool is_black;
    float white_slot;   // 0..8 for white keys; fractional between white slots for black keys
    const char* note;
    const char* hint;
    int keycode;
    int alt_keycode;    // supports Swiss QWERTZ (Z between T & U) + QWERTY (Y)
};

constexpr KeyDef KEYS[NUM_KEYS] = {
    { 0, false, 0.0f, "C",  "A", 'a', 0   },
    { 1, true,  0.66f,"C#", "W", 'w', 0   },
    { 2, false, 1.0f, "D",  "S", 's', 0   },
    { 3, true,  1.66f,"D#", "E", 'e', 0   },
    { 4, false, 2.0f, "E",  "D", 'd', 0   },
    { 5, false, 3.0f, "F",  "F", 'f', 0   },
    { 6, true,  3.66f,"F#", "T", 't', 0   },
    { 7, false, 4.0f, "G",  "G", 'g', 0   },
    { 8, true,  4.66f,"G#", "Y", 'y', 'z' },
    { 9, false, 5.0f, "A",  "H", 'h', 0   },
    {10, true,  5.66f,"A#", "U", 'u', 0   },
    {11, false, 6.0f, "B",  "J", 'j', 0   },
    {12, false, 7.0f, "C",  "K", 'k', 0   },
    {13, true,  7.66f,"C#", "O", 'o', 0   },
    {14, false, 8.0f, "D",  "L", 'l', 0   },
};

struct RingPulse {
    float x, y;
    float age;
    float max_age;
    VoamsColor col;
};

struct KeyRect {
    float x, y, w, h;
};

struct UiPill {
    float x, y, w, h;
};

struct SynthPadState {
    // Cached audio output handle from render() so on_key/on_mouse can trigger low-latency audio immediately!
    const VoamsAudioOutAPI* audio = nullptr;
    int last_w = 1280;
    int last_h = 720;

    // Settings
    int waveform = VOAMS_WAVE_SAW;
    int octave = 4;
    float volume = 0.72f;
    bool arp_enabled = false;
    float bpm = 122.0f;
    VoamsColor accent = voams_rgba(0.26f, 0.78f, 1.0f, 1.0f);
    std::string wav_path;
    bool wav_loaded = false;

    // Live keyboard & mouse voice state
    std::array<int, NUM_KEYS> key_voice{};
    std::array<float, NUM_KEYS> key_glow{};
    int mouse_held_key = -1;
    int mouse_voice_id = 0;

    // Arpeggiator clock
    float arp_accum = 0.0f;
    int arp_step = 0;

    // Visual rings & layout cache
    std::vector<RingPulse> rings;
    std::array<KeyRect, NUM_KEYS> key_rects{};
    UiPill wave_pills[4]{};
    UiPill oct_down_pill{};
    UiPill oct_up_pill{};
    UiPill arp_pill{};
};

float midi_to_hz(int midi) {
    return 440.0f * std::pow(2.0f, (static_cast<float>(midi) - 69.0f) / 12.0f);
}

VoamsColor note_color(int semitone, VoamsColor accent) {
    float t = static_cast<float>(semitone) / 14.0f;
    // Crisp cyan -> electric azure -> violet -> neon magenta gradient blended with user accent
    float r = std::clamp(0.16f + 0.78f * std::pow(t, 1.35f) * 0.85f + accent.r * 0.25f, 0.12f, 1.0f);
    float g = std::clamp(0.82f * (1.0f - 0.72f * t) + 0.18f * std::sin(t * PI_F) + accent.g * 0.18f, 0.22f, 1.0f);
    float b = std::clamp(0.95f - 0.10f * t + accent.b * 0.15f, 0.55f, 1.0f);
    return voams_rgba(r, g, b, 1.0f);
}

VoamsColor parse_hex(const std::string& v, VoamsColor fb) {
    std::string h = v;
    if (!h.empty() && h[0] == '#') h = h.substr(1);
    if (h.size() != 6) return fb;
    unsigned int rgb = 0;
    if (std::sscanf(h.c_str(), "%x", &rgb) != 1) return fb;
    return voams_rgba(((rgb >> 16) & 0xFF) / 255.0f,
                     ((rgb >> 8) & 0xFF) / 255.0f,
                     (rgb & 0xFF) / 255.0f, 1.0f);
}

void compute_layout(SynthPadState* s, int pw, int ph) {
    float w = static_cast<float>(pw);
    float h = static_cast<float>(ph);

    // Top control strip pills
    float ty = 18.0f;
    float ph_h = 28.0f;
    float x = 24.0f;
    for (int i = 0; i < 4; ++i) {
        s->wave_pills[i] = {x, ty, 64.0f, ph_h};
        x += 70.0f;
    }
    x += 14.0f;
    s->oct_down_pill = {x, ty, 30.0f, ph_h};
    s->oct_up_pill   = {x + 92.0f, ty, 30.0f, ph_h};
    s->arp_pill      = {x + 138.0f, ty, 98.0f, ph_h};

    // Bottom keyboard stage
    float kb_margin = std::max(28.0f, w * 0.08f);
    float kb_w = std::min(w - kb_margin * 2.0f, 960.0f);
    float kb_x = (w - kb_w) * 0.5f;
    float kb_h = std::clamp(h * 0.32f, 150.0f, 250.0f);
    float kb_y = h - kb_h - 28.0f;

    constexpr int WHITE_COUNT = 9;
    float gap = 5.0f;
    float white_w = (kb_w - gap * (WHITE_COUNT - 1)) / static_cast<float>(WHITE_COUNT);
    float black_w = white_w * 0.62f;
    float black_h = kb_h * 0.60f;

    for (int i = 0; i < NUM_KEYS; ++i) {
        if (!KEYS[i].is_black) {
            float slot = KEYS[i].white_slot;
            s->key_rects[i] = {
                kb_x + slot * (white_w + gap),
                kb_y,
                white_w,
                kb_h
            };
        } else {
            float slot = KEYS[i].white_slot;
            float cx = kb_x + slot * (white_w + gap) + white_w * 0.33f;
            s->key_rects[i] = {
                cx - black_w * 0.5f,
                kb_y,
                black_w,
                black_h
            };
        }
    }
}

void spawn_ring(SynthPadState* s, int key_idx) {
    if (key_idx < 0 || key_idx >= NUM_KEYS) return;
    const auto& r = s->key_rects[key_idx];
    float cx = r.x + r.w * 0.5f;
    float cy = std::max(120.0f, r.y - 45.0f);
    if (s->rings.size() > 36) s->rings.erase(s->rings.begin());
    s->rings.push_back({cx, cy, 0.0f, 1.35f, note_color(KEYS[key_idx].semitone, s->accent)});
}

int trigger_note_on(SynthPadState* s, int key_idx, float gain = 0.32f) {
    if (key_idx < 0 || key_idx >= NUM_KEYS) return 0;
    s->key_glow[key_idx] = 1.0f;
    spawn_ring(s, key_idx);
    if (!s->audio) return 0;
    int midi = (s->octave + 1) * 12 + KEYS[key_idx].semitone;
    float freq = midi_to_hz(midi);
    float pan = (static_cast<float>(key_idx) / static_cast<float>(NUM_KEYS - 1)) * 1.2f - 0.6f;
    return s->audio->note_on(s->audio->userdata, s->waveform, freq, gain, pan);
}

void trigger_note_off(SynthPadState* s, int voice_id) {
    if (s->audio && voice_id > 0) {
        s->audio->note_off(s->audio->userdata, voice_id);
    }
}

bool hit_pill(const UiPill& p, float x, float y) {
    return x >= p.x && x <= p.x + p.w && y >= p.y && y <= p.y + p.h;
}

int hit_test_key(const SynthPadState* s, float x, float y) {
    // Check black keys first because they sit on top of white keys!
    for (int i = 0; i < NUM_KEYS; ++i) {
        if (!KEYS[i].is_black) continue;
        const auto& r = s->key_rects[i];
        if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) return i;
    }
    for (int i = 0; i < NUM_KEYS; ++i) {
        if (KEYS[i].is_black) continue;
        const auto& r = s->key_rects[i];
        if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) return i;
    }
    return -1;
}

void* synth_create() {
    auto* s = new SynthPadState();
    compute_layout(s, 1280, 720);
    return s;
}

void synth_destroy(void* state) {
    auto* s = static_cast<SynthPadState*>(state);
    if (s && s->audio) {
        s->audio->stop_all(s->audio->userdata);
    }
    delete s;
}

void synth_on_command(void* state, const char* cmd, const char* arg) {
    auto* s = static_cast<SynthPadState*>(state);
    if (!s || !cmd) return;
    std::string c(cmd);
    std::string a(arg ? arg : "");

    if (c == "mode") {
        s->waveform = (s->waveform + 1) % 4;
    } else if (c == "action") {
        s->arp_enabled = !s->arp_enabled;
        s->arp_accum = 0.0f;
    } else if (c == "reset") {
        s->arp_enabled = false;
        s->octave = 4;
        if (s->audio) s->audio->stop_all(s->audio->userdata);
        s->key_voice.fill(0);
    } else if (c == "set") {
        size_t eq = a.find('=');
        if (eq == std::string::npos) return;
        std::string k = a.substr(0, eq);
        std::string v = a.substr(eq + 1);
        if (k == "waveform") {
            s->waveform = std::clamp(std::atoi(v.c_str()), 0, 3);
        } else if (k == "octave") {
            s->octave = std::clamp(std::atoi(v.c_str()), 2, 6);
        } else if (k == "volume") {
            s->volume = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.0f, 1.3f);
            if (s->audio) s->audio->set_master_volume(s->audio->userdata, s->volume);
        } else if (k == "arpeggiator") {
            s->arp_enabled = (v == "1" || v == "true" || v == "on");
        } else if (k == "bpm") {
            s->bpm = std::clamp(static_cast<float>(std::atof(v.c_str())), 60.0f, 220.0f);
        } else if (k == "accent_color") {
            s->accent = parse_hex(v, s->accent);
        } else if (k == "wav_file") {
            s->wav_path = v;
            s->wav_loaded = false;
            if (s->audio) {
                if (v.empty()) s->audio->stop_wav(s->audio->userdata);
                else s->wav_loaded = s->audio->play_wav(s->audio->userdata, v.c_str(), true, 0.75f);
            }
        }
    }
}

bool synth_on_key(void* state, int keycode, bool pressed, bool repeat, uint32_t /*mods*/) {
    auto* s = static_cast<SynthPadState*>(state);
    if (!s) return false;

    // 1. Chromatic playable keyboard keys
    for (int i = 0; i < NUM_KEYS; ++i) {
        if (keycode == KEYS[i].keycode || (KEYS[i].alt_keycode != 0 && keycode == KEYS[i].alt_keycode)) {
            if (pressed) {
                if (!repeat && s->key_voice[i] == 0) {
                    s->key_voice[i] = trigger_note_on(s, i, 0.34f);
                }
            } else {
                if (s->key_voice[i] != 0) {
                    trigger_note_off(s, s->key_voice[i]);
                    s->key_voice[i] = 0;
                }
            }
            return true;
        }
    }

    if (!pressed || repeat) return false;

    // 2. Octave shift: Up/Down arrows or ',' / '.'
    constexpr int KEY_DOWN = 0x40000051; // SDLK_DOWN
    constexpr int KEY_UP   = 0x40000052; // SDLK_UP
    if (keycode == KEY_UP || keycode == '.') {
        s->octave = std::min(6, s->octave + 1);
        return true;
    }
    if (keycode == KEY_DOWN || keycode == ',') {
        s->octave = std::max(2, s->octave - 1);
        return true;
    }

    // 3. Return toggles Arpeggiator
    if (keycode == 13 || keycode == 0x40000058) {
        s->arp_enabled = !s->arp_enabled;
        s->arp_accum = 0.0f;
        return true;
    }

    // 4. 'm' cycles oscillator waveform
    if (keycode == 'm') {
        s->waveform = (s->waveform + 1) % 4;
        return true;
    }

    return false;
}

bool synth_on_mouse(void* state, int button, bool pressed, float x, float y, float wheel_y) {
    auto* s = static_cast<SynthPadState*>(state);
    if (!s) return false;

    // Scroll wheel shifts octave
    if (button == 0 && std::fabs(wheel_y) > 0.01f) {
        if (wheel_y > 0.0f) s->octave = std::min(6, s->octave + 1);
        else s->octave = std::max(2, s->octave - 1);
        return true;
    }

    if (button != 1) return false;

    if (!pressed) {
        if (s->mouse_held_key >= 0) {
            trigger_note_off(s, s->mouse_voice_id);
            s->mouse_held_key = -1;
            s->mouse_voice_id = 0;
            return true;
        }
        return false;
    }

    // Check top toolbar pills
    for (int i = 0; i < 4; ++i) {
        if (hit_pill(s->wave_pills[i], x, y)) {
            s->waveform = i;
            return true;
        }
    }
    if (hit_pill(s->oct_down_pill, x, y)) {
        s->octave = std::max(2, s->octave - 1);
        return true;
    }
    if (hit_pill(s->oct_up_pill, x, y)) {
        s->octave = std::min(6, s->octave + 1);
        return true;
    }
    if (hit_pill(s->arp_pill, x, y)) {
        s->arp_enabled = !s->arp_enabled;
        s->arp_accum = 0.0f;
        return true;
    }

    // Check piano keys
    int hit = hit_test_key(s, x, y);
    if (hit >= 0) {
        if (s->mouse_voice_id != 0) trigger_note_off(s, s->mouse_voice_id);
        s->mouse_held_key = hit;
        s->mouse_voice_id = trigger_note_on(s, hit, 0.36f);
        return true;
    }

    return false;
}

void synth_render(void* state, const VoamsContext* ctx) {
    auto* s = static_cast<SynthPadState*>(state);
    if (!s || !ctx || !ctx->canvas) return;
    const auto* c = ctx->canvas;

    // Cache audio API pointer & apply volume/wav lazily
    if (ctx->audio_out && s->audio != ctx->audio_out) {
        s->audio = ctx->audio_out;
        s->audio->set_master_volume(s->audio->userdata, s->volume);
        if (!s->wav_path.empty() && !s->wav_loaded) {
            s->wav_loaded = s->audio->play_wav(s->audio->userdata, s->wav_path.c_str(), true, 0.75f);
        }
    }

    if (ctx->width != s->last_w || ctx->height != s->last_h) {
        s->last_w = ctx->width;
        s->last_h = ctx->height;
    }
    compute_layout(s, ctx->width, ctx->height);

    const float w = static_cast<float>(ctx->width);
    const float h = static_cast<float>(ctx->height);
    const float dt = std::clamp(ctx->dt, 0.0001f, 0.05f);
    const bool silent_preview = (!s->audio || !s->audio->available(s->audio->userdata));

    // Step optional Arpeggiator
    static constexpr int ARP_PATTERN[8] = {0, 4, 7, 11, 12, 11, 7, 4}; // Cmaj7 lush shimmer
    if (s->arp_enabled && !ctx->paused) {
        float step_sec = 60.0f / (s->bpm * 2.0f); // eighth notes
        s->arp_accum += dt;
        if (s->arp_accum >= step_sec) {
            s->arp_accum -= step_sec;
            int kidx = ARP_PATTERN[s->arp_step & 7];
            s->arp_step = (s->arp_step + 1) & 7;
            s->key_glow[kidx] = 1.0f;
            spawn_ring(s, kidx);
            if (s->audio) {
                int midi = (s->octave + 1) * 12 + KEYS[kidx].semitone;
                float pan = (static_cast<float>(kidx) / static_cast<float>(NUM_KEYS - 1)) * 1.1f - 0.55f;
                s->audio->play_tone(s->audio->userdata, s->waveform, midi_to_hz(midi),
                                    step_sec * 0.85f, 0.28f, pan);
            }
        }
    }

    // In headless/screenshot preview mode, gently animate a Cmaj7 chord showcase
    if (silent_preview) {
        s->key_glow[0]  = 0.92f;
        s->key_glow[4]  = 0.86f;
        s->key_glow[7]  = 0.95f;
        s->key_glow[11] = 0.82f;
        if (s->rings.empty()) {
            spawn_ring(s, 0);
            spawn_ring(s, 4);
            spawn_ring(s, 7);
            spawn_ring(s, 11);
            for (size_t i = 0; i < s->rings.size(); ++i) {
                s->rings[i].age = 0.18f + static_cast<float>(i) * 0.22f;
            }
        }
    }

    // Update glow decay & shockwave rings
    for (int i = 0; i < NUM_KEYS; ++i) {
        bool held = (s->key_voice[i] != 0) || (s->mouse_held_key == i);
        if (held) {
            s->key_glow[i] = 1.0f;
        } else if (!silent_preview) {
            s->key_glow[i] = std::max(0.0f, s->key_glow[i] - dt * 2.8f);
        }
    }
    for (auto it = s->rings.begin(); it != s->rings.end();) {
        it->age += dt;
        if (it->age >= it->max_age) it = s->rings.erase(it);
        else ++it;
    }

    // 1. Background stage
    if (!ctx->transparent) {
        c->clear_screen(voams_rgba(0.032f, 0.038f, 0.056f, 1.0f));
        // Subtle studio grid
        VoamsColor grid = voams_rgba(0.14f, 0.20f, 0.30f, 0.14f);
        for (float gx = 0.0f; gx < w; gx += 48.0f) c->draw_line(gx, 0.0f, gx, h, 1.0f, grid);
        for (float gy = 0.0f; gy < h; gy += 48.0f) c->draw_line(0.0f, gy, w, gy, 1.0f, grid);
    }

    float kb_top = s->key_rects[0].y;
    float stage_top = 64.0f;
    float stage_bot = kb_top - 22.0f;
    float stage_mid = (stage_top + stage_bot) * 0.5f;
    float stage_h   = std::max(80.0f, stage_bot - stage_top);

    // 2. Harmonic shockwave rings behind waveform
    c->additive(true);
    for (const auto& rp : s->rings) {
        float t = std::clamp(rp.age / rp.max_age, 0.0f, 1.0f);
        float rad = 18.0f + t * stage_h * 0.95f;
        float a = (1.0f - t) * (1.0f - t) * 0.55f;
        c->arc(rp.x, rp.y, rad, 2.2f, 0.0f, 2.0f * PI_F, voams_rgba(rp.col.r, rp.col.g, rp.col.b, a), 56);
    }

    // 3. Direct Audio-to-FFT Loopback Spectrum Bars
    float bar_area_w = std::min(w - 80.0f, 960.0f);
    float bar_x0 = (w - bar_area_w) * 0.5f;
    constexpr int BARS = 64;
    float bar_step = bar_area_w / static_cast<float>(BARS);
    float bar_w = std::max(3.0f, bar_step * 0.58f);
    for (int i = 0; i < BARS; ++i) {
        int bin = (i * std::max(1, ctx->audio_bins - 1)) / BARS;
        float mag = (ctx->spectrum && !silent_preview) ? ctx->spectrum[bin] : 0.0f;
        if (silent_preview) {
            float f = static_cast<float>(i) / static_cast<float>(BARS);
            mag = 0.14f + 0.52f * std::exp(-std::pow((f - 0.18f) * 9.0f, 2.0f))
                        + 0.42f * std::exp(-std::pow((f - 0.34f) * 11.0f, 2.0f))
                        + 0.36f * std::exp(-std::pow((f - 0.52f) * 12.0f, 2.0f))
                        + 0.24f * std::exp(-std::pow((f - 0.72f) * 14.0f, 2.0f));
        }
        float bh = std::max(3.0f, mag * stage_h * 0.78f);
        VoamsColor bc = note_color((i * 14) / BARS, s->accent);
        float bx = bar_x0 + static_cast<float>(i) * bar_step + (bar_step - bar_w) * 0.5f;
        c->rect(bx, stage_bot - bh, bar_w, bh, voams_rgba(bc.r, bc.g, bc.b, 0.34f + mag * 0.45f));
    }

    // 4. Live Dual-Glow Oscilloscope Ribbon (zero-latency PCM from SDL_AudioStream!)
    constexpr int WAVE_PTS = 160;
    float pts[WAVE_PTS * 2];
    for (int i = 0; i < WAVE_PTS; ++i) {
        float u = static_cast<float>(i) / static_cast<float>(WAVE_PTS - 1);
        int wi = (i * std::max(1, ctx->audio_bins - 1)) / WAVE_PTS;
        float sample = (ctx->waveform && !silent_preview) ? ctx->waveform[wi] : 0.0f;
        if (silent_preview) {
            float phs = u * 4.0f * PI_F + ctx->time * 2.2f;
            float env = std::sin(u * PI_F);
            sample = (0.50f * std::sin(phs) + 0.30f * std::sin(phs * 1.25f) + 0.22f * std::sin(phs * 1.5f)) * env;
        }
        pts[i * 2 + 0] = bar_x0 + u * bar_area_w;
        pts[i * 2 + 1] = stage_mid - sample * (stage_h * 0.38f);
    }
    c->draw_polyline(pts, WAVE_PTS, 5.5f, voams_rgba(s->accent.r, s->accent.g, s->accent.b, 0.26f), false);
    c->draw_polyline(pts, WAVE_PTS, 2.2f, voams_rgba(0.92f, 0.97f, 1.0f, 0.94f), false);
    c->additive(false);

    // 5. Top Studio Control Bar
    static const char* WAVE_NAMES[4] = {"SINE", "TRI", "SAW", "SQR"};
    for (int i = 0; i < 4; ++i) {
        bool act = (s->waveform == i);
        const auto& p = s->wave_pills[i];
        c->rect(p.x, p.y, p.w, p.h, act
            ? voams_rgba(s->accent.r, s->accent.g, s->accent.b, 0.26f)
            : voams_rgba(0.08f, 0.10f, 0.14f, 0.85f));
        c->rect_outline(p.x, p.y, p.w, p.h, 1.0f, act
            ? voams_rgba(s->accent.r, s->accent.g, s->accent.b, 0.95f)
            : voams_rgba(0.24f, 0.28f, 0.36f, 0.75f));
        c->draw_text_centered(p.x + p.w * 0.5f, p.y + 9.0f, 1.15f,
                              act ? voams_rgba(0.96f, 0.99f, 1.0f, 1.0f) : voams_rgba(0.62f, 0.68f, 0.78f, 1.0f),
                              WAVE_NAMES[i]);
    }

    // Octave selector [- OCT 4 +]
    auto draw_small_btn = [&](const UiPill& p, const char* lbl) {
        c->rect(p.x, p.y, p.w, p.h, voams_rgba(0.08f, 0.10f, 0.14f, 0.85f));
        c->rect_outline(p.x, p.y, p.w, p.h, 1.0f, voams_rgba(0.24f, 0.28f, 0.36f, 0.75f));
        c->draw_text_centered(p.x + p.w * 0.5f, p.y + 9.0f, 1.25f, voams_rgba(0.86f, 0.90f, 0.96f, 1.0f), lbl);
    };
    draw_small_btn(s->oct_down_pill, "-");
    draw_small_btn(s->oct_up_pill, "+");
    char oct_buf[24];
    std::snprintf(oct_buf, sizeof(oct_buf), "OCT %d", s->octave);
    c->draw_text_centered(s->oct_down_pill.x + 61.0f, s->oct_down_pill.y + 9.0f, 1.15f,
                          voams_rgba(0.84f, 0.90f, 0.96f, 1.0f), oct_buf);

    // ARP toggle pill
    {
        const auto& p = s->arp_pill;
        c->rect(p.x, p.y, p.w, p.h, s->arp_enabled
            ? voams_rgba(0.24f, 0.85f, 0.54f, 0.24f)
            : voams_rgba(0.08f, 0.10f, 0.14f, 0.85f));
        c->rect_outline(p.x, p.y, p.w, p.h, 1.0f, s->arp_enabled
            ? voams_rgba(0.32f, 0.94f, 0.62f, 0.95f)
            : voams_rgba(0.24f, 0.28f, 0.36f, 0.75f));
        c->draw_text_centered(p.x + p.w * 0.5f, p.y + 9.0f, 1.15f,
                              s->arp_enabled ? voams_rgba(0.76f, 1.0f, 0.86f, 1.0f) : voams_rgba(0.62f, 0.68f, 0.78f, 1.0f),
                              s->arp_enabled ? "ARP: ON" : "ARP: OFF");
    }

    // Subtle right-side play hint
    const char* hint = "Play: A-L / Click Keys   Octave: Up/Down   Arp: Enter";
    float hint_w = static_cast<float>(std::strlen(hint)) * 8.0f * 1.05f;
    if (w - hint_w - 24.0f > s->arp_pill.x + s->arp_pill.w + 18.0f) {
        c->draw_text(w - hint_w - 24.0f, 26.0f, 1.05f, voams_rgba(0.50f, 0.56f, 0.66f, 0.90f), hint);
    }

    // 6. Draw White Piano Keys first, then Black Piano Keys on top
    for (int pass = 0; pass < 2; ++pass) {
        bool want_black = (pass == 1);
        for (int i = 0; i < NUM_KEYS; ++i) {
            if (KEYS[i].is_black != want_black) continue;
            const auto& r = s->key_rects[i];
            float g = s->key_glow[i];
            VoamsColor nc = note_color(KEYS[i].semitone, s->accent);

            if (!want_black) {
                VoamsColor fill = voams_rgba(
                    0.09f + g * (nc.r * 0.55f),
                    0.11f + g * (nc.g * 0.55f),
                    0.15f + g * (nc.b * 0.55f),
                    0.92f);
                c->rect(r.x, r.y, r.w, r.h, fill);
                // Top glowing accent strip
                c->rect(r.x, r.y, r.w, 4.0f, voams_rgba(nc.r, nc.g, nc.b, 0.35f + g * 0.65f));
                c->rect_outline(r.x, r.y, r.w, r.h, g > 0.2f ? 2.0f : 1.0f,
                                g > 0.2f ? voams_rgba(nc.r, nc.g, nc.b, 0.95f) : voams_rgba(0.24f, 0.30f, 0.40f, 0.85f));

                char nbuf[16];
                int note_oct = s->octave + (KEYS[i].semitone >= 12 ? 1 : 0);
                std::snprintf(nbuf, sizeof(nbuf), "%s%d", KEYS[i].note, note_oct);
                c->draw_text_centered(r.x + r.w * 0.5f, r.y + r.h - 46.0f, 1.35f,
                                      g > 0.3f ? voams_rgba(1.0f, 1.0f, 1.0f, 1.0f) : voams_rgba(0.78f, 0.84f, 0.92f, 0.92f),
                                      nbuf);
                c->draw_text_centered(r.x + r.w * 0.5f, r.y + r.h - 22.0f, 1.1f,
                                      voams_rgba(0.46f, 0.54f, 0.66f, 0.90f), KEYS[i].hint);
            } else {
                VoamsColor fill = voams_rgba(
                    0.04f + g * (nc.r * 0.65f),
                    0.05f + g * (nc.g * 0.65f),
                    0.07f + g * (nc.b * 0.65f),
                    0.98f);
                c->rect(r.x, r.y, r.w, r.h, fill);
                c->rect(r.x, r.y, r.w, 3.0f, voams_rgba(nc.r, nc.g, nc.b, 0.45f + g * 0.55f));
                c->rect_outline(r.x, r.y, r.w, r.h, g > 0.2f ? 2.0f : 1.0f,
                                g > 0.2f ? voams_rgba(nc.r, nc.g, nc.b, 1.0f) : voams_rgba(0.20f, 0.25f, 0.34f, 0.90f));
                c->draw_text_centered(r.x + r.w * 0.5f, r.y + r.h - 38.0f, 1.05f,
                                      g > 0.3f ? voams_rgba(1.0f, 1.0f, 1.0f, 1.0f) : voams_rgba(0.72f, 0.78f, 0.88f, 0.92f),
                                      KEYS[i].note);
                c->draw_text_centered(r.x + r.w * 0.5f, r.y + r.h - 19.0f, 1.0f,
                                      voams_rgba(0.46f, 0.54f, 0.66f, 0.90f), KEYS[i].hint);
            }
        }
    }
}

const VoamsSceneDescriptor DESCRIPTOR = {
    VOAMS_SCENE_API_VERSION,
    "Neon Synth Pad (SDL3 Polyphonic Audio)",
    "Interactive 16-voice polyphonic synthesizer keyboard & clickable pads with direct audio-to-FFT loopback",
    false, // prefers_transparent
    false, // supports_zoom
    false, // supports_orbit
    false, // needs_audio (generates its own sound and feeds FFT directly!)
    synth_create,
    synth_destroy,
    synth_render,
    synth_on_command,
    synth_on_key,
    synth_on_mouse,
    "Sine | Triangle | Sawtooth | Square"
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESCRIPTOR;
}

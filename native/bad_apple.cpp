#include "phos_scene.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

constexpr int FRAME_W = 480;
constexpr int FRAME_H = 360;
constexpr size_t FRAME_BYTES = static_cast<size_t>(FRAME_W) * static_cast<size_t>(FRAME_H);
constexpr float PI_F = 3.14159265359f;
constexpr float TAU_F = 6.28318530718f;

enum class RenderStyle {
    ClassicBW = 0,
    TransparentSilhouette = 1,
    AsciiArt = 2,
    EdgeOutline = 3,
};

// Lightweight 2D SDF helpers for crisp monochrome Bad Apple silhouette art
inline float sd_circle(float px, float py, float r) {
    return std::hypot(px, py) - r;
}

inline float sd_box(float px, float py, float bx, float by) {
    float dx = std::fabs(px) - bx;
    float dy = std::fabs(py) - by;
    return std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f);
}

inline float sd_segment(float px, float py, float ax, float ay, float bx, float by) {
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = denom > 1e-6f ? std::clamp((pax * bax + pay * bay) / denom, 0.0f, 1.0f) : 0.0f;
    return std::hypot(pax - bax * h, pay - bay * h);
}

inline float smin(float a, float b, float k) {
    float h = std::clamp(0.5f + 0.5f * (b - a) / k, 0.0f, 1.0f);
    return b * (1.0f - h) + a * h - k * h * (1.0f - h);
}

inline float smoothstep_f(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float sd_star5(float px, float py, float r, float rf) {
    // 5-pointed star SDF
    float a = std::atan2(py, px) + PI_F * 0.5f;
    float an = TAU_F / 5.0f;
    float sector = std::fmod(a + TAU_F * 2.0f, an) - an * 0.5f;
    float rad = std::hypot(px, py);
    float sx = std::fabs(rad * std::sin(sector));
    float sy = rad * std::cos(sector);
    float ax = 0.0f, ay = r;
    float bx = r * rf * std::sin(an * 0.5f), by = r * rf * std::cos(an * 0.5f);
    float d = sd_segment(sx, sy, ax, ay, bx, by);
    float cross = (bx - ax) * (sy - ay) - (by - ay) * (sx - ax);
    return cross > 0.0f ? -d : d;
}

inline float sd_apple(float px, float py) {
    // Iconic Bad Apple silhouette: symmetrical plump lobes, clean stem & angled leaf
    float lx = std::fabs(px);
    float upper = sd_circle(lx - 0.145f, py + 0.04f, 0.295f);
    float lower = sd_circle(lx - 0.095f, py - 0.17f, 0.235f);
    float body = smin(upper, lower, 0.14f);
    // Clean centered top stem dimple & gentle bottom indent (Y is downward)
    float top_cut = sd_circle(px, py + 0.37f, 0.125f);
    float bot_cut = sd_circle(px, py - 0.45f, 0.105f);
    body = std::max(body, -top_cut);
    body = std::max(body, -bot_cut);
    // Curved stem rising cleanly out of top dimple
    float stem = sd_segment(px, py, 0.0f, -0.24f, 0.055f, -0.49f) - 0.022f;
    // Crisp tilted leaf to the right of the stem (clear of the apple lobe)
    float lpx = (px - 0.18f) * 0.80f + (py + 0.43f) * 0.60f;
    float lpy = -(px - 0.18f) * 0.60f + (py + 0.43f) * 0.80f;
    float leaf = std::max(sd_circle(lpx, lpy - 0.095f, 0.155f), sd_circle(lpx, lpy + 0.095f, 0.155f));
    return std::min({body, stem, leaf});
}

void parse_hex_color(const std::string& raw, uint8_t out[3]) {
    std::string h = raw;
    if (!h.empty() && h[0] == '#') h = h.substr(1);
    if (h.size() != 6) return;
    char* end = nullptr;
    unsigned long v = std::strtoul(h.c_str(), &end, 16);
    if (!end || *end != '\0') return;
    out[0] = static_cast<uint8_t>((v >> 16) & 0xFF);
    out[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    out[2] = static_cast<uint8_t>(v & 0xFF);
}

struct BadAppleState {
    RenderStyle style = RenderStyle::ClassicBW;
    float threshold = 0.50f;
    bool hard_bw = true;
    bool invert = false;
    bool play_audio = true;
    uint8_t tint[3] = {255, 255, 255};

    std::string video_path;
    bool video_active = false;
    bool auto_checked = false;

    double anim_time = 0.0;
    std::atomic<float> speed_atomic{1.0f};
    std::atomic<bool> paused_atomic{false};
    std::atomic<bool> stop_flag{false};

    pid_t ffmpeg_pid = -1;
    std::atomic<pid_t> ffplay_pid{-1};
    int pipe_fd = -1;
    std::thread reader_thread;

    std::mutex frame_mtx;
    std::vector<uint8_t> video_gray;
    bool has_video_frame = false;

    std::vector<uint8_t> work_gray;
    std::vector<uint8_t> rgba;

    BadAppleState() : video_gray(FRAME_BYTES, 0), work_gray(FRAME_BYTES, 0), rgba(FRAME_BYTES * 4, 0) {}

    ~BadAppleState() {
        stop_video();
    }

    void stop_video() {
        stop_flag.store(true);
        paused_atomic.store(false);
        if (pipe_fd >= 0) {
            ::close(pipe_fd);
            pipe_fd = -1;
        }
        if (ffmpeg_pid > 0) {
            ::kill(ffmpeg_pid, SIGCONT);
            ::kill(ffmpeg_pid, SIGTERM);
            ::waitpid(ffmpeg_pid, nullptr, 0);
            ffmpeg_pid = -1;
        }
        if (reader_thread.joinable()) {
            reader_thread.join();
        }
        pid_t apid = ffplay_pid.exchange(-1);
        if (apid > 0) {
            ::kill(apid, SIGCONT);
            ::kill(apid, SIGTERM);
            ::waitpid(apid, nullptr, 0);
        }
        video_active = false;
        has_video_frame = false;
    }

    static bool is_offscreen() {
        const char* drv = std::getenv("SDL_VIDEODRIVER");
        return drv && std::strcmp(drv, "offscreen") == 0;
    }

    bool start_video(const std::string& path) {
        stop_video();
        if (path.empty()) {
            video_path.clear();
            return false;
        }
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || !std::filesystem::is_regular_file(path, ec)) {
            return false;
        }

        int fds[2];
        if (::pipe(fds) != 0) return false;

        pid_t pid = ::fork();
        if (pid < 0) {
            ::close(fds[0]);
            ::close(fds[1]);
            return false;
        }
        if (pid == 0) {
            ::dup2(fds[1], STDOUT_FILENO);
            ::close(fds[0]);
            ::close(fds[1]);
            std::string vf = "scale=" + std::to_string(FRAME_W) + ":" + std::to_string(FRAME_H) +
                             ":force_original_aspect_ratio=decrease,pad=" +
                             std::to_string(FRAME_W) + ":" + std::to_string(FRAME_H) +
                             ":(ow-iw)/2:(oh-ih)/2:black,fps=30";
            const char* argv[] = {
                "ffmpeg", "-nostdin", "-loglevel", "error",
                "-stream_loop", "-1",
                "-i", path.c_str(),
                "-vf", vf.c_str(),
                "-f", "rawvideo", "-pix_fmt", "gray", "-",
                nullptr
            };
            ::execvp("ffmpeg", const_cast<char* const*>(argv));
            _exit(127);
        }

        ::close(fds[1]);
        ffmpeg_pid = pid;
        pipe_fd = fds[0];
        video_path = path;
        video_active = true;
        stop_flag.store(false);
        paused_atomic.store(false);

        const bool want_audio = play_audio && !is_offscreen();
        reader_thread = std::thread([this, path, want_audio]() {
            std::vector<uint8_t> tmp(FRAME_BYTES);
            using clock = std::chrono::steady_clock;
            bool started = false;
            auto next_tick = clock::now();

            while (!stop_flag.load()) {
                if (paused_atomic.load()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    next_tick = clock::now();
                    continue;
                }
                size_t got = 0;
                while (got < FRAME_BYTES && !stop_flag.load()) {
                    ssize_t n = ::read(pipe_fd, tmp.data() + got, FRAME_BYTES - got);
                    if (n <= 0) {
                        stop_flag.store(true);
                        break;
                    }
                    got += static_cast<size_t>(n);
                }
                if (got == FRAME_BYTES) {
                    if (!started) {
                        started = true;
                        next_tick = clock::now();
                        if (want_audio) {
                            start_audio_proc(path);
                        }
                    }
                    std::lock_guard<std::mutex> lk(frame_mtx);
                    video_gray.swap(tmp);
                    has_video_frame = true;
                }
                float spd = std::clamp(speed_atomic.load(), 0.25f, 4.0f);
                auto interval = std::chrono::microseconds(static_cast<int>(1000000.0 / (30.0 * spd)));
                next_tick += interval;
                auto now = clock::now();
                if (next_tick > now) {
                    std::this_thread::sleep_until(next_tick);
                } else {
                    next_tick = now;
                }
            }
        });
        return true;
    }

    void start_audio_proc(const std::string& path) {
        if (is_offscreen()) return;
        pid_t old = ffplay_pid.exchange(-1);
        if (old > 0) {
            ::kill(old, SIGCONT);
            ::kill(old, SIGTERM);
            ::waitpid(old, nullptr, 0);
        }
        if (path.empty()) return;
        pid_t pid = ::fork();
        if (pid == 0) {
            const char* argv[] = {
                "ffplay", "-nodisp", "-loglevel", "quiet", "-loop", "0", path.c_str(), nullptr
            };
            ::execvp("ffplay", const_cast<char* const*>(argv));
            _exit(127);
        }
        if (pid > 0) ffplay_pid.store(pid);
    }

    void toggle_pause() {
        bool p = !paused_atomic.load();
        paused_atomic.store(p);
        pid_t apid = ffplay_pid.load();
        if (apid > 0) {
            ::kill(apid, p ? SIGSTOP : SIGCONT);
        }
    }

    void try_auto_discover_video() {
        if (auto_checked || !video_path.empty()) return;
        auto_checked = true;
        std::vector<std::filesystem::path> cands = {
            "../phos-scenes/media/bad_apple.mp4",
            "./media/bad_apple.mp4",
        };
        if (const char* home = std::getenv("HOME")) {
            cands.push_back(std::filesystem::path(home) / ".local/share/phos/media/bad_apple.mp4");
            cands.push_back(std::filesystem::path(home) / "Videos/bad_apple.mp4");
        }
        std::error_code ec;
        for (const auto& c : cands) {
            if (std::filesystem::exists(c, ec) && std::filesystem::is_regular_file(c, ec)) {
                start_video(c.string());
                return;
            }
        }
    }

    // Built-in 138 BPM high-contrast monochrome Bad Apple!! tribute animation
    void render_procedural_gray(double t, float beat) {
        constexpr double ACT_DUR = 6.0;
        constexpr double LOOP_DUR = ACT_DUR * 4.0;
        double lt = std::fmod(std::max(0.0, t), LOOP_DUR);
        int act = static_cast<int>(lt / ACT_DUR);
        float u = static_cast<float>((lt - act * ACT_DUR) / ACT_DUR); // 0..1 within act

        // 138 BPM pulse (2.3 beats/sec)
        float bpm_phase = static_cast<float>(std::fmod(t * (138.0 / 60.0), 1.0));
        float pulse = std::exp(-bpm_phase * 5.0f) * 0.045f + beat * 0.055f;

        // Precompute act-specific trig values once per frame
        float apple_ang = std::sin(static_cast<float>(t) * 1.4f) * 0.28f;
        float ca = std::cos(apple_ang), sa = std::sin(apple_ang);
        float yy_ang = static_cast<float>(t) * 1.55f;
        float cyy = std::cos(yy_ang), syy = std::sin(yy_ang);
        float clk_a1 = static_cast<float>(t) * 0.85f;
        float clk_a2 = static_cast<float>(t) * 3.1f;

        // Wipe progress near the end of each act (last 0.65s)
        float wipe = smoothstep_f(0.88f, 1.0f, u);

        const float inv_h = 2.0f / static_cast<float>(FRAME_H);
        const float half_w = static_cast<float>(FRAME_W) * 0.5f;
        const float half_h = static_cast<float>(FRAME_H) * 0.5f;

        for (int y = 0; y < FRAME_H; ++y) {
            float ny = (static_cast<float>(y) - half_h) * inv_h; // -1..1
            uint8_t* row = work_gray.data() + static_cast<size_t>(y) * FRAME_W;

            for (int x = 0; x < FRAME_W; ++x) {
                float nx = (static_cast<float>(x) - half_w) * inv_h; // -1.33..1.33
                float val = 0.0f; // 0 = black, 1 = white

                if (act == 0) {
                    // ACT 1: Falling & Rotating Iconic White Apple Silhouette on Stark Black
                    float drop = -0.18f * (1.0f - smoothstep_f(0.0f, 0.25f, u)) + std::sin(static_cast<float>(t) * 2.3f) * 0.04f;
                    float px = (nx) * ca - (ny - drop) * sa;
                    float py = (nx) * sa + (ny - drop) * ca;
                    float sc = 1.0f / (1.05f + pulse);
                    float d = sd_apple(px * sc, py * sc);
                    val = 1.0f - smoothstep_f(-0.008f, 0.008f, d);

                    // Expanding monochrome beat ring behind apple
                    float rr = std::fmod(static_cast<float>(t) * 0.55f, 1.35f);
                    float ring = std::fabs(std::hypot(nx, ny) - rr) - 0.009f;
                    if (ring < 0.0f) val = 1.0f - val;

                    // Orbiting small silhouette petals/sparks
                    for (int k = 0; k < 5; ++k) {
                        float ka = static_cast<float>(t) * 0.9f + k * (TAU_F / 5.0f);
                        float ox = std::cos(ka) * (0.68f + 0.08f * std::sin(ka * 2.0f));
                        float oy = std::sin(ka) * 0.48f;
                        if (sd_circle(nx - ox, ny - oy, 0.032f + 0.01f * std::sin(ka * 3.0f)) < 0.0f) {
                            val = 1.0f;
                        }
                    }

                    // Circular iris wipe to white background for Act 2
                    if (wipe > 0.0f && std::hypot(nx, ny) < wipe * 1.75f) {
                        val = 1.0f - val;
                    }
                } else if (act == 1) {
                    // ACT 2: Spinning Hakurei Yin-Yang & Danmaku Clock on Stark White
                    val = 1.0f;
                    float rx = nx * cyy - ny * syy;
                    float ry = nx * syy + ny * cyy;
                    float r = std::hypot(rx, ry);
                    float R = 0.50f + pulse * 0.8f;

                    if (r < R) {
                        bool dark_half = (rx < 0.0f);
                        if (sd_circle(rx, ry - R * 0.5f, R * 0.5f) < 0.0f) dark_half = true;
                        if (sd_circle(rx, ry + R * 0.5f, R * 0.5f) < 0.0f) dark_half = false;
                        if (sd_circle(rx, ry - R * 0.5f, R * 0.14f) < 0.0f) dark_half = false;
                        if (sd_circle(rx, ry + R * 0.5f, R * 0.14f) < 0.0f) dark_half = true;
                        val = dark_half ? 0.0f : 1.0f;
                    }
                    // Bold ink outer ring
                    if (std::fabs(r - R) < 0.022f) val = 0.0f;

                    // 12 danmaku clock ticks & sweeping hands
                    float ang = std::atan2(ny, nx);
                    float tick_r = std::fabs(r - 0.78f);
                    if (tick_r < 0.045f && std::cos(ang * 12.0f) > 0.94f) val = 0.0f;
                    if (sd_segment(nx, ny, 0.0f, 0.0f, std::cos(clk_a1) * 0.72f, std::sin(clk_a1) * 0.72f) < 0.016f) val = 1.0f - val;
                    if (sd_segment(nx, ny, 0.0f, 0.0f, std::cos(clk_a2) * 0.92f, std::sin(clk_a2) * 0.92f) < 0.010f) val = 1.0f - val;

                    // Vertical ink curtain wipe to black night sky for Act 3
                    if (wipe > 0.0f && (ny + 1.0f) * 0.5f < wipe) {
                        val = 1.0f - val;
                    }
                } else if (act == 2) {
                    // ACT 3: Torii Gate Silhouette in front of Giant Full/Crescent Moon
                    float moon = sd_circle(nx, ny + 0.12f, 0.66f + pulse * 0.6f);
                    val = 1.0f - smoothstep_f(-0.008f, 0.008f, moon);

                    // Ground horizon hill (black silhouette)
                    float hill = ny - (0.48f + 0.07f * std::sin(nx * 2.4f));
                    if (hill > 0.0f) val = 0.0f;

                    // Iconic Japanese Torii Gate silhouette (pure black)
                    float gy = ny - 0.16f;
                    float curve = -0.055f * nx * nx;
                    float top_beam = sd_box(nx, gy + 0.42f + curve, 0.58f, 0.042f);
                    float sub_beam = sd_box(nx, gy + 0.27f, 0.46f, 0.026f);
                    float pillar_l = sd_box(nx + 0.30f, gy - 0.02f, 0.036f, 0.44f);
                    float pillar_r = sd_box(nx - 0.30f, gy - 0.02f, 0.036f, 0.44f);
                    float center_plaque = sd_box(nx, gy + 0.35f, 0.045f, 0.068f);
                    float torii = std::min({top_beam, sub_beam, pillar_l, pillar_r, center_plaque});
                    if (torii < 0.0f) val = 0.0f;

                    // Drifting monochrome blossom petals crossing the moon & sky
                    for (int k = 0; k < 10; ++k) {
                        float fk = static_cast<float>(k);
                        float px = std::fmod(fk * 0.37f + static_cast<float>(t) * (0.28f + 0.03f * fk), 2.8f) - 1.4f;
                        float py = std::fmod(fk * 0.53f + static_cast<float>(t) * 0.22f + std::sin(static_cast<float>(t) + fk) * 0.12f, 2.2f) - 1.1f;
                        if (sd_circle(nx - px, ny - py, 0.026f) < 0.0f) {
                            val = 1.0f - val;
                        }
                    }

                    // Diagonal ink slash wipe into Act 4
                    if (wipe > 0.0f && (nx * 0.6f + ny + 1.4f) / 2.8f < wipe) {
                        val = 1.0f - val;
                    }
                } else {
                    // ACT 4: Witch Hat, Spinning 5-Point Stars & Flowing Ribbons
                    float tilt = std::sin(static_cast<float>(t) * 1.9f) * 0.16f;
                    float ct = std::cos(tilt), st_s = std::sin(tilt);
                    float hx = nx * ct - (ny + 0.05f) * st_s;
                    float hy = nx * st_s + (ny + 0.05f) * ct;

                    // Flowing sinusoidal ribbons in background
                    float rib1 = std::fabs(ny - 0.36f * std::sin(nx * 2.8f - static_cast<float>(t) * 3.2f) - 0.22f);
                    float rib2 = std::fabs(ny - 0.30f * std::sin(nx * 2.2f + static_cast<float>(t) * 2.6f) + 0.28f);
                    if (rib1 < 0.055f || rib2 < 0.040f) val = 1.0f;

                    // Wide curved witch hat brim + pointed bent cone
                    float brim = sd_circle(hx * 0.52f, (hy - 0.16f) * 2.6f, 0.32f);
                    float cone_y = std::clamp((hy + 0.45f) / 0.62f, 0.0f, 1.0f);
                    float cone_cx = (1.0f - cone_y) * (1.0f - cone_y) * 0.22f;
                    float cone_hw = cone_y * 0.34f;
                    float cone = (hy > -0.45f && hy < 0.18f) ? (std::fabs(hx - cone_cx) - cone_hw) : 1.0f;
                    float hat = std::min(brim, cone);
                    if (hat < 0.0f) val = 1.0f;
                    // Black ribbon band on the hat
                    if (hat < 0.0f && std::fabs(hy - 0.09f) < 0.042f) val = 0.0f;

                    // Spinning 5-point stars (Marisa motif)
                    for (int k = 0; k < 4; ++k) {
                        float ka = static_cast<float>(t) * 1.3f + k * (TAU_F * 0.25f);
                        float sx = std::cos(ka) * 0.82f;
                        float sy = std::sin(ka) * 0.56f;
                        float sa_l = static_cast<float>(t) * 2.4f + k;
                        float cs = std::cos(sa_l), ss = std::sin(sa_l);
                        float dx = nx - sx, dy = ny - sy;
                        float dstar = sd_star5(dx * cs - dy * ss, dx * ss + dy * cs, 0.12f + pulse * 0.5f, 0.42f);
                        if (dstar < 0.0f) val = 1.0f - val;
                    }

                    // Closing radial shutter wipe back to Act 1
                    if (wipe > 0.0f && std::hypot(nx, ny) > (1.0f - wipe) * 1.75f) {
                        val = 0.0f;
                    }
                }

                row[x] = static_cast<uint8_t>(std::clamp(val * 255.0f, 0.0f, 255.0f));
            }
        }
    }
};

void* bad_apple_create() {
    return new BadAppleState();
}

void bad_apple_destroy(void* ptr) {
    delete static_cast<BadAppleState*>(ptr);
}

void bad_apple_command(void* ptr, const char* cmd, const char* arg) {
    auto* st = static_cast<BadAppleState*>(ptr);
    std::string c = cmd ? cmd : "";
    std::string a = arg ? arg : "";

    if (c == "mode") {
        st->style = static_cast<RenderStyle>((static_cast<int>(st->style) + 1) % 4);
    } else if (c == "pause") {
        st->toggle_pause();
    } else if (c == "reset" || c == "action") {
        st->anim_time = 0.0;
        if (!st->video_path.empty()) {
            st->start_video(st->video_path);
        }
    } else if (c == "set") {
        size_t eq = a.find('=');
        if (eq == std::string::npos) return;
        std::string k = a.substr(0, eq);
        std::string v = a.substr(eq + 1);
        auto is_true = [](const std::string& s) {
            return s == "true" || s == "1" || s == "yes" || s == "on";
        };
        if (k == "video_file") {
            if (v.empty()) {
                st->stop_video();
                st->video_path.clear();
            } else {
                st->start_video(v);
            }
        } else if (k == "style") {
            if (v == "Classic B&W" || v == "0") st->style = RenderStyle::ClassicBW;
            else if (v == "Transparent Silhouette" || v == "1") st->style = RenderStyle::TransparentSilhouette;
            else if (v == "ASCII Art" || v == "2") st->style = RenderStyle::AsciiArt;
            else if (v == "Neon Edge Outline" || v == "3") st->style = RenderStyle::EdgeOutline;
        } else if (k == "threshold") {
            st->threshold = std::clamp(std::strtof(v.c_str(), nullptr), 0.05f, 0.95f);
        } else if (k == "hard_bw") {
            st->hard_bw = is_true(v);
        } else if (k == "invert") {
            st->invert = is_true(v);
        } else if (k == "tint_color") {
            parse_hex_color(v, st->tint);
        } else if (k == "play_audio") {
            bool want = is_true(v);
            if (want != st->play_audio) {
                st->play_audio = want;
                if (want && st->video_active) {
                    st->start_audio_proc(st->video_path);
                } else if (!want) {
                    pid_t apid = st->ffplay_pid.exchange(-1);
                    if (apid > 0) {
                        ::kill(apid, SIGCONT);
                        ::kill(apid, SIGTERM);
                        ::waitpid(apid, nullptr, 0);
                    }
                }
            }
        }
    }
}

void bad_apple_render(void* ptr, const PhosContext* ctx) {
    auto* st = static_cast<BadAppleState*>(ptr);
    const PhosCanvasAPI* c = ctx->canvas;
    const float W = static_cast<float>(ctx->width);
    const float H = static_cast<float>(ctx->height);

    st->try_auto_discover_video();
    st->speed_atomic.store(ctx->speed);
    st->anim_time += static_cast<double>(ctx->dt) * static_cast<double>(ctx->speed);

    // Grab latest grayscale frame (from local ffmpeg video if active, else built-in procedural Bad Apple!)
    bool got_vid = false;
    if (st->video_active) {
        std::lock_guard<std::mutex> lk(st->frame_mtx);
        if (st->has_video_frame) {
            std::memcpy(st->work_gray.data(), st->video_gray.data(), FRAME_BYTES);
            got_vid = true;
        }
    }
    if (!got_vid) {
        st->render_procedural_gray(st->anim_time, ctx->beat);
    }

    // Compute aspect-preserving 4:3 target rect centered in window
    float src_aspect = static_cast<float>(FRAME_W) / static_cast<float>(FRAME_H);
    float dst_aspect = W / std::max(1.0f, H);
    float dw = W, dh = H;
    if (dst_aspect > src_aspect) {
        dw = H * src_aspect;
    } else {
        dh = W / src_aspect;
    }
    dw *= std::clamp(ctx->zoom, 0.35f, 3.0f);
    dh *= std::clamp(ctx->zoom, 0.35f, 3.0f);
    float dx = (W - dw) * 0.5f;
    float dy = (H - dh) * 0.5f;

    const bool transp = ctx->transparent || ctx->is_overlay || (st->style == RenderStyle::TransparentSilhouette);
    if (!transp) {
        uint8_t bgv = st->invert ? 255 : 0;
        c->rect(0, 0, W, H, phos_rgba(bgv / 255.0f, bgv / 255.0f, bgv / 255.0f, 1.0f));
    }

    const uint8_t thresh = static_cast<uint8_t>(std::clamp(st->threshold * 255.0f, 1.0f, 254.0f));
    const float tr = st->tint[0] / 255.0f;
    const float tg = st->tint[1] / 255.0f;
    const float tb = st->tint[2] / 255.0f;

    if (st->style == RenderStyle::AsciiArt) {
        // Real-time crisp monochrome ASCII art rendered with GPU bitmap font
        static constexpr const char* RAMP = " .:-=+*#%@";
        constexpr int RAMP_N = 10;
        const int cols = 80;
        const int rows = 45;
        float cell_w = dw / static_cast<float>(cols);
        float cell_h = dh / static_cast<float>(rows);
        float scale = std::max(0.55f, std::min(cell_w, cell_h) / 8.0f);
        float step_x = static_cast<float>(FRAME_W) / static_cast<float>(cols);
        float step_y = static_cast<float>(FRAME_H) / static_cast<float>(rows);

        PhosColor fg = phos_rgba(tr * ctx->intensity, tg * ctx->intensity, tb * ctx->intensity, 1.0f);
        char line[cols + 1];
        line[cols] = '\0';

        for (int r = 0; r < rows; ++r) {
            int sy = std::clamp(static_cast<int>((r + 0.5f) * step_y), 0, FRAME_H - 1);
            const uint8_t* grow = st->work_gray.data() + static_cast<size_t>(sy) * FRAME_W;
            for (int col = 0; col < cols; ++col) {
                int sx = std::clamp(static_cast<int>((col + 0.5f) * step_x), 0, FRAME_W - 1);
                uint8_t g = grow[sx];
                if (st->invert) g = static_cast<uint8_t>(255 - g);
                int idx = st->hard_bw ? (g >= thresh ? RAMP_N - 1 : 0) : ((g * (RAMP_N - 1)) / 255);
                line[col] = RAMP[idx];
            }
            c->draw_text(dx, dy + r * cell_h, scale, fg, line);
        }
        return;
    }

    if (st->style == RenderStyle::EdgeOutline) {
        // Fast Sobel silhouette edge glow
        std::fill(st->rgba.begin(), st->rgba.end(), 0);
        for (int y = 1; y < FRAME_H - 1; ++y) {
            const uint8_t* r0 = st->work_gray.data() + static_cast<size_t>(y - 1) * FRAME_W;
            const uint8_t* r1 = st->work_gray.data() + static_cast<size_t>(y) * FRAME_W;
            const uint8_t* r2 = st->work_gray.data() + static_cast<size_t>(y + 1) * FRAME_W;
            uint8_t* dst = st->rgba.data() + static_cast<size_t>(y) * FRAME_W * 4;
            for (int x = 1; x < FRAME_W - 1; ++x) {
                int gx = -r0[x - 1] + r0[x + 1] - 2 * r1[x - 1] + 2 * r1[x + 1] - r2[x - 1] + r2[x + 1];
                int gy = -r0[x - 1] - 2 * r0[x] - r0[x + 1] + r2[x - 1] + 2 * r2[x] + r2[x + 1];
                int mag = std::min(255, (std::abs(gx) + std::abs(gy)) / 2);
                if (mag < 28) mag = 0;
                uint8_t a = transp ? static_cast<uint8_t>(mag) : 255;
                float f = (mag / 255.0f) * ctx->intensity;
                dst[x * 4 + 0] = static_cast<uint8_t>(std::clamp(st->tint[0] * f, 0.0f, 255.0f));
                dst[x * 4 + 1] = static_cast<uint8_t>(std::clamp(st->tint[1] * f, 0.0f, 255.0f));
                dst[x * 4 + 2] = static_cast<uint8_t>(std::clamp(st->tint[2] * f, 0.0f, 255.0f));
                dst[x * 4 + 3] = a;
            }
        }
        c->draw_rgba(dx, dy, dw, dh, st->rgba.data(), FRAME_W, FRAME_H, false);
        return;
    }

    // Classic B&W OR Transparent Silhouette
    uint8_t* out = st->rgba.data();
    const uint8_t* src = st->work_gray.data();
    const float inten = std::clamp(ctx->intensity, 0.1f, 3.0f);
    for (size_t i = 0; i < FRAME_BYTES; ++i) {
        uint8_t g = src[i];
        if (st->hard_bw) {
            g = (g >= thresh) ? 255 : 0;
        }
        if (st->invert) g = static_cast<uint8_t>(255 - g);

        if (transp) {
            // Key out black background so ONLY the crisp silhouette floats over desktop/OBS!
            out[i * 4 + 0] = static_cast<uint8_t>(std::clamp(st->tint[0] * inten, 0.0f, 255.0f));
            out[i * 4 + 1] = static_cast<uint8_t>(std::clamp(st->tint[1] * inten, 0.0f, 255.0f));
            out[i * 4 + 2] = static_cast<uint8_t>(std::clamp(st->tint[2] * inten, 0.0f, 255.0f));
            out[i * 4 + 3] = g;
        } else {
            float f = (g / 255.0f) * inten;
            out[i * 4 + 0] = static_cast<uint8_t>(std::clamp(st->tint[0] * f, 0.0f, 255.0f));
            out[i * 4 + 1] = static_cast<uint8_t>(std::clamp(st->tint[1] * f, 0.0f, 255.0f));
            out[i * 4 + 2] = static_cast<uint8_t>(std::clamp(st->tint[2] * f, 0.0f, 255.0f));
            out[i * 4 + 3] = 255;
        }
    }
    c->draw_rgba(dx, dy, dw, dh, st->rgba.data(), FRAME_W, FRAME_H, st->hard_bw);
}

const PhosSceneDescriptor DESC = {
    PHOS_SCENE_API_VERSION,
    "Bad Apple!! (Silhouette & Video Player)",
    "Crisp B&W silhouette, Transparent OBS, ASCII Art & Edge Outline — plays built-in 138 BPM animation or any local bad_apple.mp4",
    false, // prefers_transparent
    true,  // supports_zoom
    false, // supports_orbit
    true,  // needs_audio
    bad_apple_create,
    bad_apple_destroy,
    bad_apple_render,
    bad_apple_command
};

} // namespace

extern "C" const PhosSceneDescriptor* phos_get_scene() {
    return &DESC;
}

#include "voams_scene.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

constexpr int FRAME_W = 640;
constexpr int FRAME_H = 360;
constexpr size_t RGB_BYTES = static_cast<size_t>(FRAME_W) * static_cast<size_t>(FRAME_H) * 3;
constexpr size_t PIXEL_COUNT = static_cast<size_t>(FRAME_W) * static_cast<size_t>(FRAME_H);

enum class VideoStyle {
    OriginalColor = 0,
    MonochromeBW = 1,
    AsciiArt = 2,
    EdgeOutline = 3,
};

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

void kill_and_reap(pid_t pid) {
    if (pid <= 0) return;
    ::kill(pid, SIGCONT);
    ::kill(pid, SIGTERM);
    for (int i = 0; i < 15; ++i) {
        int status = 0;
        pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid || r < 0) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ::kill(pid, SIGKILL);
    ::waitpid(pid, nullptr, 0);
}

struct VideoPlayerState {
    VideoStyle style = VideoStyle::OriginalColor;
    bool luma_key = false;
    float threshold = 0.45f;
    bool invert = false;
    bool play_audio = true;
    uint8_t tint[3] = {255, 255, 255};

    std::string video_path;
    std::string status_msg;
    bool video_active = false;

    std::atomic<float> speed_atomic{1.0f};
    std::atomic<bool> paused_atomic{false};
    std::atomic<bool> stop_flag{false};

    std::atomic<pid_t> ffmpeg_pid{-1};
    std::atomic<pid_t> ffplay_pid{-1};
    int pipe_fd = -1;
    std::thread reader_thread;

    std::mutex frame_mtx;
    std::vector<uint8_t> shared_rgb;
    bool has_frame = false;

    std::vector<uint8_t> work_rgb;
    std::vector<uint8_t> work_gray;
    std::vector<uint8_t> rgba;

    VideoPlayerState()
        : shared_rgb(RGB_BYTES, 0),
          work_rgb(RGB_BYTES, 0),
          work_gray(PIXEL_COUNT, 0),
          rgba(PIXEL_COUNT * 4, 0) {}

    ~VideoPlayerState() {
        stop_video();
    }

    static bool is_offscreen() {
        const char* drv = std::getenv("SDL_VIDEODRIVER");
        return drv && std::strcmp(drv, "offscreen") == 0;
    }

    void stop_audio_only() {
        pid_t apid = ffplay_pid.exchange(-1);
        if (apid > 0) kill_and_reap(apid);
    }

    void stop_video() {
        // 1. Signal thread to stop & kill child processes FIRST so read/poll never deadlocks!
        stop_flag.store(true);
        paused_atomic.store(false);
        stop_audio_only();

        pid_t fpid = ffmpeg_pid.exchange(-1);
        if (fpid > 0) {
            ::kill(fpid, SIGCONT);
            ::kill(fpid, SIGTERM);
        }

        // 2. Join reader thread (poll() wakes up within <= 40ms or immediately on pipe EOF)
        if (reader_thread.joinable()) {
            reader_thread.join();
        }

        // 3. Close pipe & reap ffmpeg cleanly with SIGKILL fallback
        if (pipe_fd >= 0) {
            ::close(pipe_fd);
            pipe_fd = -1;
        }
        if (fpid > 0) {
            kill_and_reap(fpid);
        }
        // Re-check audio in case reader_thread spawned it right before exiting
        stop_audio_only();

        video_active = false;
        has_frame = false;
    }

    void start_audio_proc(const std::string& path) {
        if (is_offscreen() || stop_flag.load() || path.empty()) return;
        stop_audio_only();
        pid_t pid = ::fork();
        if (pid == 0) {
            const char* argv[] = {
                "ffplay", "-nodisp", "-loglevel", "quiet", "-loop", "0", path.c_str(), nullptr
            };
            ::execvp("ffplay", const_cast<char* const*>(argv));
            _exit(127);
        }
        if (pid > 0) {
            if (stop_flag.load()) {
                kill_and_reap(pid);
            } else {
                ffplay_pid.store(pid);
            }
        }
    }

    bool start_video(const std::string& path) {
        stop_video();
        video_path = path;
        if (path.empty()) {
            status_msg.clear();
            return false;
        }
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || !std::filesystem::is_regular_file(path, ec)) {
            status_msg = "File not found: " + path;
            return false;
        }

        int fds[2];
        if (::pipe(fds) != 0) {
            status_msg = "Failed to open decoder pipe";
            return false;
        }

        pid_t pid = ::fork();
        if (pid < 0) {
            ::close(fds[0]);
            ::close(fds[1]);
            status_msg = "Failed to fork ffmpeg";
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
                "ffmpeg", "-nostdin", "-loglevel", "quiet",
                "-stream_loop", "-1",
                "-i", path.c_str(),
                "-vf", vf.c_str(),
                "-f", "rawvideo", "-pix_fmt", "rgb24", "-",
                nullptr
            };
            ::execvp("ffmpeg", const_cast<char* const*>(argv));
            _exit(127);
        }

        ::close(fds[1]);
        int flags = ::fcntl(fds[0], F_GETFL, 0);
        ::fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);

        ffmpeg_pid.store(pid);
        pipe_fd = fds[0];
        video_active = true;
        status_msg.clear();
        stop_flag.store(false);
        paused_atomic.store(false);

        const bool want_audio = play_audio && !is_offscreen();
        reader_thread = std::thread([this, path, want_audio]() {
            std::vector<uint8_t> tmp(RGB_BYTES);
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
                while (got < RGB_BYTES && !stop_flag.load()) {
                    pollfd pfd{};
                    pfd.fd = pipe_fd;
                    pfd.events = POLLIN;
                    int pr = ::poll(&pfd, 1, 40);
                    if (pr < 0) {
                        stop_flag.store(true);
                        break;
                    }
                    if (pr == 0) continue;
                    if (pfd.revents & (POLLERR | POLLNVAL)) {
                        stop_flag.store(true);
                        break;
                    }
                    ssize_t n = ::read(pipe_fd, tmp.data() + got, RGB_BYTES - got);
                    if (n > 0) {
                        got += static_cast<size_t>(n);
                    } else if (n == 0) {
                        stop_flag.store(true);
                        break;
                    }
                }
                if (stop_flag.load()) break;

                if (got == RGB_BYTES) {
                    if (!started) {
                        started = true;
                        next_tick = clock::now();
                        if (want_audio) {
                            start_audio_proc(path);
                        }
                    }
                    std::lock_guard<std::mutex> lk(frame_mtx);
                    shared_rgb.swap(tmp);
                    has_frame = true;
                }

                float spd = std::clamp(speed_atomic.load(), 0.25f, 4.0f);
                auto interval = std::chrono::microseconds(static_cast<int>(1000000.0 / (30.0 * spd)));
                next_tick += interval;
                while (!stop_flag.load() && clock::now() < next_tick) {
                    auto rem = next_tick - clock::now();
                    auto chunk = std::chrono::milliseconds(15);
                    std::this_thread::sleep_for(rem < chunk ? rem : chunk);
                }
            }
        });
        return true;
    }

    void toggle_pause() {
        bool p = !paused_atomic.load();
        paused_atomic.store(p);
        pid_t apid = ffplay_pid.load();
        if (apid > 0) {
            ::kill(apid, p ? SIGSTOP : SIGCONT);
        }
    }
};

void* video_create() {
    return new VideoPlayerState();
}

void video_destroy(void* ptr) {
    delete static_cast<VideoPlayerState*>(ptr);
}

void video_command(void* ptr, const char* cmd, const char* arg) {
    auto* st = static_cast<VideoPlayerState*>(ptr);
    std::string c = cmd ? cmd : "";
    std::string a = arg ? arg : "";

    if (c == "mode") {
        st->style = static_cast<VideoStyle>((static_cast<int>(st->style) + 1) % 4);
    } else if (c == "pause") {
        st->toggle_pause();
    } else if (c == "reset" || c == "action") {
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
                st->status_msg.clear();
            } else {
                st->start_video(v);
            }
        } else if (k == "style") {
            if (v == "Original Color" || v == "0") st->style = VideoStyle::OriginalColor;
            else if (v == "Monochrome B&W" || v == "1") st->style = VideoStyle::MonochromeBW;
            else if (v == "ASCII Art" || v == "2") st->style = VideoStyle::AsciiArt;
            else if (v == "Edge Outline" || v == "3") st->style = VideoStyle::EdgeOutline;
        } else if (k == "luma_key") {
            st->luma_key = is_true(v);
        } else if (k == "threshold") {
            st->threshold = std::clamp(std::strtof(v.c_str(), nullptr), 0.05f, 0.95f);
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
                    st->stop_audio_only();
                }
            }
        }
    }
}

void draw_empty_state(const VoamsCanvasAPI* c, float W, float H, bool transp, const std::string& msg) {
    if (!transp) {
        c->rect(0, 0, W, H, voams_rgba(0.058f, 0.062f, 0.076f, 1.0f));
    }
    const char* line1 = msg.empty() ? "No video file selected yet." : msg.c_str();
    const char* line2 = "Select any .mp4 / .mkv / .webm / .gif in Voams Launcher -> Video File";
    const char* line3 = "M: Style (Color / B&W / ASCII / Edge)  |  Space: Pause  |  Bksp: Restart";

    auto tw = [](const char* s, float sc) { return static_cast<float>(std::strlen(s)) * 8.0f * sc; };
    float need_w = std::max({tw(line1, 1.25f), tw(line2, 1.15f), tw(line3, 1.10f), 460.0f}) + 56.0f;
    float bw = std::min(W - 40.0f, need_w);
    float bh = 156.0f;
    float bx = (W - bw) * 0.5f;
    float by = (H - bh) * 0.5f;
    c->rect(bx, by, bw, bh, voams_rgba(0.088f, 0.095f, 0.115f, transp ? 0.85f : 0.96f));
    c->rect(bx, by, bw, 3.0f, voams_rgba(0.298f, 0.545f, 0.961f, 1.0f));
    c->rect_outline(bx, by, bw, bh, 1.0f, voams_rgba(0.20f, 0.22f, 0.27f, 0.95f));

    c->draw_text_centered(W * 0.5f, by + 26.0f, 2.0f, voams_rgba(0.93f, 0.94f, 0.96f, 1.0f), "VIDEO PLAYER");
    c->draw_text_centered(W * 0.5f, by + 68.0f, 1.25f, voams_rgba(0.65f, 0.70f, 0.78f, 1.0f), line1);
    c->draw_text_centered(W * 0.5f, by + 98.0f, 1.15f, voams_rgba(0.50f, 0.55f, 0.63f, 1.0f), line2);
    c->draw_text_centered(W * 0.5f, by + 122.0f, 1.10f, voams_rgba(0.45f, 0.50f, 0.58f, 1.0f), line3);
}

void video_render(void* ptr, const VoamsContext* ctx) {
    auto* st = static_cast<VideoPlayerState*>(ptr);
    const VoamsCanvasAPI* c = ctx->canvas;
    const float W = static_cast<float>(ctx->width);
    const float H = static_cast<float>(ctx->height);
    const bool transp = ctx->transparent || ctx->is_overlay;

    st->speed_atomic.store(ctx->speed);

    bool got = false;
    if (st->video_active) {
        std::lock_guard<std::mutex> lk(st->frame_mtx);
        if (st->has_frame) {
            std::memcpy(st->work_rgb.data(), st->shared_rgb.data(), RGB_BYTES);
            got = true;
        }
    }

    if (!got) {
        draw_empty_state(c, W, H, transp, st->video_active ? "Loading video stream..." : st->status_msg);
        return;
    }

    // Aspect-preserving 16:9 fit centered in viewport
    float src_aspect = static_cast<float>(FRAME_W) / static_cast<float>(FRAME_H);
    float dst_aspect = W / std::max(1.0f, H);
    float dw = W, dh = H;
    if (dst_aspect > src_aspect) dw = H * src_aspect;
    else dh = W / src_aspect;
    dw *= std::clamp(ctx->zoom, 0.35f, 3.0f);
    dh *= std::clamp(ctx->zoom, 0.35f, 3.0f);
    float dx = (W - dw) * 0.5f;
    float dy = (H - dh) * 0.5f;

    if (!transp) {
        uint8_t bgv = (st->style == VideoStyle::MonochromeBW && st->invert) ? 255 : 0;
        c->rect(0, 0, W, H, voams_rgba(bgv / 255.0f, bgv / 255.0f, bgv / 255.0f, 1.0f));
    }

    const uint8_t thresh = static_cast<uint8_t>(std::clamp(st->threshold * 255.0f, 1.0f, 254.0f));
    const float inten = std::clamp(ctx->intensity, 0.1f, 3.0f);
    const float tr = st->tint[0] / 255.0f;
    const float tg = st->tint[1] / 255.0f;
    const float tb = st->tint[2] / 255.0f;

    if (st->style == VideoStyle::OriginalColor) {
        uint8_t* dst = st->rgba.data();
        const uint8_t* src = st->work_rgb.data();
        for (size_t i = 0; i < PIXEL_COUNT; ++i) {
            uint8_t r = src[i * 3 + 0];
            uint8_t g = src[i * 3 + 1];
            uint8_t b = src[i * 3 + 2];
            if (st->invert) {
                r = static_cast<uint8_t>(255 - r);
                g = static_cast<uint8_t>(255 - g);
                b = static_cast<uint8_t>(255 - b);
            }
            uint8_t luma = static_cast<uint8_t>((77u * r + 150u * g + 29u * b) >> 8);
            uint8_t a = (st->luma_key && luma < thresh) ? 0 : 255;
            dst[i * 4 + 0] = static_cast<uint8_t>(std::clamp(r * tr * inten, 0.0f, 255.0f));
            dst[i * 4 + 1] = static_cast<uint8_t>(std::clamp(g * tg * inten, 0.0f, 255.0f));
            dst[i * 4 + 2] = static_cast<uint8_t>(std::clamp(b * tb * inten, 0.0f, 255.0f));
            dst[i * 4 + 3] = a;
        }
        c->draw_rgba(dx, dy, dw, dh, st->rgba.data(), FRAME_W, FRAME_H, false);
        return;
    }

    // Compute luminance buffer for Monochrome, ASCII, and Edge modes
    {
        const uint8_t* src = st->work_rgb.data();
        uint8_t* gray = st->work_gray.data();
        for (size_t i = 0; i < PIXEL_COUNT; ++i) {
            gray[i] = static_cast<uint8_t>((77u * src[i * 3 + 0] + 150u * src[i * 3 + 1] + 29u * src[i * 3 + 2]) >> 8);
        }
    }

    if (st->style == VideoStyle::AsciiArt) {
        static constexpr const char* RAMP = " .:-=+*#%@";
        constexpr int RAMP_N = 10;
        const int cols = 96;
        const int rows = 45;
        float cell_w = dw / static_cast<float>(cols);
        float cell_h = dh / static_cast<float>(rows);
        float scale = std::max(0.55f, std::min(cell_w, cell_h) / 8.0f);
        float step_x = static_cast<float>(FRAME_W) / static_cast<float>(cols);
        float step_y = static_cast<float>(FRAME_H) / static_cast<float>(rows);

        VoamsColor fg = voams_rgba(tr * inten, tg * inten, tb * inten, 1.0f);
        char line[cols + 1];
        line[cols] = '\0';

        for (int r = 0; r < rows; ++r) {
            int sy = std::clamp(static_cast<int>((r + 0.5f) * step_y), 0, FRAME_H - 1);
            const uint8_t* grow = st->work_gray.data() + static_cast<size_t>(sy) * FRAME_W;
            for (int col = 0; col < cols; ++col) {
                int sx = std::clamp(static_cast<int>((col + 0.5f) * step_x), 0, FRAME_W - 1);
                uint8_t g = grow[sx];
                if (st->invert) g = static_cast<uint8_t>(255 - g);
                int idx = (g * (RAMP_N - 1)) / 255;
                line[col] = RAMP[idx];
            }
            c->draw_text(dx, dy + r * cell_h, scale, fg, line);
        }
        return;
    }

    if (st->style == VideoStyle::EdgeOutline) {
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
                if (mag < 26) mag = 0;
                uint8_t a = (transp || st->luma_key) ? static_cast<uint8_t>(mag) : 255;
                float f = (mag / 255.0f) * inten;
                dst[x * 4 + 0] = static_cast<uint8_t>(std::clamp(st->tint[0] * f, 0.0f, 255.0f));
                dst[x * 4 + 1] = static_cast<uint8_t>(std::clamp(st->tint[1] * f, 0.0f, 255.0f));
                dst[x * 4 + 2] = static_cast<uint8_t>(std::clamp(st->tint[2] * f, 0.0f, 255.0f));
                dst[x * 4 + 3] = a;
            }
        }
        c->draw_rgba(dx, dy, dw, dh, st->rgba.data(), FRAME_W, FRAME_H, false);
        return;
    }

    // Monochrome B&W (crisp 1-bit at threshold)
    uint8_t* out = st->rgba.data();
    const uint8_t* gray = st->work_gray.data();
    for (size_t i = 0; i < PIXEL_COUNT; ++i) {
        uint8_t g = (gray[i] >= thresh) ? 255 : 0;
        if (st->invert) g = static_cast<uint8_t>(255 - g);
        if (st->luma_key || transp) {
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
    c->draw_rgba(dx, dy, dw, dh, st->rgba.data(), FRAME_W, FRAME_H, true);
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "Video Player & FX",
    "Play any local .mp4/.mkv/.webm/.gif with live Color, 1-Bit B&W, ASCII Art, Edge Outline & OBS Luma-Key",
    false, // prefers_transparent
    true,  // supports_zoom
    false, // supports_orbit
    false, // needs_audio
    video_create,
    video_destroy,
    video_render,
    video_command,
    nullptr,
    nullptr,
    "Original Color | Monochrome B&W | ASCII Art | Edge Outline"
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

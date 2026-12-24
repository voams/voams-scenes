#include "voams_scene.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr float PI_F = 3.14159265359f;
constexpr float TAU_F = 6.28318530718f;
constexpr const char* CONFIG_PATH = "configs/input_overlay.conf";

struct AbsRange {
    int min_v = -32768;
    int max_v = 32767;
    bool valid = false;
};

struct EvDevice {
    int fd = -1;
    std::string path;
    std::string name;
    AbsRange abs_info[ABS_CNT]{};
};

enum class WidgetKind { Key, Stick, Trigger, Dpad, Label };

struct Widget {
    WidgetKind kind = WidgetKind::Key;
    int code = 0;           // Linux KEY_* / BTN_* code, or 0=LEFT/L2, 1=RIGHT/R2
    std::string code_name;
    std::string label;
    float x = 0, y = 0, w = 60, h = 60;
    float scale = 1.5f;
    VoamsColor accent = voams_rgba(0.22f, 0.90f, 1.0f, 1.0f);
    float glow = 0.0f;
    uint32_t press_count = 0;
};

struct InputState {
    std::atomic<bool> running{false};
    std::thread thread;

    mutable std::mutex mtx;
    std::array<bool, KEY_CNT> keys_down{};
    float lx = 0.0f, ly = 0.0f;
    float rx = 0.0f, ry = 0.0f;
    float l2 = 0.0f, r2 = 0.0f;
    int hat_x = 0, hat_y = 0;
    float mouse_dx = 0.0f, mouse_dy = 0.0f;
    int open_devices = 0;
    int denied_devices = 0;
    std::vector<std::string> recent_events;
    std::vector<double> press_timestamps;

    // Layout & hot-reload
    std::vector<Widget> widgets;
    std::filesystem::file_time_type cfg_mtime{};
    bool has_cfg_mtime = false;
    float cfg_check_timer = 0.0f;

    // Interactive drag-to-reposition inside window
    int drag_idx = -1;
    float drag_off_x = 0.0f;
    float drag_off_y = 0.0f;
    bool prev_mouse_down = false;
};

VoamsColor parse_hex(const std::string& s, VoamsColor fallback) {
    std::string h = s;
    if (!h.empty() && h[0] == '#') h = h.substr(1);
    if (h.size() != 6) return fallback;
    char* end = nullptr;
    unsigned long v = std::strtoul(h.c_str(), &end, 16);
    if (!end || *end != '\0') return fallback;
    return voams_rgba(static_cast<float>((v >> 16) & 0xFF) / 255.0f,
                   static_cast<float>((v >> 8) & 0xFF) / 255.0f,
                   static_cast<float>(v & 0xFF) / 255.0f, 1.0f);
}

std::string upper_str(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

int key_name_to_code(const std::string& raw) {
    std::string k = upper_str(raw);
    static const std::map<std::string, int> LUT = {
        {"ESC", KEY_ESC}, {"ESCAPE", KEY_ESC}, {"TAB", KEY_TAB}, {"SPACE", KEY_SPACE},
        {"ENTER", KEY_ENTER}, {"BACKSPACE", KEY_BACKSPACE}, {"CAPSLOCK", KEY_CAPSLOCK},
        {"LSHIFT", KEY_LEFTSHIFT}, {"SHIFT", KEY_LEFTSHIFT}, {"RSHIFT", KEY_RIGHTSHIFT},
        {"LCTRL", KEY_LEFTCTRL}, {"CTRL", KEY_LEFTCTRL}, {"RCTRL", KEY_RIGHTCTRL},
        {"LALT", KEY_LEFTALT}, {"ALT", KEY_LEFTALT}, {"RALT", KEY_RIGHTALT},
        {"UP", KEY_UP}, {"DOWN", KEY_DOWN}, {"LEFT", KEY_LEFT}, {"RIGHT", KEY_RIGHT},
        {"0", KEY_0}, {"1", KEY_1}, {"2", KEY_2}, {"3", KEY_3}, {"4", KEY_4},
        {"5", KEY_5}, {"6", KEY_6}, {"7", KEY_7}, {"8", KEY_8}, {"9", KEY_9},
        {"Q", KEY_Q}, {"W", KEY_W}, {"E", KEY_E}, {"R", KEY_R}, {"T", KEY_T},
        {"Y", KEY_Y}, {"U", KEY_U}, {"I", KEY_I}, {"O", KEY_O}, {"P", KEY_P},
        {"A", KEY_A}, {"S", KEY_S}, {"D", KEY_D}, {"F", KEY_F}, {"G", KEY_G},
        {"H", KEY_H}, {"J", KEY_J}, {"K", KEY_K}, {"L", KEY_L},
        {"Z", KEY_Z}, {"X", KEY_X}, {"C", KEY_C}, {"V", KEY_V}, {"B", KEY_B},
        {"N", KEY_N}, {"M", KEY_M},
        {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4},
        {"LMB", BTN_LEFT}, {"RMB", BTN_RIGHT}, {"MMB", BTN_MIDDLE},
        {"MB4", BTN_SIDE}, {"MB5", BTN_EXTRA},
        // Gamepad buttons (note: single-letter A/B/X/Y map to keyboard unless prefixed GP_ or context;
        // we check BOTH keyboard & gamepad codes dynamically when rendering!)
        {"GP_A", BTN_SOUTH}, {"SOUTH", BTN_SOUTH},
        {"GP_B", BTN_EAST},  {"EAST", BTN_EAST},
        {"GP_X", BTN_WEST},  {"WEST", BTN_WEST},
        {"GP_Y", BTN_NORTH}, {"NORTH", BTN_NORTH},
        {"LB", BTN_TL}, {"L1", BTN_TL}, {"RB", BTN_TR}, {"R1", BTN_TR},
        {"BACK", BTN_SELECT}, {"SELECT", BTN_SELECT}, {"START", BTN_START},
        {"L3", BTN_THUMBL}, {"R3", BTN_THUMBR},
        {"DPAD_UP", BTN_DPAD_UP}, {"DPAD_DOWN", BTN_DPAD_DOWN},
        {"DPAD_LEFT", BTN_DPAD_LEFT}, {"DPAD_RIGHT", BTN_DPAD_RIGHT}
    };
    auto it = LUT.find(k);
    return (it != LUT.end()) ? it->second : -1;
}

std::string code_to_short_name(int code) {
    switch (code) {
        case BTN_LEFT: return "LMB";
        case BTN_RIGHT: return "RMB";
        case BTN_MIDDLE: return "MMB";
        case BTN_SIDE: return "MB4";
        case BTN_EXTRA: return "MB5";
        case BTN_SOUTH: return "GP:A";
        case BTN_EAST: return "GP:B";
        case BTN_WEST: return "GP:X";
        case BTN_NORTH: return "GP:Y";
        case BTN_TL: return "LB";
        case BTN_TR: return "RB";
        case BTN_SELECT: return "SEL";
        case BTN_START: return "STA";
        case BTN_THUMBL: return "L3";
        case BTN_THUMBR: return "R3";
        case KEY_SPACE: return "SPACE";
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return "SHIFT";
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return "CTRL";
        case KEY_LEFTALT: case KEY_RIGHTALT: return "ALT";
        case KEY_LEFTMETA: case KEY_RIGHTMETA: return "SUPER";
        case KEY_ESC: return "ESC";
        case KEY_TAB: return "TAB";
        case KEY_ENTER: return "ENTER";
        case KEY_BACKSPACE: return "BKSP";
        case KEY_SYSRQ: return "PRTSC";
        case KEY_UP: return "UP";
        case KEY_DOWN: return "DOWN";
        case KEY_LEFT: return "LEFT";
        case KEY_RIGHT: return "RIGHT";
        case KEY_Q: return "Q"; case KEY_W: return "W"; case KEY_E: return "E"; case KEY_R: return "R";
        case KEY_T: return "T"; case KEY_Y: return "Y"; case KEY_U: return "U"; case KEY_I: return "I";
        case KEY_O: return "O"; case KEY_P: return "P"; case KEY_A: return "A"; case KEY_S: return "S";
        case KEY_D: return "D"; case KEY_F: return "F"; case KEY_G: return "G"; case KEY_H: return "H";
        case KEY_J: return "J"; case KEY_K: return "K"; case KEY_L: return "L"; case KEY_Z: return "Z";
        case KEY_X: return "X"; case KEY_C: return "C"; case KEY_V: return "V"; case KEY_B: return "B";
        case KEY_N: return "N"; case KEY_M: return "M";
        case KEY_0: return "0"; case KEY_1: return "1"; case KEY_2: return "2"; case KEY_3: return "3";
        case KEY_4: return "4"; case KEY_5: return "5"; case KEY_6: return "6"; case KEY_7: return "7";
        case KEY_8: return "8"; case KEY_9: return "9";
        case KEY_F1: return "F1"; case KEY_F2: return "F2"; case KEY_F3: return "F3"; case KEY_F4: return "F4";
        case KEY_F5: return "F5"; case KEY_F6: return "F6"; case KEY_F7: return "F7"; case KEY_F8: return "F8";
        case KEY_F9: return "F9"; case KEY_F10: return "F10"; case KEY_F11: return "F11"; case KEY_F12: return "F12";
        default: {
            char buf[24];
            std::snprintf(buf, sizeof(buf), "K%d", code);
            return buf;
        }
    }
}

std::string resolve_config_path() {
    std::error_code ec;
    if (std::filesystem::exists("configs/input_overlay.conf", ec)) {
        return "configs/input_overlay.conf";
    }
    auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        auto exe_p = exe.parent_path() / "configs/input_overlay.conf";
        if (std::filesystem::exists(exe_p, ec)) return exe_p.string();
    }
    for (const char* p : {"voams-engine/configs/input_overlay.conf", "../voams-engine/configs/input_overlay.conf"}) {
        if (std::filesystem::exists(p, ec)) return p;
    }
    if (const char* home = std::getenv("HOME")) {
        auto hp = std::filesystem::path(home) / ".config/voams/input_overlay.conf";
        if (std::filesystem::exists(hp, ec)) return hp.string();
    }
    return "configs/input_overlay.conf";
}

void load_config(InputState* st) {
    std::string cfg_path = resolve_config_path();
    std::error_code ec;
    auto mtime = std::filesystem::last_write_time(cfg_path, ec);
    if (!ec) {
        if (st->has_cfg_mtime && mtime == st->cfg_mtime) return;
        st->cfg_mtime = mtime;
        st->has_cfg_mtime = true;
    }

    std::ifstream f(cfg_path);
    if (!f) return;

    std::vector<Widget> parsed;
    std::string line;
    while (std::getline(f, line)) {
        size_t a = line.find_first_not_of(" \t\r\n");
        if (a == std::string::npos || line[a] == '#') continue;
        std::istringstream iss(line.substr(a));
        std::string kind;
        iss >> kind;
        kind = upper_str(kind);

        Widget w{};
        if (kind == "KEY") {
            std::string hex;
            if (iss >> w.code_name >> w.label >> w.x >> w.y >> w.w >> w.h) {
                w.kind = WidgetKind::Key;
                w.code = key_name_to_code(w.code_name);
                if (iss >> hex) w.accent = parse_hex(hex, w.accent);
                // If placed in gamepad area (x > 650) and single-letter A/B/X/Y, bind to gamepad buttons!
                std::string u = upper_str(w.code_name);
                if (w.x > 650.0f) {
                    if (u == "A") w.code = BTN_SOUTH;
                    else if (u == "B") w.code = BTN_EAST;
                    else if (u == "X") w.code = BTN_WEST;
                    else if (u == "Y") w.code = BTN_NORTH;
                }
                parsed.push_back(w);
            }
        } else if (kind == "STICK") {
            std::string side, hex;
            float r = 50.0f;
            if (iss >> side >> w.label >> w.x >> w.y >> r) {
                w.kind = WidgetKind::Stick;
                w.code = (upper_str(side) == "RIGHT") ? 1 : 0;
                w.w = r;
                w.h = r;
                if (iss >> hex) w.accent = parse_hex(hex, w.accent);
                parsed.push_back(w);
            }
        } else if (kind == "TRIGGER") {
            std::string side, hex;
            if (iss >> side >> w.label >> w.x >> w.y >> w.w >> w.h) {
                w.kind = WidgetKind::Trigger;
                w.code = (upper_str(side) == "R2" || upper_str(side) == "RT") ? 1 : 0;
                if (iss >> hex) w.accent = parse_hex(hex, w.accent);
                parsed.push_back(w);
            }
        } else if (kind == "DPAD") {
            std::string hex;
            float sz = 24.0f;
            if (iss >> w.x >> w.y >> sz) {
                w.kind = WidgetKind::Dpad;
                w.w = sz;
                w.h = sz;
                if (iss >> hex) w.accent = parse_hex(hex, w.accent);
                parsed.push_back(w);
            }
        } else if (kind == "LABEL") {
            std::string hex;
            if (iss >> w.label >> w.x >> w.y >> w.scale) {
                w.kind = WidgetKind::Label;
                if (iss >> hex) w.accent = parse_hex(hex, w.accent);
                parsed.push_back(w);
            }
        }
    }

    if (!parsed.empty()) {
        st->widgets = std::move(parsed);
        st->drag_idx = -1;
    }
}

void scan_evdev_devices(std::vector<EvDevice>& devs, int& denied_out) {
    denied_out = 0;
    DIR* dir = opendir("/dev/input");
    if (!dir) return;

    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "event", 5) != 0) continue;
        std::string path = std::string("/dev/input/") + ent->d_name;

        bool already = false;
        for (const auto& d : devs) {
            if (d.path == path) { already = true; break; }
        }
        if (already) continue;

        int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
            ++denied_out;
            continue;
        }

        // Check if it emits keys, buttons, or absolute axes
        unsigned long evbits[1] = {0};
        if (ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), evbits) < 0) {
            close(fd);
            continue;
        }
        bool has_key = (evbits[0] & (1UL << EV_KEY)) != 0;
        bool has_abs = (evbits[0] & (1UL << EV_ABS)) != 0;
        if (!has_key && !has_abs) {
            close(fd);
            continue;
        }

        EvDevice dev{};
        dev.fd = fd;
        dev.path = path;
        char name_buf[128] = {0};
        if (ioctl(fd, EVIOCGNAME(sizeof(name_buf)), name_buf) >= 0) {
            dev.name = name_buf;
        }
        if (has_abs) {
            for (int axis : {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y}) {
                input_absinfo info{};
                if (ioctl(fd, EVIOCGABS(axis), &info) >= 0 && info.maximum > info.minimum) {
                    dev.abs_info[axis] = {info.minimum, info.maximum, true};
                }
            }
        }
        devs.push_back(std::move(dev));
    }
    closedir(dir);
}

float norm_signed(int val, const AbsRange& r) {
    if (!r.valid || r.max_v <= r.min_v) return 0.0f;
    float mid = 0.5f * static_cast<float>(r.min_v + r.max_v);
    float half = 0.5f * static_cast<float>(r.max_v - r.min_v);
    float n = std::clamp((static_cast<float>(val) - mid) / half, -1.0f, 1.0f);
    return (std::fabs(n) < 0.08f) ? 0.0f : n;
}

float norm_unsigned(int val, const AbsRange& r) {
    if (!r.valid || r.max_v <= r.min_v) return 0.0f;
    return std::clamp(static_cast<float>(val - r.min_v) / static_cast<float>(r.max_v - r.min_v), 0.0f, 1.0f);
}

void evdev_loop(InputState* st) {
    std::vector<EvDevice> devs;
    auto last_scan = std::chrono::steady_clock::now() - std::chrono::seconds(10);

    while (st->running.load()) {
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration<float>(now - last_scan).count() >= 2.5f) {
            last_scan = now;
            int denied = 0;
            scan_evdev_devices(devs, denied);
            std::lock_guard<std::mutex> lk(st->mtx);
            st->open_devices = static_cast<int>(devs.size());
            st->denied_devices = denied;
        }

        if (devs.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        std::vector<pollfd> pfds(devs.size());
        for (size_t i = 0; i < devs.size(); ++i) {
            pfds[i].fd = devs[i].fd;
            pfds[i].events = POLLIN;
        }

        int rc = poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 25);
        if (rc <= 0) continue;

        double now_sec = std::chrono::duration<double>(now.time_since_epoch()).count();
        std::lock_guard<std::mutex> lk(st->mtx);

        for (size_t i = 0; i < devs.size(); ) {
            if (pfds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                close(devs[i].fd);
                devs.erase(devs.begin() + static_cast<long>(i));
                pfds.erase(pfds.begin() + static_cast<long>(i));
                continue;
            }
            if (pfds[i].revents & POLLIN) {
                input_event ev{};
                while (read(devs[i].fd, &ev, sizeof(ev)) == sizeof(ev)) {
                    if (ev.type == EV_KEY && ev.code < KEY_CNT) {
                        bool down = (ev.value != 0);
                        bool was_down = st->keys_down[ev.code];
                        st->keys_down[ev.code] = down;
                        if (down && !was_down) {
                            st->press_timestamps.push_back(now_sec);
                            st->recent_events.push_back(code_to_short_name(ev.code));
                            if (st->recent_events.size() > 14) {
                                st->recent_events.erase(st->recent_events.begin());
                            }
                        }
                    } else if (ev.type == EV_ABS && ev.code < ABS_CNT) {
                        const auto& rng = devs[i].abs_info[ev.code];
                        if (ev.code == ABS_X)       st->lx = norm_signed(ev.value, rng);
                        else if (ev.code == ABS_Y)  st->ly = norm_signed(ev.value, rng);
                        else if (ev.code == ABS_RX) st->rx = norm_signed(ev.value, rng);
                        else if (ev.code == ABS_RY) st->ry = norm_signed(ev.value, rng);
                        else if (ev.code == ABS_Z)  st->l2 = norm_unsigned(ev.value, rng);
                        else if (ev.code == ABS_RZ) st->r2 = norm_unsigned(ev.value, rng);
                        else if (ev.code == ABS_HAT0X) st->hat_x = ev.value;
                        else if (ev.code == ABS_HAT0Y) st->hat_y = ev.value;
                    } else if (ev.type == EV_REL) {
                        if (ev.code == REL_X) st->mouse_dx = std::clamp(st->mouse_dx + ev.value * 0.6f, -40.0f, 40.0f);
                        if (ev.code == REL_Y) st->mouse_dy = std::clamp(st->mouse_dy + ev.value * 0.6f, -40.0f, 40.0f);
                    }
                }
            }
            ++i;
        }
        st->open_devices = static_cast<int>(devs.size());
    }

    for (auto& d : devs) close(d.fd);
}

void* overlay_create() {
    auto* st = new InputState();
    load_config(st);
    st->running.store(true);
    st->thread = std::thread(evdev_loop, st);
    return st;
}

void overlay_destroy(void* ptr) {
    auto* st = static_cast<InputState*>(ptr);
    st->running.store(false);
    if (st->thread.joinable()) st->thread.join();
    delete st;
}

void overlay_render(void* ptr, const VoamsContext* ctx) {
    auto* st = static_cast<InputState*>(ptr);
    const VoamsCanvasAPI* c = ctx->canvas;
    const float W = static_cast<float>(ctx->width);
    const float H = static_cast<float>(ctx->height);

    // Hot-reload configs/input_overlay.conf every 0.35s
    st->cfg_check_timer += ctx->dt;
    if (st->cfg_check_timer >= 0.35f) {
        st->cfg_check_timer = 0.0f;
        load_config(st);
    }

    // Clean matte dark backdrop when opaque & not an overlay layer
    if (!ctx->transparent && !ctx->is_overlay) {
        c->rect(0, 0, W, H, voams_rgba(0.055f, 0.058f, 0.072f, 1.0f));
    }

    // Snapshot input state thread-safely
    std::array<bool, KEY_CNT> down{};
    float lx, ly, rx, ry, l2, r2, mdx, mdy;
    int hat_x, hat_y, open_devs, denied_devs;
    std::vector<std::string> recent;
    int kps = 0;
    {
        std::lock_guard<std::mutex> lk(st->mtx);
        down = st->keys_down;
        lx = st->lx; ly = st->ly;
        rx = st->rx; ry = st->ry;
        l2 = st->l2; r2 = st->r2;
        hat_x = st->hat_x; hat_y = st->hat_y;
        mdx = st->mouse_dx; mdy = st->mouse_dy;
        st->mouse_dx *= std::exp(-ctx->dt * 12.0f);
        st->mouse_dy *= std::exp(-ctx->dt * 12.0f);
        open_devs = st->open_devices;
        denied_devs = st->denied_devices;
        recent = st->recent_events;

        double now_sec = std::chrono::duration<double>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        auto& ts = st->press_timestamps;
        ts.erase(std::remove_if(ts.begin(), ts.end(),
                                [&](double t) { return now_sec - t > 1.0; }),
                 ts.end());
        kps = static_cast<int>(ts.size());
    }

    // Also allow testing LMB/keys via UDP labels (e.g., `echo "key=W" > /dev/udp/127.0.0.1/9876`)
    if (ctx->mouse_pressed) down[BTN_LEFT] = true;
    for (int i = 0; i < ctx->label_count; ++i) {
        if (std::strcmp(ctx->labels[i].key, "key") == 0) {
            int kc = key_name_to_code(ctx->labels[i].value);
            if (kc >= 0 && kc < KEY_CNT) down[kc] = true;
        }
    }

    // Interactive drag-to-reposition widgets inside the window
    float mx = ctx->mouse_x, my = ctx->mouse_y;
    if (ctx->mouse_pressed && !st->prev_mouse_down) {
        st->drag_idx = -1;
        for (int i = static_cast<int>(st->widgets.size()) - 1; i >= 0; --i) {
            const auto& wg = st->widgets[i];
            bool hit = false;
            if (wg.kind == WidgetKind::Key || wg.kind == WidgetKind::Trigger) {
                hit = (mx >= wg.x && mx <= wg.x + wg.w && my >= wg.y && my <= wg.y + wg.h);
            } else if (wg.kind == WidgetKind::Stick || wg.kind == WidgetKind::Dpad) {
                hit = (std::hypot(mx - wg.x, my - wg.y) <= wg.w * 1.4f);
            }
            if (hit) {
                st->drag_idx = i;
                st->drag_off_x = mx - wg.x;
                st->drag_off_y = my - wg.y;
                break;
            }
        }
    } else if (!ctx->mouse_pressed) {
        st->drag_idx = -1;
    } else if (st->drag_idx >= 0 && st->drag_idx < static_cast<int>(st->widgets.size())) {
        st->widgets[st->drag_idx].x = std::round((mx - st->drag_off_x) * 0.5f) * 2.0f;
        st->widgets[st->drag_idx].y = std::round((my - st->drag_off_y) * 0.5f) * 2.0f;
    }
    st->prev_mouse_down = ctx->mouse_pressed;

    // Subtle bottom-right status badge (never collides with top-left HUD or top-center toast!)
    char status[200];
    if (open_devs > 0) {
        std::snprintf(status, sizeof(status),
                      "evdev: %d devices  |  %d kps  |  drag keys to arrange",
                      open_devs, kps);
    } else if (denied_devs > 0) {
        std::snprintf(status, sizeof(status),
                      "Global keys need: sudo usermod -aG input $USER (re-login)");
    } else {
        std::snprintf(status, sizeof(status),
                      "Waiting for input devices  |  %s", CONFIG_PATH);
    }
    VoamsColor st_col = open_devs > 0 ? voams_rgba(0.62f, 0.66f, 0.72f, 0.92f) : voams_rgba(0.95f, 0.74f, 0.30f, 0.95f);
    float st_w = static_cast<float>(std::strlen(status)) * 8.0f * 1.1f + 22.0f;
    c->rect(W - st_w - 20.0f, H - 44.0f, st_w, 26.0f,
            voams_rgba(0.08f, 0.085f, 0.105f, ctx->transparent ? 0.70f : 0.90f));
    c->rect_outline(W - st_w - 20.0f, H - 44.0f, st_w, 26.0f, 1.0f, voams_rgba(0.20f, 0.22f, 0.26f, 0.9f));
    c->draw_text(W - st_w - 9.0f, H - 35.0f, 1.1f, st_col, status);

    // Draw all widgets from configs/input_overlay.conf
    float bg_a = ctx->transparent ? 0.72f : 0.92f;
    for (size_t i = 0; i < st->widgets.size(); ++i) {
        auto& wg = st->widgets[i];
        bool is_dragged = (static_cast<int>(i) == st->drag_idx);

        if (wg.kind == WidgetKind::Label) {
            c->draw_text(wg.x, wg.y, wg.scale, wg.accent, wg.label.c_str());
            continue;
        }

        if (wg.kind == WidgetKind::Key) {
            bool pressed = (wg.code >= 0 && wg.code < KEY_CNT) && down[wg.code];
            if (pressed) {
                if (wg.glow < 0.5f) ++wg.press_count;
                wg.glow = 1.0f;
            } else {
                wg.glow = std::max(0.0f, wg.glow - ctx->dt * 5.5f);
            }

            float g = wg.glow;
            float press_shift = pressed ? 2.5f : 0.0f;
            float x = wg.x, y = wg.y + press_shift;

            // Shadow / depth bevel
            if (!pressed) {
                c->rect(x + 2, y + 4, wg.w, wg.h, voams_rgba(0.0f, 0.0f, 0.0f, 0.45f));
            }
            // Key body
            VoamsColor fill = voams_rgba(
                0.04f + wg.accent.r * g * 0.55f,
                0.06f + wg.accent.g * g * 0.55f,
                0.10f + wg.accent.b * g * 0.55f,
                std::min(1.0f, bg_a + g * 0.32f));
            c->rect(x, y, wg.w, wg.h, fill);

            VoamsColor border = is_dragged
                ? voams_rgba(1.0f, 0.9f, 0.25f, 1.0f)
                : voams_rgba(wg.accent.r, wg.accent.g, wg.accent.b, 0.45f + 0.55f * g);
            c->rect_outline(x, y, wg.w, wg.h, pressed ? 2.5f : 1.5f, border);

            // Crisp centered key label
            float tscale = (wg.label.size() <= 2) ? 2.0f : 1.35f;
            VoamsColor tcol = pressed ? voams_rgba(1.0f, 1.0f, 1.0f, 1.0f) : voams_rgba(0.82f, 0.90f, 0.96f, 0.92f);
            c->draw_text_centered(x + wg.w * 0.5f, y + (wg.h - 8.0f * tscale) * 0.5f, tscale, tcol, wg.label.c_str());

            // Subtle corner press counter if pressed at least once
            if (wg.press_count > 0 && wg.w >= 54.0f) {
                char cnt[16];
                std::snprintf(cnt, sizeof(cnt), "%u", wg.press_count);
                c->draw_text(x + 5, y + wg.h - 13, 1.0f, voams_rgba(wg.accent.r, wg.accent.g, wg.accent.b, 0.75f), cnt);
            }
        } else if (wg.kind == WidgetKind::Stick) {
            float sx = (wg.code == 0) ? lx : rx;
            float sy = (wg.code == 0) ? ly : ry;
            bool click = (wg.code == 0) ? down[BTN_THUMBL] : down[BTN_THUMBR];
            float r = wg.w;
            c->circle(wg.x, wg.y, r, voams_rgba(0.04f, 0.06f, 0.10f, bg_a), 48);
            c->arc(wg.x, wg.y, r, 2.0f, 0.0f, TAU_F,
                   voams_rgba(wg.accent.r, wg.accent.g, wg.accent.b, click ? 1.0f : 0.65f), 48);
            // Crosshair
            c->draw_line(wg.x - r * 0.75f, wg.y, wg.x + r * 0.75f, wg.y, 1.0f, voams_rgba(0.4f, 0.6f, 0.8f, 0.25f));
            c->draw_line(wg.x, wg.y - r * 0.75f, wg.x, wg.y + r * 0.75f, 1.0f, voams_rgba(0.4f, 0.6f, 0.8f, 0.25f));
            // Thumb knob
            float kx = wg.x + sx * (r * 0.68f);
            float ky = wg.y + sy * (r * 0.68f);
            c->draw_line(wg.x, wg.y, kx, ky, 2.5f, voams_rgba(wg.accent.r, wg.accent.g, wg.accent.b, 0.65f));
            c->circle(kx, ky, click ? 16.0f : 13.0f,
                      voams_rgba(wg.accent.r, wg.accent.g, wg.accent.b, 0.90f), 28);
            c->draw_text_centered(kx, ky - 5.0f, 1.25f, voams_rgba(0.02f, 0.04f, 0.08f, 1.0f), wg.label.c_str());
        } else if (wg.kind == WidgetKind::Trigger) {
            float val = (wg.code == 0) ? l2 : r2;
            c->rect(wg.x, wg.y, wg.w, wg.h, voams_rgba(0.04f, 0.06f, 0.10f, bg_a));
            c->rect(wg.x + 2, wg.y + 2, (wg.w - 4) * val, wg.h - 4,
                    voams_rgba(wg.accent.r, wg.accent.g, wg.accent.b, 0.85f));
            c->rect_outline(wg.x, wg.y, wg.w, wg.h, 1.5f,
                            voams_rgba(wg.accent.r, wg.accent.g, wg.accent.b, 0.65f));
            c->draw_text_centered(wg.x + wg.w * 0.5f, wg.y + (wg.h - 10.0f) * 0.5f, 1.25f,
                                  voams_rgba(0.95f, 0.98f, 1.0f, 0.95f), wg.label.c_str());
        } else if (wg.kind == WidgetKind::Dpad) {
            float s = wg.w;
            bool du = (hat_y < 0) || down[BTN_DPAD_UP];
            bool dd = (hat_y > 0) || down[BTN_DPAD_DOWN];
            bool dl = (hat_x < 0) || down[BTN_DPAD_LEFT];
            bool dr = (hat_x > 0) || down[BTN_DPAD_RIGHT];
            auto draw_arm = [&](float ax, float ay, bool on) {
                VoamsColor fc = on ? wg.accent : voams_rgba(0.05f, 0.08f, 0.13f, bg_a);
                c->rect(ax - s * 0.5f, ay - s * 0.5f, s, s, fc);
                c->rect_outline(ax - s * 0.5f, ay - s * 0.5f, s, s, 1.5f,
                                voams_rgba(wg.accent.r, wg.accent.g, wg.accent.b, on ? 1.0f : 0.5f));
            };
            c->rect(wg.x - s * 0.5f, wg.y - s * 0.5f, s, s, voams_rgba(0.04f, 0.06f, 0.10f, bg_a));
            draw_arm(wg.x, wg.y - s, du);
            draw_arm(wg.x, wg.y + s, dd);
            draw_arm(wg.x - s, wg.y, dl);
            draw_arm(wg.x + s, wg.y, dr);
        }
    }

    // Centered live mouse velocity radar below mouse buttons
    float mcx = 534.0f, mcy = 346.0f;
    c->circle(mcx, mcy, 38.0f, voams_rgba(0.08f, 0.088f, 0.11f, bg_a), 36);
    c->arc(mcx, mcy, 38.0f, 1.5f, 0.0f, TAU_F, voams_rgba(0.24f, 0.78f, 0.52f, 0.55f), 36);
    c->draw_line(mcx, mcy, mcx + mdx * 0.75f, mcy + mdy * 0.75f, 2.5f, voams_rgba(0.26f, 0.86f, 0.58f, 0.9f));
    c->circle(mcx + mdx * 0.75f, mcy + mdy * 0.75f, 5.0f, voams_rgba(0.92f, 0.96f, 0.98f, 1.0f), 16);

    // Drag coordinate helper badge
    if (st->drag_idx >= 0 && st->drag_idx < static_cast<int>(st->widgets.size())) {
        const auto& wg = st->widgets[st->drag_idx];
        char pos_buf[96];
        std::snprintf(pos_buf, sizeof(pos_buf), "Moving [%s]  x=%.0f  y=%.0f",
                      wg.label.empty() ? "WIDGET" : wg.label.c_str(), wg.x, wg.y);
        float bw = static_cast<float>(std::strlen(pos_buf)) * 8.0f * 1.25f + 24.0f;
        c->rect(56, 446, bw, 30.0f, voams_rgba(0.10f, 0.11f, 0.14f, 0.94f));
        c->rect_outline(56, 446, bw, 30.0f, 1.5f, voams_rgba(0.95f, 0.76f, 0.25f, 1.0f));
        c->draw_text(68, 456, 1.25f, voams_rgba(0.96f, 0.86f, 0.45f, 1.0f), pos_buf);
    }

    // Clean recent keypress tape neatly aligned below the keyboard
    if (!recent.empty()) {
        std::string tape = "Recent: ";
        for (const auto& r : recent) tape += r + "  ";
        float tw = std::min(W - 112.0f, static_cast<float>(tape.size()) * 8.0f * 1.15f + 24.0f);
        c->rect(56, 408, tw, 28.0f, voams_rgba(0.08f, 0.088f, 0.11f, bg_a));
        c->rect_outline(56, 408, tw, 28.0f, 1.0f, voams_rgba(0.20f, 0.22f, 0.26f, 0.85f));
        c->draw_text(68, 417, 1.15f, voams_rgba(0.75f, 0.80f, 0.88f, 0.95f), tape.c_str());
    }
}

const VoamsSceneDescriptor DESC = {
    VOAMS_SCENE_API_VERSION,
    "Input Overlay (Keyboard/Mouse/Gamepad)",
    "Customizable evdev keyboard, mouse & gamepad stream overlay (configs/input_overlay.conf)",
    true,
    false, // supports_zoom (pixel-exact layout)
    false, // supports_orbit (mouse drag moves widgets!)
    false, // needs_audio (sleeps audio engine to save CPU/battery!)
    overlay_create,
    overlay_destroy,
    overlay_render,
    nullptr
};

} // namespace

extern "C" const VoamsSceneDescriptor* voams_get_scene() {
    return &DESC;
}

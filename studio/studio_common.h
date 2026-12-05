// ---------------------------------------------------------------------------
// studio_common.h — Chamina Studio: shared state, style parameters, LRC tools.
//
// Chamina Studio is the visual GUI for the chamina single-header engine.
// This header carries the pure-data pieces every translation unit shares:
// style parameters (the same knobs `chamina-cpp gen` exposes), emotional
// presets, tiny LRC helpers and colour utilities. No windows.h, no ImGui.
// ---------------------------------------------------------------------------
#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace studio {

// ---------------------------------------------------------------------------
// LRC helpers
// ---------------------------------------------------------------------------

struct LrcLine {
    double time = -1; // seconds; -1 = no timestamp
    std::string text;
};

// "[mm:ss.cc]text" lines; plain text lines (no tag) get time = -1 and are
// kept so the editor can re-stamp them.
inline std::vector<LrcLine> parse_lrc(const std::string& lrc) {
    std::vector<LrcLine> out;
    size_t pos = 0;
    while (pos < lrc.size()) {
        size_t nl = lrc.find('\n', pos);
        std::string line = lrc.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = nl == std::string::npos ? lrc.size() : nl + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty()) continue;
        LrcLine ll;
        if (line[0] == '[' && line.size() > 3 && line[3] == ':') {
            int m = 0, s = 0, c = 0;
            if (sscanf(line.c_str(), "[%d:%d.%d]", &m, &s, &c) == 3) {
                size_t close = line.find(']');
                ll.time = m * 60.0 + s + c / 100.0;
                if (close != std::string::npos) ll.text = line.substr(close + 1);
            } else {
                ll.text = line;
            }
        } else {
            ll.text = line;
        }
        out.push_back(std::move(ll));
    }
    return out;
}

// "mm:ss.cc"
inline std::string format_time(double sec) {
    if (sec < 0) sec = 0;
    int m = (int)(sec / 60.0);
    int s = (int)sec % 60;
    int c = (int)llround((sec - (int)sec) * 100.0);
    if (c >= 100) { c -= 100; s += 1; }
    char buf[32];
    snprintf(buf, sizeof buf, "%02d:%02d.%02d", m, s, c);
    return buf;
}

// "mm:ss.ccc"
inline std::string format_time_ms(double sec) {
    if (sec < 0) sec = 0;
    int m = (int)(sec / 60.0);
    int s = (int)sec % 60;
    int c = (int)llround((sec - (int)sec) * 1000.0);
    if (c >= 1000) { c -= 1000; s += 1; }
    char buf[32];
    snprintf(buf, sizeof buf, "%02d:%02d.%03d", m, s, c);
    return buf;
}

// Give every line an even [mm:ss.cc] stamp, starting at 0 (spacing seconds
// apart). Lines that already carry a stamp keep theirs; [xx:yy] metadata tags
// and untimed plain lines among timed ones pass through untouched.
inline std::string stamp_lrc(const std::string& lrc, double spacing) {
    auto lines = parse_lrc(lrc);
    std::string out;
    double t = 0;
    bool stamped_any = false;
    for (auto& l : lines)
        if (l.time >= 0) stamped_any = true;
    for (auto& l : lines) {
        if (l.time < 0) {
            if (!stamped_any && !(l.text.size() >= 2 && l.text[0] == '[')) {
                l.time = t;
                t += spacing;
            } else {
                out += l.text;
                out += '\n';
                continue;
            }
        }
        char tag[32];
        snprintf(tag, sizeof tag, "[%02d:%02d.%02d]", (int)(l.time / 60.0), (int)l.time % 60,
                 (int)llround((l.time - (int)l.time) * 100.0));
        out += tag;
        out += l.text;
        out += '\n';
    }
    return out;
}

// ---------------------------------------------------------------------------
// Style parameters — the GUI-facing mirror of the `gen` argument set.
// ---------------------------------------------------------------------------

enum class Entrance { None, Fall, Slide, Pop, Overshoot };
inline const char* entrance_name(Entrance e) {
    switch (e) {
        case Entrance::None: return "none";
        case Entrance::Fall: return "fall";
        case Entrance::Slide: return "slide";
        case Entrance::Pop: return "pop";
        case Entrance::Overshoot: return "overshoot";
    }
    return "slide";
}

struct Params {
    int preset = 0; // 0 = 自定义, 1..5 = 温柔/活泼/燃/梦幻/纪念

    // 文字
    float size = 2.6f;
    float y = 0.0f;
    float depth = 0.35f;
    float strength = 1.0f;
    float outline_w = 0.02f;
    float text_color[3] = {1.0f, 1.0f, 1.0f};
    float outline_color[3] = {0.03f, 0.05f, 0.10f};
    float stagger = 0.12f;

    // 运动
    Entrance entrance = Entrance::Slide;
    float jitter = 0.0f;
    float wave = 0.0f;
    bool jitter_hit = false;
    bool wave_hit = false;

    // 相机
    float radius = 18.0f;
    float yaw_drift = 0.02f;
    float dolly = 0.0f;
    float crane = 0.0f;
    float shake = 0.0f;
    bool shake_hit = false;

    // 舞台（背景三色 + 星云/星点）
    float bg_top[3] = {0.02f, 0.09f, 0.15f};
    float bg_bottom[3] = {0.10f, 0.02f, 0.16f};
    float bg_accent[3] = {0.30f, 0.55f, 1.00f};
    float nebula = 0.5f;
    float stars = 0.6f;
    float drift = 1.0f;
    float bg_fade = 2.0f;

    // 特效
    bool fx = true;
    float vignette = 0.40f;
    float sat = 1.05f;
    float chromatic = 0.001f;
    float flash = 0.0f;
    float punch = 0.0f;
    float bloom = 0.35f;
    bool dof = true;

    // 时间
    float offset = 0.0f;
    float fade_in = 0.6f;
    float fade_out = 0.45f;
    float tail = 4.0f;
    int fps = 30;

    // 卡片
    std::string title, subtitle, outro_text, outro_wish;

    // 预览
    float preview_scale = 0.5f; // 0.25 / 0.5 / 1.0
    bool draft = false;         // 草稿：关 bloom/dof
};

// ---------------------------------------------------------------------------
// Emotional presets (mirrors the PROMPT.md style table).
// ---------------------------------------------------------------------------

struct Preset {
    const char* name;
    const char* desc;
};

inline const Preset& preset_info(int id) {
    static const Preset ps[] = {
        {"自定义", "手动调整所有参数"},
        {"温柔", "抒情治愈 · 冷粉调 · 轻推镜"},
        {"活泼", "轻快可爱 · 亮色调 · 弹跳入场"},
        {"燃", "节奏强 · 高对比 · 甩镜+闪白"},
        {"梦幻", "空灵星海 · 蓝紫调 · 星空满布"},
        {"纪念", "生日祝福 · 暖色调 · 落字"},
    };
    static const Preset none = {"?", "?"};
    return id >= 0 && id <= 5 ? ps[id] : none;
}

inline void copy3(const float* src, float* dst) {
    dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2];
}

// Applies a preset id (1..5) onto p; id 0 leaves p untouched.
inline void apply_preset(int id, Params& p) {
    if (id <= 0) return;
    p.preset = id;
    p.entrance = Entrance::Slide;
    p.jitter = 0; p.wave = 0; p.jitter_hit = false; p.wave_hit = false;
    p.dolly = 0; p.crane = 0; p.shake = 0; p.shake_hit = false;
    p.flash = 0; p.punch = 0; p.chromatic = 0;
    p.vignette = 0.35f; p.sat = 1.05f; p.bloom = 0.3f; p.dof = true;
    p.nebula = 0.5f; p.stars = 0.6f; p.drift = 1.0f;
    switch (id) {
        case 1: // 温柔
            p.entrance = Entrance::Slide;
            p.stagger = 0.15f; p.radius = 18.0f; p.yaw_drift = 0.02f;
            p.vignette = 0.4f; p.bloom = 0.3f; p.sat = 1.05f;
            { const float t[3] = {0.16f, 0.24f, 0.36f}; const float b[3] = {0.25f, 0.13f, 0.30f};
              const float a[3] = {1.00f, 0.56f, 0.80f}; copy3(t, p.bg_top); copy3(b, p.bg_bottom); copy3(a, p.bg_accent); }
            { const float c[3] = {1.00f, 0.56f, 0.80f}; const float o[3] = {0.56f, 0.84f, 1.00f};
              copy3(c, p.text_color); copy3(o, p.outline_color); }
            break;
        case 2: // 活泼
            p.entrance = Entrance::Pop;
            p.stagger = 0.08f; p.radius = 15.0f; p.yaw_drift = 0.04f;
            p.jitter = 0.4f; p.jitter_hit = true;
            p.dolly = 1.5f; p.shake = 0.02f;
            p.bloom = 0.4f; p.punch = 0.3f; p.sat = 1.1f; p.vignette = 0.25f;
            { const float t[3] = {1.00f, 0.72f, 0.30f}; const float b[3] = {1.00f, 0.44f, 0.57f};
              const float a[3] = {1.00f, 0.92f, 0.20f}; copy3(t, p.bg_top); copy3(b, p.bg_bottom); copy3(a, p.bg_accent); }
            { const float c[3] = {1.00f, 0.92f, 0.20f}; const float o[3] = {0.49f, 0.98f, 1.00f};
              copy3(c, p.text_color); copy3(o, p.outline_color); }
            break;
        case 3: // 燃
            p.entrance = Entrance::Pop;
            p.stagger = 0.06f; p.radius = 20.0f; p.yaw_drift = 0.03f;
            p.jitter = 0.4f; p.jitter_hit = true; p.wave = 0.3f; p.wave_hit = true;
            p.dolly = 2.5f; p.shake = 0.04f; p.shake_hit = true;
            p.bloom = 0.5f; p.flash = 0.3f; p.punch = 0.5f; p.chromatic = 0.002f; p.sat = 1.15f;
            p.vignette = 0.5f;
            { const float t[3] = {0.17f, 0.02f, 0.02f}; const float b[3] = {0.08f, 0.04f, 0.12f};
              const float a[3] = {1.00f, 0.18f, 0.30f}; copy3(t, p.bg_top); copy3(b, p.bg_bottom); copy3(a, p.bg_accent); }
            { const float c[3] = {1.00f, 0.33f, 0.30f}; const float o[3] = {1.00f, 0.72f, 0.30f};
              copy3(c, p.text_color); copy3(o, p.outline_color); }
            break;
        case 4: // 梦幻
            p.entrance = Entrance::Slide;
            p.stagger = 0.18f; p.radius = 18.0f; p.yaw_drift = 0.015f;
            p.wave = 0.2f;
            p.crane = 1.5f;
            p.bloom = 0.35f; p.sat = 1.08f; p.vignette = 0.45f;
            p.nebula = 0.85f; p.stars = 0.9f; p.drift = 1.6f;
            { const float t[3] = {0.10f, 0.10f, 0.30f}; const float b[3] = {0.23f, 0.06f, 0.36f};
              const float a[3] = {0.62f, 0.48f, 1.00f}; copy3(t, p.bg_top); copy3(b, p.bg_bottom); copy3(a, p.bg_accent); }
            { const float c[3] = {0.62f, 0.48f, 1.00f}; const float o[3] = {0.49f, 0.98f, 1.00f};
              copy3(c, p.text_color); copy3(o, p.outline_color); }
            break;
        case 5: // 纪念
            p.entrance = Entrance::Fall;
            p.stagger = 0.12f; p.radius = 16.0f; p.yaw_drift = 0.01f;
            p.bloom = 0.3f; p.sat = 1.05f; p.vignette = 0.35f;
            { const float t[3] = {0.29f, 0.17f, 0.10f}; const float b[3] = {0.19f, 0.06f, 0.18f};
              const float a[3] = {1.00f, 0.72f, 0.30f}; copy3(t, p.bg_top); copy3(b, p.bg_bottom); copy3(a, p.bg_accent); }
            { const float c[3] = {1.00f, 0.82f, 0.40f}; const float o[3] = {1.00f, 0.37f, 0.64f};
              copy3(c, p.text_color); copy3(o, p.outline_color); }
            break;
    }
}

// ---------------------------------------------------------------------------
// Colour helpers (0..1 float3 ↔ "#rrggbb" ↔ "0xrrggbb")
// ---------------------------------------------------------------------------

inline std::string hex3(const float* c) {
    char buf[16];
    snprintf(buf, sizeof buf, "#%02x%02x%02x", (int)(c[0] * 255.0f + 0.5f),
             (int)(c[1] * 255.0f + 0.5f), (int)(c[2] * 255.0f + 0.5f));
    return buf;
}

inline std::string hex3_0x(const float* c) {
    char buf[16];
    snprintf(buf, sizeof buf, "0x%02x%02x%02x", (int)(c[0] * 255.0f + 0.5f),
             (int)(c[1] * 255.0f + 0.5f), (int)(c[2] * 255.0f + 0.5f));
    return buf;
}

inline std::string hex3_u8(int r, int g, int b) {
    char buf[16];
    snprintf(buf, sizeof buf, "#%02x%02x%02x", r & 255, g & 255, b & 255);
    return buf;
}

} // namespace studio

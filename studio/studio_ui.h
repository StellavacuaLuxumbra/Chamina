// ---------------------------------------------------------------------------
// studio_ui.h — Chamina Studio UI state + panel entry points.
//
// Layout: toolbar on top, lyrics editor left, preview centre, style inspector
// right, timeline + export/log at the bottom. All panels draw into one
// full-window root; the App struct carries every piece of UI state.
// ---------------------------------------------------------------------------
#pragma once

#include <atomic>
#include <string>
#include <thread>

// Same texture-ID type as imgui_impl_dx11 so App lays out identically in
// every translation unit (imgui.h defaults to void*; DX11 uses ImU64).
#ifndef ImTextureID
#define ImTextureID ImU64
#endif
#include "imgui.h"

#include "studio_audio.h"
#include "studio_bridge.h"
#include "studio_common.h"

namespace studio {

struct App {
    // content
    Params params;
    std::string lrc; // editor text (may include unstamped lines)
    bool lrc_dirty = false;
    double lrc_dirty_at = 0;
    bool params_dirty = false;
    double params_dirty_at = 0;
    std::string audio_path; // UTF-8, empty = none
    std::string example_lrc; // optional path to a bundled sample

    // async audio decode
    std::thread audio_thread;
    std::atomic<bool> audio_done{true};
    std::atomic<bool> audio_ok{false};
    bool audio_loading = false;
    std::string audio_err;

    // playback
    bool playing = false;
    double t = 0; // preview time (seconds)
    bool scrubbing = false;
    double last_request = -1;
    double last_t_seen = -1;
    bool did_seek_first = false;

    // presentation
    int quality = 0; // 0 = 50%, 1 = 25%, 2 = 100%
    bool show_log = false;

    // export dialog
    bool export_open = false;
    char export_path[1024] = "";
    float export_from = 0;
    int export_frames = 0;

    // card inputs
    char card_title[160] = "";
    char card_subtitle[160] = "";
    char card_outro[160] = "";
    char card_wish[160] = "";

    // engine snapshot (copied from Shared each frame)
    bool engine_ok = false;
    int eng_w = 0, eng_h = 0;
    unsigned eng_fps = 30, eng_total = 0;
    double eng_dur = 0;

    // preview texture (owned by the render backend, keyed by generation)
    ImTextureID tex = (ImTextureID)0;
    int tex_w = 0, tex_h = 0;

    Player player;

    // widgets mark these when edited (debounced regen)
    void mark_params_dirty();
    void mark_lrc_dirty();
};

// ImTextureID lives in studio_main; the upload helper is injected here.
using UploadFn = void (*)(const unsigned char* rgb, int w, int h, void* user);

// Main entry: draws the whole app. Called once per frame by the main loop.
// bridge/player are owned by main; upload fn copies fresh frames to the GPU
// texture and fills *tex out params on resize.
void draw_app(App& app, Bridge& bridge, UploadFn upload, void* upload_user, ImFont* bold);

// True when a modal or text field wants keyboard (space/arrows passthrough).
bool ui_wants_text_input();

// Helpers shared by panels.
void push_text(ImVec4 c);
void pop_text();
void help_marker(const char* desc);
bool accent_button(const char* label, const ImVec2& size = ImVec2(0, 0));
bool ui_slider(const char* label, float* v, float lo, float hi, const char* fmt = "%.2f");
bool ui_checkbox(const char* label, bool* v);
bool ui_combo(const char* label, int* idx, const char* const items[], int n);
bool ui_color(const char* label, float* rgb);

} // namespace studio

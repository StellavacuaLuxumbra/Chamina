// ---------------------------------------------------------------------------
// studio_bridge.h — worker thread between the UI and the chamina engine.
//
// The engine's frame buffers are function-level statics (single-engine, not
// thread-safe), so exactly one worker thread owns every engine call: scene
// generation (in-process `gen_main`), engine creation, frame rendering and
// MP4 export. The UI only posts requests and reads back results through the
// Shared struct's mutex. Frame requests are "latest wins" (atomic), so a
// slow preview never queues stale work.
// ---------------------------------------------------------------------------
#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "studio_common.h"

namespace studio {

struct ExportProgress {
    bool running = false;
    unsigned frame = 0, total = 0;
    double elapsed = 0, eta = 0, fps = 0;
    int result = -1; // -1 = running, 0 = ok, 1 = error, 2 = cancelled
    std::string message;
};

// Everything the UI reads (or sets) crosses this struct.
struct Shared {
    // ---- worker → UI (guarded by m) ----
    std::mutex m;
    std::vector<unsigned char> frame; // latest RGB24 preview frame
    int frame_w = 0, frame_h = 0;
    bool frame_dirty = false;
    double rendered_t = -1;

    bool engine_ok = false;
    int eng_w = 0, eng_h = 0;
    unsigned eng_fps = 30, eng_total = 0;
    double eng_dur = 0;
    std::string engine_err;

    std::vector<double> bg_key_times; // scene background keyframe times (s)
    bool audio_env_ok = false;        // audio envelope loaded & will be used
    double audio_dur = 0;

    ExportProgress exp;

    // ---- worker → UI: log (appended under m) ----
    std::vector<std::string> log;

    // ---- UI → worker commands (under m, except want_t) ----
    bool quit = false;
    bool regen_requested = false;
    bool rebuild_requested = false;
    bool export_requested = false;
    bool export_cancel = false;
    std::string export_path;
    unsigned export_from = 0, export_frames = 0;
    Params params;               // snapshot for regen
    std::string lrc;             // snapshot for regen
    bool use_audio_env = true;
    bool audio_needs_env_ = false; // set when the user picks an audio file
    std::string audio_file;
    std::atomic<double> want_t{-1.0};

    std::condition_variable cv;

    void log_line(const std::string& s) {
        std::lock_guard<std::mutex> lk(m);
        log.push_back(s);
        if (log.size() > 300) log.erase(log.begin());
    }
    void wake() { cv.notify_one(); }
};

class Bridge {
public:
    Bridge() = default;
    ~Bridge();
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    // work_dir: scratch directory (scene.json / song.lrc / audio_env.json).
    // tpl_path: absolute path of the stage template (examples/gift.json).
    // Copies params/lrc for the first regen.
    void start(const std::string& work_dir, const std::string& tpl_path, const Params& params,
               const std::string& lrc);
    void stop();

    Shared& shared() { return s_; }

    // UI requests.
    void set_params(const Params& p) {
        { std::lock_guard<std::mutex> lk(s_.m); s_.params = p; }
        s_.wake();
    }
    void set_lrc(const std::string& lrc) {
        { std::lock_guard<std::mutex> lk(s_.m); s_.lrc = lrc; }
        s_.wake();
    }
    void set_use_audio_env(bool on) {
        { std::lock_guard<std::mutex> lk(s_.m); s_.use_audio_env = on; }
        s_.wake();
    }
    void request_regen() {
        { std::lock_guard<std::mutex> lk(s_.m); s_.regen_requested = true; }
        s_.wake();
    }
    void request_rebuild() {
        { std::lock_guard<std::mutex> lk(s_.m); s_.rebuild_requested = true; }
        s_.wake();
    }
    void request_frame(double t) {
        s_.want_t.store(t);
        s_.wake();
    }
    void request_export(const std::string& path, unsigned from, unsigned frames) {
        std::lock_guard<std::mutex> lk(s_.m);
        s_.export_path = path;
        s_.export_from = from;
        s_.export_frames = frames;
        s_.export_requested = true;
        s_.export_cancel = false;
        s_.wake();
    }
    void cancel_export() {
        { std::lock_guard<std::mutex> lk(s_.m); s_.export_cancel = true; }
        s_.wake();
    }
    // Audio file → audio_env.json (runs on the worker, may take seconds).
    void set_audio_file(const std::string& path) {
        {
            std::lock_guard<std::mutex> lk(s_.m);
            s_.audio_file = path;
            s_.audio_needs_env_ = true;
        }
        s_.wake();
    }

private:
    Shared s_;
    std::string audio_file_;
    bool audio_needs_env_ = false;

    std::thread th_;
    struct Worker;
};

} // namespace studio

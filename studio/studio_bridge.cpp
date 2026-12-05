// ---------------------------------------------------------------------------
// studio_bridge.cpp — worker thread: gen → patch → engine → frames → export.
// ---------------------------------------------------------------------------
#include "studio_bridge.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "json.hpp"
#include "chamina.h"

namespace studio {

using json = nlohmann::json;
namespace fs = std::filesystem;

static std::string num(double v) {
    char b[64];
    snprintf(b, sizeof b, "%.6g", v);
    return b;
}

// Gen argument vector from the parameter snapshot. Mirrors `chamina-cpp gen`
// semantics: zero-valued jitter/wave/shake/dolly/crane are omitted so the
// engine sees the same scene a bare CLI run would produce.
static std::vector<std::string> build_gen_args(const std::string& lrc_path,
                                               const std::string& scene_path,
                                               const std::string& tpl, const Params& p) {
    std::vector<std::string> a;
    a.push_back("gen");
    a.push_back(lrc_path);
    a.push_back("-o");
    a.push_back(scene_path);
    a.push_back("-t");
    a.push_back(tpl);

    a.push_back("--size");
    a.push_back(num(p.size));
    a.push_back("--y");
    a.push_back(num(p.y));
    a.push_back("--depth");
    a.push_back(num(p.depth));
    a.push_back("--color");
    a.push_back(hex3(p.text_color));
    a.push_back("--strength");
    a.push_back(num(p.strength));
    a.push_back("--outline");
    a.push_back(hex3(p.outline_color));
    a.push_back("--outline-width");
    a.push_back(num(p.outline_w));

    a.push_back("--entrance");
    a.push_back(entrance_name(p.entrance));
    a.push_back("--stagger");
    a.push_back(num(p.stagger));
    if (p.jitter > 0) {
        a.push_back("--jitter");
        a.push_back(num(p.jitter));
        if (p.jitter_hit) a.push_back("--jitter-hit");
    }
    if (p.wave > 0) {
        a.push_back("--wave");
        a.push_back(num(p.wave));
        if (p.wave_hit) a.push_back("--wave-hit");
    }

    a.push_back("--radius");
    a.push_back(num(p.radius));
    a.push_back("--yaw-drift");
    a.push_back(num(p.yaw_drift));
    if (p.dolly != 0) {
        a.push_back("--dolly");
        a.push_back(num(p.dolly));
    }
    if (p.crane != 0) {
        a.push_back("--crane");
        a.push_back(num(p.crane));
    }
    if (p.shake > 0) {
        a.push_back("--shake");
        a.push_back(num(p.shake));
        if (p.shake_hit) a.push_back("--shake-hit");
    }

    a.push_back("--offset");
    a.push_back(num(p.offset));
    a.push_back("--fade-in");
    a.push_back(num(p.fade_in));
    a.push_back("--fade-out");
    a.push_back(num(p.fade_out));
    a.push_back("--tail");
    a.push_back(num(p.tail));
    a.push_back("--fps");
    a.push_back(std::to_string(p.fps));

    if (!p.title.empty()) {
        a.push_back("--title");
        a.push_back(p.title);
    }
    if (!p.subtitle.empty()) {
        a.push_back("--subtitle");
        a.push_back(p.subtitle);
    }
    if (!p.outro_text.empty()) {
        a.push_back("--outro-text");
        a.push_back(p.outro_text);
    }
    if (!p.outro_wish.empty()) {
        a.push_back("--outro-wish");
        a.push_back(p.outro_wish);
    }

    a.push_back("--palette");
    a.push_back(hex3(p.text_color) + "," + hex3(p.outline_color));

    if (p.fx) {
        a.push_back("--fx");
        a.push_back("--fx-vignette");
        a.push_back(num(p.vignette));
        a.push_back("--fx-chromatic");
        a.push_back(num(p.chromatic));
        a.push_back("--fx-sat");
        a.push_back(num(p.sat));
        a.push_back("--fx-flash");
        a.push_back(num(p.flash));
        a.push_back("--fx-punch");
        a.push_back(num(p.punch));
    }
    a.push_back("--bloom");
    a.push_back(num(p.bloom));
    return a;
}

// In-place scene adjustments the CLI cannot express: resolution scale for
// the interactive preview, the three-stop background gradient, nebula/stars/
// drift, and the draft (no bloom/dof) toggle.
static void patch_scene(json& j, const Params& p, float scale, bool draft) {
    if (scale > 0 && scale != 1.0f) {
        double w = j.value("width", 1920.0);
        double h = j.value("height", 1080.0);
        j["width"] = (int)std::lround(w * scale);
        j["height"] = (int)std::lround(h * scale);
    }
    std::string top = hex3(p.bg_top), bot = hex3(p.bg_bottom), acc = hex3(p.bg_accent);
    if (j.contains("backgrounds") && j["backgrounds"].is_array() && !j["backgrounds"].empty()) {
        for (auto& k : j["backgrounds"]) {
            k["top"] = top;
            k["bottom"] = bot;
            k["accent"] = acc;
            k["nebula"] = p.nebula;
            k["stars"] = p.stars;
            k["drift"] = p.drift;
        }
    } else {
        json key;
        key["at"] = 0;
        key["fade"] = 0;
        key["top"] = top;
        key["bottom"] = bot;
        key["accent"] = acc;
        key["nebula"] = p.nebula;
        key["stars"] = p.stars;
        key["drift"] = p.drift;
        j["backgrounds"] = json::array({key});
    }
    if (draft || !p.dof) j["dof"] = nullptr;
    if (draft) j["bloom"] = nullptr;
}

struct Bridge::Worker {
    Shared& s;
    std::string work_dir, tpl;
    Params params_cur;
    std::string lrc_cur;
    std::string scene_full, scene_preview;
    std::string audio_env;
    bool env_loaded = false;
    bool use_env = true;
    bool audio_pending = false;
    std::string audio_path;
    chamina::Engine* eng = nullptr;
    double last_t = 0;

    Worker(Shared& sh, const std::string& wd, const std::string& t, const Params& p,
           const std::string& lrc)
        : s(sh), work_dir(wd), tpl(t), params_cur(p), lrc_cur(lrc) {}

    ~Worker() {
        if (eng) chamina::engine_destroy(eng);
    }

    void snap_params_lrc() {
        std::lock_guard<std::mutex> lk(s.m);
        params_cur = s.params;
        lrc_cur = s.lrc;
        use_env = s.use_audio_env;
    }

    void loop() {
        // Initial content: audio env first if pending, then the first regen.
        bool first = true;
        for (;;) {
            bool do_regen = false, do_rebuild = false, expo = false;
            {
                std::unique_lock<std::mutex> lk(s.m);
                s.cv.wait(lk, [&] { return s.quit || s.regen_requested || s.rebuild_requested ||
                                           s.export_requested || s.audio_needs_env_ ||
                                           s.want_t.load() >= 0; });
                if (s.quit) return;
                if (s.audio_needs_env_) {
                    s.audio_needs_env_ = false;
                    audio_path = s.audio_file;
                    audio_pending = true;
                }
                if (s.export_requested) {
                    s.export_requested = false;
                    expo = true;
                }
                do_regen = s.regen_requested;
                do_rebuild = s.rebuild_requested;
                s.regen_requested = s.rebuild_requested = false;
            }
            if (first) {
                first = false;
                do_regen = true;
            }
            if (audio_pending) {
                audio_pending = false;
                gen_audio_env(audio_path);
            }
            if (expo) {
                std::string path;
                unsigned from = 0, frames = 0;
                {
                    std::lock_guard<std::mutex> lk(s.m);
                    path = s.export_path;
                    from = s.export_from;
                    frames = s.export_frames;
                }
                do_export(path, from, frames);
                continue;
            }
            if (do_regen) {
                regen();
            } else if (do_rebuild) {
                rebuild();
            }
            double t = s.want_t.exchange(-1.0);
            if (t >= 0) render(t);
        }
    }

    // ------------------------------------------------------------------ gen
    void regen() {
        snap_params_lrc();
        if (lrc_cur.empty()) {
            s.log_line("歌词为空，跳过生成");
            return;
        }
        fs::create_directories(fs::u8path(work_dir));
        std::string lrc_path = (fs::path(fs::u8path(work_dir)) / "song.lrc").u8string();
        std::string scene_path = (fs::path(fs::u8path(work_dir)) / "scene.json").u8string();
        {
            std::ofstream f(fs::u8path(lrc_path), std::ios::binary);
            if (!f) {
                s.log_line("无法写入 " + lrc_path);
                return;
            }
            f.write(lrc_cur.data(), (std::streamsize)lrc_cur.size());
        }
        auto args = build_gen_args(lrc_path, scene_path, tpl, params_cur);
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(&a[0]);
        int rc = chamina::gen_main((int)argv.size(), argv.data());
        if (rc != 0) {
            s.log_line("场景生成失败（gen 退出码 " + std::to_string(rc) + "）——请检查歌词时间戳");
            return;
        }
        std::string scene;
        if (!chamina::read_file(scene_path.c_str(), scene)) {
            s.log_line("读取场景 JSON 失败");
            return;
        }
        try {
            json j = json::parse(scene);
            scene_full = j.dump();
            patch_scene(j, params_cur, params_cur.preview_scale, params_cur.draft);
            scene_preview = j.dump();
            // Timeline: background keyframe moments.
            std::vector<double> keys;
            if (j.contains("backgrounds") && j["backgrounds"].is_array())
                for (auto& k : j["backgrounds"])
                    if (k.contains("at") && k["at"].is_number()) keys.push_back(k["at"].get<double>());
            {
                std::lock_guard<std::mutex> lk(s.m);
                s.bg_key_times = std::move(keys);
            }
        } catch (const std::exception& e) {
            s.log_line(std::string("场景 JSON 解析失败: ") + e.what());
            return;
        }
        create_engine();
        s.log_line("场景已生成: " + std::to_string((int)params_cur.fps) + " fps");
    }

    void rebuild() {
        snap_params_lrc();
        if (scene_full.empty()) {
            regen();
            return;
        }
        try {
            json j = json::parse(scene_full);
            patch_scene(j, params_cur, params_cur.preview_scale, params_cur.draft);
            scene_preview = j.dump();
        } catch (const std::exception& e) {
            s.log_line(std::string("场景 JSON 解析失败: ") + e.what());
            return;
        }
        create_engine();
    }

    void create_engine() {
        if (eng) {
            chamina::engine_destroy(eng);
            eng = nullptr;
        }
        char err[512] = {0};
        const std::string env = (use_env && env_loaded) ? audio_env : "";
        chamina::Engine* e = chamina::engine_create(scene_preview.c_str(),
                                                    env.empty() ? nullptr : env.c_str(), err,
                                                    sizeof err);
        if (!e) {
            s.log_line(std::string("引擎创建失败: ") + err);
            std::lock_guard<std::mutex> lk(s.m);
            s.engine_ok = false;
            s.engine_err = err;
            return;
        }
        eng = e;
        {
            std::lock_guard<std::mutex> lk(s.m);
            s.engine_ok = true;
            s.engine_err.clear();
            s.eng_w = chamina::engine_width(e);
            s.eng_h = chamina::engine_height(e);
            s.eng_fps = chamina::engine_fps(e);
            s.eng_total = chamina::engine_total_frames(e);
            s.eng_dur = s.eng_fps ? (double)s.eng_total / s.eng_fps : 0;
            s.audio_env_ok = use_env && env_loaded;
        }
    }

    void render(double t) {
        if (!eng) return;
        last_t = t;
        size_t n = (size_t)chamina::engine_width(eng) * chamina::engine_height(eng) * 3;
        if (rgb_buf.size() != n) rgb_buf.resize(n);
        chamina::engine_render_rgb(eng, (float)t, rgb_buf.data());
        {
            std::lock_guard<std::mutex> lk(s.m);
            s.frame.assign(rgb_buf.begin(), rgb_buf.end());
            s.frame_w = chamina::engine_width(eng);
            s.frame_h = chamina::engine_height(eng);
            s.frame_dirty = true;
            s.rendered_t = t;
        }
    }

    std::vector<unsigned char> rgb_buf;

    // --------------------------------------------------------------- audio
    void gen_audio_env(const std::string& audio_path) {
        fs::create_directories(fs::u8path(work_dir));
        std::string env_path = (fs::path(fs::u8path(work_dir)) / "audio_env.json").u8string();
        std::string in = audio_path, out = env_path, fps = "60";
        const char* av[6] = {"audio", in.c_str(), "-o", out.c_str(), "--fps", fps.c_str()};
        s.log_line("正在分析音频（ffmpeg 解码…）");
        int rc = chamina::audio_main(6, (char**)av);
        if (rc != 0) {
            s.log_line("音频包络生成失败——预览将无频谱动画（需要 ffmpeg）");
            return;
        }
        std::string env;
        if (!chamina::read_file(env_path.c_str(), env)) {
            s.log_line("读取音频包络失败");
            return;
        }
        audio_env = env;
        env_loaded = true;
        double dur = 0;
        try {
            json j = json::parse(env);
            double f = j.value("fps", 0.0);
            double fr = j.value("frames", 0.0);
            if (f > 0) dur = fr / f;
        } catch (...) {}
        {
            std::lock_guard<std::mutex> lk(s.m);
            s.audio_dur = dur;
        }
        s.log_line("音频包络就绪 (" + format_time(dur) + ")");
        rebuild();
    }

    // -------------------------------------------------------------- export
    static void export_cb(void* user, unsigned frame, unsigned count) {
        Worker* w = (Worker*)user;
        auto now = std::chrono::steady_clock::now();
        double el = std::chrono::duration<double>(now - w->exp_t0).count();
        std::lock_guard<std::mutex> lk(w->s.m);
        w->s.exp.frame = frame;
        w->s.exp.total = count;
        w->s.exp.elapsed = el;
        w->s.exp.fps = el > 0 ? frame / el : 0;
        w->s.exp.eta = frame > 0 ? el / frame * (count - frame) : 0;
        if (w->s.export_cancel) w->cancel_flag = 1;
    }

    std::chrono::steady_clock::time_point exp_t0;
    volatile int cancel_flag = 0;

    void do_export(const std::string& path, unsigned from, unsigned frames) {
        if (scene_full.empty()) {
            s.log_line("还没有场景，无法导出");
            return;
        }
        std::string full;
        try {
            json j = json::parse(scene_full);
            patch_scene(j, params_cur, 1.0f, false);
            full = j.dump();
        } catch (const std::exception& e) {
            s.log_line(std::string("导出失败: ") + e.what());
            return;
        }
        char err[512] = {0};
        const std::string env = (use_env && env_loaded) ? audio_env : "";
        chamina::Engine* ex = chamina::engine_create(full.c_str(),
                                                     env.empty() ? nullptr : env.c_str(), err,
                                                     sizeof err);
        if (!ex) {
            s.log_line(std::string("导出引擎创建失败: ") + err);
            std::lock_guard<std::mutex> lk(s.m);
            s.exp.running = false;
            s.exp.result = 1;
            s.exp.message = err;
            return;
        }
        {
            std::lock_guard<std::mutex> lk(s.m);
            s.exp.running = true;
            s.exp.result = -1;
            s.exp.frame = 0;
            s.exp.total = 0;
            s.exp.message.clear();
        }
        cancel_flag = 0;
        exp_t0 = std::chrono::steady_clock::now();
        s.log_line("开始导出 → " + path);
        int rc = chamina::engine_encode_video_cb(ex, from, frames, path.c_str(), this, &export_cb,
                                                 &cancel_flag);
        chamina::engine_destroy(ex);
        std::string msg;
        if (rc == 0) msg = "导出完成 → " + path;
        else if (rc == 2) msg = "导出已取消（输出文件不完整）";
        else msg = "导出失败（退出码 " + std::to_string(rc) + "）——请检查 ffmpeg";
        s.log_line(msg);
        {
            std::lock_guard<std::mutex> lk(s.m);
            s.exp.running = false;
            s.exp.result = rc == 0 ? 0 : (rc == 2 ? 2 : 1);
            s.exp.message = msg;
        }
        // Restore the interactive preview engine.
        create_engine();
        render(last_t);
    }
};

Bridge::~Bridge() { stop(); }

void Bridge::start(const std::string& work_dir, const std::string& tpl_path, const Params& params,
                   const std::string& lrc) {
    fs::create_directories(fs::u8path(work_dir));
    {
        std::lock_guard<std::mutex> lk(s_.m);
        s_.params = params;
        s_.lrc = lrc;
    }
    th_ = std::thread([this, work_dir, tpl_path]() {
        Worker w(s_, work_dir, tpl_path, Params(), "");
        w.loop();
    });
}

void Bridge::stop() {
    {
        std::lock_guard<std::mutex> lk(s_.m);
        s_.quit = true;
    }
    s_.wake();
    if (th_.joinable()) th_.join();
}

} // namespace studio

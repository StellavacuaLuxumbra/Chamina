// ---------------------------------------------------------------------------
// studio_ui.cpp — toolbar, lyrics editor, preview viewport, style inspector.
// ---------------------------------------------------------------------------
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <string>
#include <thread>

#include "chamina.h"
#include "studio_theme.h"
#include "studio_timeline.h"
#include "studio_ui.h"

namespace studio {

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

static std::wstring utf8_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static std::string wide_utf8(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.pop_back();
    return s;
}

void push_text(ImVec4 c) { ImGui::PushStyleColor(ImGuiCol_Text, c); }
void pop_text() { ImGui::PopStyleColor(); }

void help_marker(const char* desc) {
    ImGui::SameLine();
    push_text(col::faint);
    ImGui::TextUnformatted("(?)");
    pop_text();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", desc);
}

bool accent_button(const char* label, const ImVec2& size) {
    ImGui::PushStyleColor(ImGuiCol_Button, col::accent_dim);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, with_alpha(col::accent, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, col::accent);
    ImGui::PushStyleColor(ImGuiCol_Border, col::accent);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
    bool r = ImGui::Button(label, size);
    ImGui::PopStyleColor(5);
    return r;
}

static bool icon_button(const char* icon, bool active, const char* tip) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, with_alpha(col::accent_dim, 0.55f));
        ImGui::PushStyleColor(ImGuiCol_Border, with_alpha(col::accent, 0.6f));
        ImGui::PushStyleColor(ImGuiCol_Text, col::accent);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, col::panel2);
        ImGui::PushStyleColor(ImGuiCol_Border, col::border);
        ImGui::PushStyleColor(ImGuiCol_Text, col::text);
    }
    bool r = ImGui::Button(icon, ImVec2(34, 26));
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    return r;
}

bool ui_slider(const char* label, float* v, float lo, float hi, const char* fmt) {
    ImGui::PushID(label);
    float lw = 96;
    ImGui::TextUnformatted(label);
    ImGui::SameLine(lw);
    ImGui::SetNextItemWidth(-1);
    bool changed = ImGui::SliderFloat("##v", v, lo, hi, fmt);
    ImGui::PopID();
    return changed;
}

bool ui_checkbox(const char* label, bool* v) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(150);
    bool changed = ImGui::Checkbox("##c", v);
    ImGui::PopID();
    return changed;
}

bool ui_combo(const char* label, int* idx, const char* const items[], int n) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(96);
    ImGui::SetNextItemWidth(-1);
    bool changed = ImGui::Combo("##c", idx, items, n);
    ImGui::PopID();
    return changed;
}

bool ui_color(const char* label, float* rgb) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    ImGui::SameLine(96);
    ImVec4 c(rgb[0], rgb[1], rgb[2], 1);
    bool changed = false;
    char id[64];
    snprintf(id, sizeof id, "##sw_%s", label);
    ImGui::ColorButton(id, c, ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoBorder |
                                  ImGuiColorEditFlags_NoTooltip,
                       ImVec2(26, 18));
    if (ImGui::IsItemClicked()) ImGui::OpenPopup("picker");
    if (ImGui::BeginPopup("picker")) {
        ImGui::SetNextItemWidth(210);
        float rgb2[3] = {rgb[0], rgb[1], rgb[2]};
        if (ImGui::ColorPicker3("##cp", rgb2,
                                ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoSidePreview |
                                    ImGuiColorEditFlags_NoSmallPreview)) {
            rgb[0] = rgb2[0];
            rgb[1] = rgb2[1];
            rgb[2] = rgb2[2];
            changed = true;
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    push_text(col::dim);
    ImGui::TextUnformatted(hex3(rgb).c_str());
    pop_text();
    ImGui::PopID();
    return changed;
}

bool ui_wants_text_input() { return ImGui::GetIO().WantTextInput; }

// ---------------------------------------------------------------------------
// file dialogs
// ---------------------------------------------------------------------------

static bool open_file_dialog(std::string& out, const wchar_t* filter, const wchar_t* title) {
    wchar_t buf[1024] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 1024;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return false;
    out = wide_utf8(buf);
    return true;
}

// ---------------------------------------------------------------------------
// toolbar
// ---------------------------------------------------------------------------

static void draw_toolbar(App& app, Bridge& bridge, ImFont* bold) {
    ImGui::BeginChild("toolbar", ImVec2(0, 48), ImGuiChildFlags_Borders, ImGuiWindowFlags_None);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();

    ImGui::PushFont(bold);
    push_text(col::accent);
    ImGui::TextUnformatted("◆ CHAMINA");
    pop_text();
    ImGui::SameLine();
    push_text(col::text);
    ImGui::TextUnformatted("STUDIO");
    pop_text();
    ImGui::PopFont();

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 14);
    // vertical separator
    ImVec2 sp = ImGui::GetCursorScreenPos();
    dl->AddLine(ImVec2(sp.x, p.y + 6), ImVec2(sp.x, p.y + 42), u32(col::border), 1);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12);

    if (ImGui::Button("打开歌词")) {
        std::string path;
        if (open_file_dialog(path, L"歌词 (*.lrc;*.txt)\0*.lrc;*.txt\0所有文件 (*.*)\0*.*\0",
                             L"打开歌词文件")) {
            std::string txt;
            if (chamina::read_file(path.c_str(), txt)) {
                app.lrc = txt;
                app.did_seek_first = false; // new song → jump to its first line
                app.mark_lrc_dirty();
            } else {
                bridge.shared().log_line("无法读取歌词文件: " + path);
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("打开音频")) {
        std::string path;
        if (open_file_dialog(path,
                             L"音频 (*.mp3;*.wav;*.m4a;*.flac;*.ogg)\0*.mp3;*.wav;*.m4a;*.flac;*.ogg\0"
                             L"所有文件 (*.*)\0*.*\0",
                             L"打开音频文件")) {
            if (app.audio_thread.joinable()) app.audio_thread.join();
            app.audio_path = path;
            app.playing = false;
            app.player.stop();
            bridge.set_audio_file(path);
            app.audio_loading = true;
            app.audio_done.store(false);
            app.audio_thread = std::thread([&app]() {
                std::string err;
                bool ok = app.player.load(app.audio_path, err);
                app.audio_err = err;
                app.audio_ok.store(ok);
                app.audio_done.store(true);
            });
        }
    }
    if (!app.audio_path.empty() && !app.audio_loading && app.audio_done.load()) {
        ImGui::SameLine();
        push_text(col::dim);
        std::string name = app.audio_path;
        size_t slash = name.find_last_of("/\\");
        if (slash != std::string::npos) name = name.substr(slash + 1);
        ImGui::TextUnformatted(("♪ " + name).c_str());
        pop_text();
    }
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 14);
    sp = ImGui::GetCursorScreenPos();
    dl->AddLine(ImVec2(sp.x, p.y + 6), ImVec2(sp.x, p.y + 42), u32(col::border), 1);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12);

    // transport
    if (icon_button("⏮", false, "回到开头")) {
        app.t = 0;
        if (app.player.loaded()) app.player.seek(0);
    }
    ImGui::SameLine();
    if (icon_button(app.playing ? "⏸" : "▶", app.playing, app.playing ? "暂停 (空格)" : "播放 (空格)"))
        app.playing = !app.playing;
    ImGui::SameLine();
    if (icon_button("⏹", false, "停止")) {
        app.playing = false;
        app.t = 0;
        if (app.player.loaded()) {
            app.player.stop();
            app.player.seek(0);
        }
    }
    ImGui::SameLine();
    push_text(col::text);
    ImGui::TextUnformatted((format_time_ms(app.t) + " / " + format_time(app.eng_dur)).c_str());
    pop_text();

    // right side
    float rx = ImGui::GetWindowWidth() - 460;
    if (rx > ImGui::GetCursorPosX() + 60) {
        ImGui::SetCursorPosX(rx);
        push_text(col::dim);
        ImGui::TextUnformatted("画质");
        pop_text();
        ImGui::SameLine();
        static const char* quals[] = {"50%", "25%", "100%"};
        ImGui::SetNextItemWidth(64);
        if (ImGui::Combo("##q", &app.quality, quals, 3)) {
            static const float scales[] = {0.5f, 0.25f, 1.0f};
            app.params.preview_scale = scales[app.quality];
            bridge.set_params(app.params);
            bridge.request_rebuild();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(16);
        if (ImGui::Checkbox("##draft", &app.params.draft)) {
            bridge.set_params(app.params);
            bridge.request_rebuild();
        }
        ImGui::SameLine();
        push_text(col::dim);
        ImGui::TextUnformatted("草稿");
        pop_text();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(20);
        if (ImGui::Checkbox("##log", &app.show_log)) {}
        ImGui::SameLine();
        push_text(col::dim);
        ImGui::TextUnformatted("日志");
        pop_text();
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 96);
        if (accent_button("导出 MP4", ImVec2(90, 28))) app.export_open = true;
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// lyrics panel (left)
// ---------------------------------------------------------------------------

static int lrc_resize_cb(ImGuiInputTextCallbackData* d) {
    std::string* s = (std::string*)d->UserData;
    if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        s->resize((size_t)d->BufTextLen + 1);
        d->Buf = &(*s)[0];
    }
    return 0;
}

static void draw_lyrics(App& app, Bridge& bridge, float width) {
    ImGui::BeginChild("lyrics", ImVec2(width, 0), ImGuiChildFlags_Borders);
    ImGui::TextUnformatted("歌词 LYRICS");
    ImGui::SameLine();
    push_text(col::faint);
    ImGui::TextUnformatted("· 可直接粘贴纯文本");
    pop_text();
    ImGui::Spacing();

    if (!app.example_lrc.empty()) {
        if (ImGui::Button("示例歌词", ImVec2(86, 24))) {
            std::string txt;
            if (chamina::read_file(app.example_lrc.c_str(), txt)) {
                app.lrc = txt;
                app.did_seek_first = false;
                app.mark_lrc_dirty();
            }
        }
        ImGui::SameLine();
    }
    if (ImGui::Button("自动时间戳", ImVec2(86, 24))) {
        app.lrc = stamp_lrc(app.lrc, 4.0);
        app.mark_lrc_dirty();
    }
    ImGui::SameLine();
    if (ImGui::Button("重新生成", ImVec2(86, 24))) {
        app.lrc_dirty = false;
        bridge.set_lrc(app.lrc);
        bridge.set_params(app.params);
        bridge.request_regen();
    }

    ImGui::Separator();
    float editor_h = ImGui::GetContentRegionAvail().y - 210;
    if (editor_h < 120) editor_h = 120;
    if (app.lrc.capacity() < 4096) app.lrc.reserve(65536);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, col::bg);
    if (ImGui::InputTextMultiline("##lrc_edit", &app.lrc[0], app.lrc.capacity() + 1,
                                  ImVec2(-1, editor_h),
                                  ImGuiInputTextFlags_CallbackResize, &lrc_resize_cb, &app.lrc))
        app.mark_lrc_dirty();
    ImGui::PopStyleColor();
    app.lrc.resize(strlen(app.lrc.c_str()));

    ImGui::Spacing();
    push_text(col::dim);
    ImGui::TextUnformatted("时间线速览 · 点击跳转");
    pop_text();
    ImGui::Separator();
    ImGui::BeginChild("lrc_list", ImVec2(0, 0), ImGuiChildFlags_Borders);
    auto lines = parse_lrc(app.lrc);
    int i = 0;
    for (auto& l : lines) {
        if (l.time < 0) {
            i++;
            continue;
        }
        char label[64];
        snprintf(label, sizeof label, "%s  %s##l%d", format_time(l.time).c_str(),
                 l.text.empty() ? "…" : l.text.substr(0, 12).c_str(), i);
        if (ImGui::Selectable(label, false, ImGuiSelectableFlags_AllowDoubleClick)) {
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                app.t = l.time;
                if (app.player.loaded()) app.player.seek(l.time);
            }
        }
        i++;
    }
    ImGui::EndChild();
    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// style inspector (right)
// ---------------------------------------------------------------------------

static void draw_inspector(App& app, Bridge& bridge, float width, ImFont* bold) {
    ImGui::BeginChild("inspector", ImVec2(width, 0), ImGuiChildFlags_Borders);
    Params& p = app.params;
    auto S = [&](bool changed) {
        if (changed) app.mark_params_dirty();
    };

    ImGui::PushFont(bold);
    ImGui::TextUnformatted("风格 STYLE");
    ImGui::PopFont();
    ImGui::SameLine();
    push_text(col::faint);
    ImGui::TextUnformatted("· 改动后自动重生成");
    pop_text();
    ImGui::Separator();
    ImGui::Spacing();

    // ---- preset cards ----
    if (ImGui::CollapsingHeader("情绪预设", ImGuiTreeNodeFlags_DefaultOpen)) {
        for (int id = 1; id <= 5; id++) {
            const Preset& ps = preset_info(id);
            bool sel = p.preset == id;
            if (sel) {
                ImGui::PushStyleColor(ImGuiCol_Button, with_alpha(col::accent_dim, 0.75f));
                ImGui::PushStyleColor(ImGuiCol_Border, col::accent);
            } else {
                ImGui::PushStyleColor(ImGuiCol_Button, col::panel2);
                ImGui::PushStyleColor(ImGuiCol_Border, col::border);
            }
            char label[64];
            snprintf(label, sizeof label, "%s##preset%d", ps.name, id);
            if (ImGui::Button(label, ImVec2(98, 30))) {
                apply_preset(id, p);
                S(true);
            }
            ImGui::PopStyleColor(2);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ps.desc);
            if (id != 3) ImGui::SameLine();
        }
        ImGui::Spacing();
    }

    // ---- text ----
    if (ImGui::CollapsingHeader("文字", ImGuiTreeNodeFlags_DefaultOpen)) {
        S(ui_slider("字号", &p.size, 0.8f, 8.0f));
        S(ui_slider("纵向位置", &p.y, -6.0f, 6.0f));
        S(ui_slider("厚度", &p.depth, 0.0f, 1.2f));
        S(ui_slider("发光强度", &p.strength, 0.2f, 3.0f));
        S(ui_slider("描边宽度", &p.outline_w, 0.0f, 0.12f, "%.3f"));
        S(ui_color("文字颜色", p.text_color));
        S(ui_color("描边颜色", p.outline_color));
        ImGui::Spacing();
    }

    // ---- motion ----
    if (ImGui::CollapsingHeader("运动")) {
        static const char* ents[] = {"无", "下落", "滑入", "弹出", "过冲"};
        int ent = (int)p.entrance;
        if (ui_combo("入场动画", &ent, ents, 5)) {
            p.entrance = (Entrance)ent;
            S(true);
        }
        S(ui_slider("逐字间隔", &p.stagger, 0.0f, 0.6f, "%.3f"));
        S(ui_slider("抖动幅度", &p.jitter, 0.0f, 1.5f));
        if (p.jitter > 0) S(ui_checkbox("节奏点爆发", &p.jitter_hit));
        S(ui_slider("波浪幅度", &p.wave, 0.0f, 1.0f));
        if (p.wave > 0) S(ui_checkbox("节奏点爆发", &p.wave_hit));
        ImGui::Spacing();
    }

    // ---- camera ----
    if (ImGui::CollapsingHeader("相机")) {
        S(ui_slider("机位半径", &p.radius, 8.0f, 32.0f));
        S(ui_slider("环绕漂移", &p.yaw_drift, 0.0f, 0.15f, "%.3f"));
        S(ui_slider("推拉 dolly", &p.dolly, -6.0f, 6.0f));
        S(ui_slider("升降 crane", &p.crane, -6.0f, 6.0f));
        S(ui_slider("震动", &p.shake, 0.0f, 0.1f, "%.3f"));
        if (p.shake > 0) S(ui_checkbox("节奏点震动", &p.shake_hit));
        ImGui::Spacing();
    }

    // ---- stage ----
    if (ImGui::CollapsingHeader("舞台背景", ImGuiTreeNodeFlags_DefaultOpen)) {
        S(ui_color("背景 · 上", p.bg_top));
        S(ui_color("背景 · 下", p.bg_bottom));
        S(ui_color("背景 · 强调", p.bg_accent));
        S(ui_slider("星云", &p.nebula, 0.0f, 1.0f));
        S(ui_slider("星点", &p.stars, 0.0f, 1.0f));
        S(ui_slider("漂移速度", &p.drift, 0.0f, 2.0f));
        ImGui::Spacing();
    }

    // ---- fx ----
    if (ImGui::CollapsingHeader("特效", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ui_checkbox("特效开关", &p.fx)) {
            S(true);
            bridge.set_params(p);
            bridge.request_rebuild();
        }
        if (p.fx) {
            S(ui_slider("暗角", &p.vignette, 0.0f, 0.8f));
            S(ui_slider("饱和度", &p.sat, 0.8f, 1.3f, "%.3f"));
            S(ui_slider("色差", &p.chromatic, 0.0f, 0.004f, "%.4f"));
            S(ui_slider("闪白", &p.flash, 0.0f, 0.5f));
            S(ui_slider("冲击推近", &p.punch, 0.0f, 0.8f));
        }
        S(ui_slider("辉光 bloom", &p.bloom, 0.0f, 0.8f));
        if (ui_checkbox("景深 DOF", &p.dof)) {
            S(true);
            bridge.set_params(p);
            bridge.request_rebuild();
        }
        ImGui::Spacing();
    }

    // ---- timing ----
    if (ImGui::CollapsingHeader("时间")) {
        S(ui_slider("偏移", &p.offset, -10.0f, 10.0f));
        S(ui_slider("淡入", &p.fade_in, 0.0f, 3.0f));
        S(ui_slider("淡出", &p.fade_out, 0.0f, 3.0f));
        S(ui_slider("片尾留白", &p.tail, 0.0f, 12.0f));
        static const char* fpss[] = {"30", "60"};
        int f = p.fps == 60 ? 1 : 0;
        if (ui_combo("帧率", &f, fpss, 2)) {
            p.fps = f == 1 ? 60 : 30;
            S(true);
        }
        ImGui::Spacing();
    }

    // ---- cards ----
    if (ImGui::CollapsingHeader("片头片尾卡片")) {
        auto card_input = [&](const char* label, char* buf, size_t n, std::string& dst) {
            ImGui::PushID(label);
            ImGui::TextUnformatted(label);
            ImGui::SameLine(96);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputText("##t", buf, n)) {
                dst = buf;
                S(true);
            }
            ImGui::PopID();
        };
        card_input("标题", app.card_title, sizeof app.card_title, p.title);
        card_input("副标题", app.card_subtitle, sizeof app.card_subtitle, p.subtitle);
        card_input("片尾文字", app.card_outro, sizeof app.card_outro, p.outro_text);
        card_input("祝福语", app.card_wish, sizeof app.card_wish, p.outro_wish);
        ImGui::Spacing();
    }

    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// preview viewport (centre)
// ---------------------------------------------------------------------------

static void draw_preview(App& app, Bridge& bridge, float width) {
    ImGui::BeginChild("preview", ImVec2(width, 0), ImGuiChildFlags_Borders);
    ImVec2 avail = ImGui::GetContentRegionAvail();
    const float m = 18;
    ImVec2 inner(avail.x - m * 2, avail.y - m * 2);
    if (inner.x < 100) inner.x = 100;
    if (inner.y < 80) inner.y = 80;
    const float aspect = 16.0f / 9.0f;
    float w = inner.x, h = w / aspect;
    if (h > inner.y) {
        h = inner.y;
        w = h * aspect;
    }
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    p0.x += m + (inner.x - w) * 0.5f;
    p0.y += m + (inner.y - h) * 0.5f;
    ImVec2 p1(p0.x + w, p0.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // frame + soft shadow (stacked translucent layers)
    for (int i = 3; i >= 1; i--)
        dl->AddRectFilled(ImVec2(p0.x + i * 1.5f, p0.y + 6 + i * 1.5f),
                          ImVec2(p1.x + i * 1.5f, p1.y + 6 + i * 1.5f),
                          IM_COL32(0, 0, 0, (int)(38 / (double)i)), 14.0f);
    dl->AddRectFilled(p0, p1, IM_COL32(4, 6, 12, 255), 12.0f);
    if (app.tex) {
        dl->AddImageRounded(app.tex, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 12.0f);
    } else {
        push_text(col::faint);
        ImGui::SetCursorScreenPos(ImVec2(p0.x + w * 0.5f - 140, p0.y + h * 0.5f - 10));
        ImGui::TextUnformatted("打开歌词开始创作 · 或加载示例");
        pop_text();
    }
    dl->AddRect(p0, p1, u32(col::border), 12.0f, 0, 1.5f);

    // badges
    if (app.engine_ok) {
        char badge[64];
        snprintf(badge, sizeof badge, "%d×%d · %ufps", app.eng_w, app.eng_h, app.eng_fps);
        ImVec2 bs = ImGui::CalcTextSize(badge);
        ImVec2 b0(p0.x + 14, p0.y + 12);
        ImVec2 b1(b0.x + bs.x + 16, b0.y + 22);
        dl->AddRectFilled(b0, b1, IM_COL32(8, 10, 18, 200), 8.0f);
        dl->AddRect(b0, b1, u32(col::border), 8.0f, 0, 1.0f);
        push_text(col::dim);
        ImGui::SetCursorScreenPos(ImVec2(b0.x + 8, b0.y + 4));
        ImGui::TextUnformatted(badge);
        pop_text();

        char tb[64];
        snprintf(tb, sizeof tb, "%s%s", format_time_ms(app.t).c_str(),
                 app.playing ? "  ▶ 播放中" : "  ❚❚ 暂停");
        ImVec2 ts = ImGui::CalcTextSize(tb);
        ImVec2 t0(p1.x - ts.x - 24, p1.y - 12 - 22);
        dl->AddRectFilled(ImVec2(t0.x - 8, t0.y - 4), ImVec2(p1.x - 10, t0.y + 18),
                          IM_COL32(8, 10, 18, 200), 8.0f);
        push_text(col::dim);
        ImGui::SetCursorScreenPos(t0);
        ImGui::TextUnformatted(tb);
        pop_text();
    }

    // drag to scrub
    if (ImGui::IsMouseHoveringRect(p0, p1) && app.engine_ok && app.eng_dur > 0) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
            app.scrubbing = true;
            float frac = (ImGui::GetMousePos().x - p0.x) / w;
            frac = std::clamp(frac, 0.0f, 1.0f);
            app.t = frac * app.eng_dur;
            if (app.player.loaded()) app.player.seek(app.t);
        }
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) app.scrubbing = false;
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// root
// ---------------------------------------------------------------------------

void App::mark_params_dirty() {
    params_dirty = true;
    params_dirty_at = ImGui::GetTime();
}
void App::mark_lrc_dirty() {
    lrc_dirty = true;
    lrc_dirty_at = ImGui::GetTime();
}

void draw_app(App& app, Bridge& bridge, UploadFn upload, void* upload_user, ImFont* bold) {
    ImGuiIO& io = ImGui::GetIO();
    Shared& s = bridge.shared();

    // ---- fresh frames → GPU texture ----
    {
        std::lock_guard<std::mutex> lk(s.m);
        app.engine_ok = s.engine_ok;
        app.eng_w = s.eng_w;
        app.eng_h = s.eng_h;
        app.eng_fps = s.eng_fps;
        app.eng_total = s.eng_total;
        app.eng_dur = s.eng_dur;
        if (s.frame_dirty) {
            s.frame_dirty = false;
            if (upload) upload(s.frame.data(), s.frame_w, s.frame_h, upload_user);
        }
    }

    // ---- debounced regen ----
    double now = ImGui::GetTime();
    if (app.lrc_dirty && now - app.lrc_dirty_at > 0.35) {
        app.lrc_dirty = false;
        auto lines = parse_lrc(app.lrc);
        bool any_stamped = false;
        for (auto& l : lines)
            if (l.time >= 0) any_stamped = true;
        if (!any_stamped) app.lrc = stamp_lrc(app.lrc, 4.0); // never let gen fail
        bridge.set_lrc(app.lrc);
        bridge.request_regen();
    }
    if (app.params_dirty && now - app.params_dirty_at > 0.30) {
        app.params_dirty = false;
        bridge.set_params(app.params);
        bridge.request_regen();
    }

    // ---- audio load completion ----
    if (app.audio_loading && app.audio_done.load()) {
        app.audio_loading = false;
        if (app.audio_thread.joinable()) app.audio_thread.join();
        if (!app.audio_ok.load()) bridge.shared().log_line("音频加载失败: " + app.audio_err);
        else bridge.shared().log_line("音频已加载 (" + format_time(app.player.duration()) + ")");
    }

    // ---- first engine ready: jump to the first lyric line so the preview
    // shows actual content instead of an empty intro ----
    if (!app.did_seek_first && app.engine_ok && app.eng_dur > 0) {
        auto lines = parse_lrc(app.lrc);
        double first = -1;
        for (auto& l : lines)
            if (l.time >= 0) {
                first = l.time;
                break;
            }
        if (first >= 0) {
            app.t = std::min(first + 1.0, app.eng_dur - 0.5);
            if (app.t < 0) app.t = 0;
            if (app.player.loaded()) app.player.seek(app.t);
        }
        app.did_seek_first = true;
    }

    // ---- playback clock ----
    if (app.playing) {
        app.player.tick();
        if (app.player.loaded() && app.player.playing()) {
            app.t = app.player.position();
        } else {
            app.t += io.DeltaTime;
            if (app.eng_dur > 0 && app.t >= app.eng_dur) {
                app.t = app.eng_dur;
                app.playing = false;
            }
        }
    }

    // Any movement of the playhead asks the worker for a fresh frame
    // (latest-wins on the worker side).
    if (app.t != app.last_t_seen) {
        bridge.request_frame(app.t);
        app.last_t_seen = app.t;
        app.last_request = app.t;
    }

    // ---- keyboard ----
    if (!ui_wants_text_input()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) app.playing = !app.playing;
        if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) {
            app.t = 0;
            if (app.player.loaded()) app.player.seek(0);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
            app.t = std::max(0.0, app.t - 0.5);
            if (app.player.loaded()) app.player.seek(app.t);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
            app.t = std::min(app.eng_dur > 0 ? app.eng_dur : 1e9, app.t + 0.5);
            if (app.player.loaded()) app.player.seek(app.t);
        }
    }

    // ---- root window ----
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar(3);

    draw_toolbar(app, bridge, bold);
    ImGui::BeginChild("body", ImVec2(0, -96), ImGuiChildFlags_None);
    // Explicit three-column layout: lyrics | preview | inspector. The preview
    // must never use fill-width (0,0), or the inspector wraps below it.
    float lyr_w = 300, insp_w = 340;
    float prev_w = ImGui::GetContentRegionAvail().x - lyr_w - insp_w;
    if (prev_w < 300) prev_w = 300;
    draw_lyrics(app, bridge, lyr_w);
    ImGui::SameLine();
    draw_preview(app, bridge, prev_w);
    ImGui::SameLine();
    draw_inspector(app, bridge, insp_w, bold);
    ImGui::EndChild();
    draw_timeline(app, bridge);
    draw_export_dialog(app, bridge);
    draw_log_window(app, bridge);

    ImGui::End();
}

} // namespace studio

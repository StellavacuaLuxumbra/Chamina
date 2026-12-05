// ---------------------------------------------------------------------------
// studio_timeline.cpp — timeline strip, export modal, log window.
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
#include <cstdio>
#include <string>
#include <vector>

#include "studio_theme.h"
#include "studio_timeline.h"

namespace studio {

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

bool save_file_dialog(std::string& out, const wchar_t* filter, const wchar_t* title,
                      const wchar_t* def) {
    wchar_t buf[1024] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.lpstrDefExt = def;
    ofn.nMaxFile = 1024;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return false;
    out = wide_utf8(buf);
    if (out.size() < 5 || out.substr(out.size() - 4) != ".mp4") out += ".mp4";
    return true;
}

// ---------------------------------------------------------------------------
// timeline
// ---------------------------------------------------------------------------

void draw_timeline(App& app, Bridge& bridge) {
    Shared& s = bridge.shared();
    ImGui::BeginChild("timeline", ImVec2(0, 96), ImGuiChildFlags_Borders);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float W = ImGui::GetContentRegionAvail().x;
    if (W < 200) {
        ImGui::EndChild();
        return;
    }
    double dur = app.eng_dur > 0 ? app.eng_dur : 1.0;
    const float left = 10, right = W - 10;
    auto X = [&](double t) { return left + (float)(t / dur) * (right - left); };

    // track body
    ImVec2 tb(p0.x, p0.y + 22);
    ImVec2 te(p0.x + W, p0.y + 58);
    dl->AddRectFilled(tb, te, IM_COL32(13, 16, 24, 255), 8.0f);
    dl->AddRect(tb, te, u32(col::border), 8.0f, 0, 1.0f);

    // ruler ticks (adaptive step)
    double step = 5;
    if (dur > 240) step = 30;
    else if (dur > 90) step = 10;
    else if (dur <= 30) step = 2;
    for (double t = 0; t <= dur + 1e-6; t += step) {
        float x = X(t);
        dl->AddLine(ImVec2(x, tb.y), ImVec2(x, tb.y + 6), u32(col::border_hi), 1.0f);
        char label[16];
        snprintf(label, sizeof label, "%.0f", t);
        dl->AddText(ImVec2(x + 3, p0.y), IM_COL32(110, 120, 140, 255), label);
    }

    // lyric line bars
    auto lines = parse_lrc(app.lrc);
    int cur = -1;
    for (size_t i = 0; i < lines.size(); i++) {
        if (lines[i].time < 0) continue;
        if (lines[i].time <= app.t) cur = (int)i;
    }
    for (size_t i = 0; i < lines.size(); i++) {
        if (lines[i].time < 0) continue;
        double start = lines[i].time;
        double end = dur;
        for (size_t j = i + 1; j < lines.size(); j++)
            if (lines[j].time >= 0) {
                end = lines[j].time;
                break;
            }
        if (end > dur) end = dur;
        if (start >= dur) break;
        float x0 = X(start), x1 = X(end);
        if (x1 - x0 < 3) x1 = x0 + 3;
        bool active = (int)i == cur;
        ImU32 c = active ? IM_COL32(79, 156, 255, 200) : IM_COL32(79, 156, 255, 60);
        dl->AddRectFilled(ImVec2(x0, tb.y + 8), ImVec2(x1, tb.y + 28), c, 3.0f);
        if (active) dl->AddRect(ImVec2(x0, tb.y + 8), ImVec2(x1, tb.y + 28),
                                IM_COL32(120, 180, 255, 220), 3.0f, 0, 1.0f);
    }

    // background keyframe diamonds
    {
        std::vector<double> keys;
        {
            std::lock_guard<std::mutex> lk(s.m);
            keys = s.bg_key_times;
        }
        for (double k : keys) {
            float x = X(k);
            ImVec2 c(x, tb.y + 16);
            dl->AddTriangleFilled(ImVec2(c.x, c.y - 4), ImVec2(c.x + 4, c.y),
                                  ImVec2(c.x, c.y + 4), IM_COL32(150, 120, 255, 255));
            dl->AddTriangleFilled(ImVec2(c.x - 4, c.y), ImVec2(c.x, c.y - 4),
                                  ImVec2(c.x, c.y + 4), IM_COL32(150, 120, 255, 255));
        }
    }

    // playhead
    float px = X(app.t);
    dl->AddLine(ImVec2(px, p0.y + 14), ImVec2(px, p0.y + 62), IM_COL32(79, 156, 255, 255), 2.0f);
    dl->AddTriangleFilled(ImVec2(px - 6, p0.y + 14), ImVec2(px + 6, p0.y + 14),
                          ImVec2(px, p0.y + 26), IM_COL32(79, 156, 255, 255));

    // current line label
    if (cur >= 0 && !lines[(size_t)cur].text.empty()) {
        char label[96];
        snprintf(label, sizeof label, "%s  %s", format_time(lines[(size_t)cur].time).c_str(),
                 lines[(size_t)cur].text.c_str());
        push_text(col::dim);
        ImGui::SetCursorPos(ImVec2(14, 62));
        ImGui::TextUnformatted(label);
        pop_text();
    }

    // interaction: click / drag anywhere on the strip seeks
    ImVec2 trk_min(left, p0.y + 10), trk_max(right, p0.y + 64);
    if (ImGui::IsMouseHoveringRect(trk_min, trk_max)) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) ||
            ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            float frac = std::clamp((ImGui::GetMousePos().x - left) / (right - left), 0.0f, 1.0f);
            app.t = frac * dur;
            if (app.player.loaded()) app.player.seek(app.t);
            bridge.request_frame(app.t);
            app.last_request = app.t;
        }
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// export dialog
// ---------------------------------------------------------------------------

void draw_export_dialog(App& app, Bridge& bridge) {
    if (!app.export_open) return;
    Shared& s = bridge.shared();
    ImGui::OpenPopup("导出 MP4##exp");
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_FirstUseEver);
    if (!ImGui::BeginPopupModal("导出 MP4##exp", &open, ImGuiWindowFlags_AlwaysAutoResize)) {
        app.export_open = false;
        return;
    }
    if (!open) app.export_open = false;

    if (app.export_path[0] == '\0') snprintf(app.export_path, sizeof app.export_path, "final.mp4");

    ImGui::TextUnformatted("输出文件");
    ImGui::SameLine(110);
    ImGui::SetNextItemWidth(300);
    ImGui::InputText("##exp_path", app.export_path, sizeof app.export_path);
    ImGui::SameLine();
    if (ImGui::Button("浏览…")) {
        std::string path;
        if (save_file_dialog(path, L"MP4 视频 (*.mp4)\0*.mp4\0", L"导出 MP4", L"mp4"))
            snprintf(app.export_path, sizeof app.export_path, "%s", path.c_str());
    }

    ImGui::TextUnformatted("起始时间 (秒)");
    ImGui::SameLine(110);
    ImGui::SetNextItemWidth(120);
    ImGui::InputFloat("##exp_from", &app.export_from, 0.0f, 0.0f, "%.2f");
    ImGui::TextUnformatted("帧数 (0=片尾)");
    ImGui::SameLine(110);
    ImGui::SetNextItemWidth(120);
    ImGui::InputInt("##exp_frames", &app.export_frames);
    if (app.export_frames < 0) app.export_frames = 0;
    if (app.export_from < 0) app.export_from = 0;

    push_text(col::faint);
    ImGui::TextWrapped("输出分辨率 1920×1080 · 帧率 %u fps · 需要 ffmpeg（CHAMINA_FFMPEG 或 PATH）",
                       app.eng_fps);
    pop_text();

    ImGui::Separator();
    ImGui::Spacing();

    // Snapshot the export state once (worker writes it under s.m).
    ExportProgress exp;
    {
        std::lock_guard<std::mutex> lk(s.m);
        exp = s.exp;
    }

    if (exp.running) {
        float frac = exp.total ? (float)exp.frame / exp.total : 0.0f;
        char prog[64];
        snprintf(prog, sizeof prog, "%u / %u", exp.frame, exp.total);
        ImGui::ProgressBar(frac, ImVec2(-1, 18), prog);
        ImGui::Spacing();
        char info[128];
        snprintf(info, sizeof info, "%.1f fps · 已用 %s · 剩余 %s", exp.fps,
                 format_time(exp.elapsed).c_str(), format_time(exp.eta).c_str());
        push_text(col::dim);
        ImGui::TextUnformatted(info);
        pop_text();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, with_alpha(col::red, 0.35f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, with_alpha(col::red, 0.55f));
        ImGui::PushStyleColor(ImGuiCol_Border, col::red);
        if (ImGui::Button("取消导出", ImVec2(120, 28))) bridge.cancel_export();
        ImGui::PopStyleColor(3);
    } else if (exp.result >= 0) {
        push_text(exp.result == 0 ? col::green : (exp.result == 2 ? col::amber : col::red));
        ImGui::TextWrapped("%s", exp.message.c_str());
        pop_text();
        ImGui::Spacing();
        if (exp.result == 0 && ImGui::Button("打开所在文件夹", ImVec2(140, 28))) {
            std::wstring p = utf8_wide(app.export_path);
            for (auto& c : p)
                if (c == L'/') c = L'\\';
            ShellExecuteW(nullptr, L"open", L"explorer.exe",
                          (L"/select,\"" + p + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        }
        ImGui::SameLine();
        if (ImGui::Button("关闭", ImVec2(80, 28))) {
            {
                std::lock_guard<std::mutex> lk(s.m);
                s.exp.result = -1;
            }
            app.export_open = false;
        }
    } else {
        if (!app.engine_ok) {
            push_text(col::amber);
            ImGui::TextUnformatted("场景尚未就绪，请先生成场景");
            pop_text();
            ImGui::Spacing();
        }
        bool can = app.engine_ok && app.export_path[0] != '\0';
        if (!can) ImGui::BeginDisabled();
        if (accent_button("开始导出", ImVec2(160, 30))) {
            unsigned fps = app.eng_fps ? app.eng_fps : 30;
            unsigned from = (unsigned)(app.export_from * fps + 0.5);
            bridge.request_export(app.export_path, from, (unsigned)app.export_frames);
        }
        if (!can) ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("取消", ImVec2(80, 30))) app.export_open = false;
    }

    ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// log window
// ---------------------------------------------------------------------------

void draw_log_window(App& app, Bridge& bridge) {
    if (!app.show_log) return;
    Shared& s = bridge.shared();
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowSize(ImVec2(520, 240), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 560, io.DisplaySize.y - 340),
                            ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("运行日志", &app.show_log)) {
        ImGui::End();
        return;
    }
    std::vector<std::string> lines;
    {
        std::lock_guard<std::mutex> lk(s.m);
        lines = s.log;
    }
    ImGui::BeginChild("log_scroll", ImVec2(0, -32), ImGuiChildFlags_Borders);
    push_text(col::dim);
    for (auto it = lines.rbegin(); it != lines.rend(); ++it) ImGui::TextUnformatted(it->c_str());
    pop_text();
    ImGui::EndChild();
    if (ImGui::Button("清除")) {
        std::lock_guard<std::mutex> lk(s.m);
        s.log.clear();
    }
    ImGui::End();
}

} // namespace studio

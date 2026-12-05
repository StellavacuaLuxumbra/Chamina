// ---------------------------------------------------------------------------
// studio_main.cpp — Chamina Studio entry point: Win32 window, D3D11 device,
// ImGui backends, preview texture upload, main loop, and a --shot self-check
// mode that renders a few UI frames and dumps a PNG (used by CI/agents).
// ---------------------------------------------------------------------------
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <shellapi.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

// ImGui 1.93 declares the wndproc hook inside a '#if 0' block — copy the
// forward declaration here (as the backend header instructs).
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam,
                                                             LPARAM lParam);

#include "chamina.h"
#include "studio_audio.h"
#include "studio_bridge.h"
#include "studio_common.h"
#include "studio_theme.h"
#include "studio_ui.h"

// stb_image_write is compiled inside the chamina implementation TU.
extern "C" int stbi_write_png(const char* filename, int w, int h, int comp, const void* data,
                              int stride);
extern "C" int stbi_write_png_to_func(void (*func)(void* context, void* data, int size),
                                      void* context, int w, int h, int comp, const void* data,
                                      int stride);

namespace fs = std::filesystem;
using namespace studio;

static std::wstring utf8_to_wide(const std::string& s); // defined below (capture uses it)

// ---------------------------------------------------------------------------
// D3D11 + texture state
// ---------------------------------------------------------------------------

struct Gfx {
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGISwapChain* sc = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    ID3D11Texture2D* tex = nullptr;          // preview texture (DEFAULT)
    ID3D11ShaderResourceView* srv = nullptr;
    int tex_w = 0, tex_h = 0;
    std::vector<unsigned char> rgba;
    HWND hwnd = nullptr;
    bool vsync = true;
};

static Gfx g;

static void release_tex() {
    if (g.srv) {
        g.srv->Release();
        g.srv = nullptr;
    }
    if (g.tex) {
        g.tex->Release();
        g.tex = nullptr;
    }
    g.tex_w = g.tex_h = 0;
}

static bool create_swapchain() {
    RECT rc;
    GetClientRect(g.hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0) w = 8;
    if (h <= 0) h = 8;

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferDesc.Width = (UINT)w;
    sd.BufferDesc.Height = (UINT)h;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.OutputWindow = g.hwnd;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &g.sc,
        &g.dev, &fl, &g.ctx);
    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &g.sc,
            &g.dev, &fl, &g.ctx);
    }
    if (FAILED(hr)) return false;

    ID3D11Texture2D* bb = nullptr;
    g.sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb);
    if (!bb) return false;
    g.dev->CreateRenderTargetView(bb, nullptr, &g.rtv);
    bb->Release();
    return g.rtv != nullptr;
}

static void resize_swapchain() {
    if (!g.sc || !g.dev) return;
    if (g.rtv) {
        g.rtv->Release();
        g.rtv = nullptr;
    }
    g.ctx->OMSetRenderTargets(0, nullptr, nullptr);
    g.ctx->Flush();
    RECT rc;
    GetClientRect(g.hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    g.sc->ResizeBuffers(0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0);
    ID3D11Texture2D* bb = nullptr;
    g.sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb);
    if (bb) {
        g.dev->CreateRenderTargetView(bb, nullptr, &g.rtv);
        bb->Release();
    }
}

// RGB24 → GPU texture (called from the UI thread when the worker has a new
// frame). Recreates the texture when the preview resolution changes.
static void upload_frame(const unsigned char* rgb, int w, int h, void* user) {
    App* app = (App*)user;
    if (!g.dev || w <= 0 || h <= 0) return;
    if (g.tex_w != w || g.tex_h != h) {
        release_tex();
        D3D11_TEXTURE2D_DESC d{};
        d.Width = (UINT)w;
        d.Height = (UINT)h;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g.dev->CreateTexture2D(&d, nullptr, &g.tex))) return;
        if (FAILED(g.dev->CreateShaderResourceView(g.tex, nullptr, &g.srv))) {
            g.tex->Release();
            g.tex = nullptr;
            return;
        }
        g.tex_w = w;
        g.tex_h = h;
    }
    size_t n = (size_t)w * h;
    if (g.rgba.size() != n * 4) g.rgba.resize(n * 4);
    const unsigned char* s = rgb;
    unsigned char* d4 = g.rgba.data();
    for (size_t i = 0; i < n; i++) {
        d4[i * 4 + 0] = s[i * 3 + 0];
        d4[i * 4 + 1] = s[i * 3 + 1];
        d4[i * 4 + 2] = s[i * 3 + 2];
        d4[i * 4 + 3] = 255;
    }
    g.ctx->UpdateSubresource(g.tex, 0, nullptr, g.rgba.data(), (UINT)w * 4, 0);
    app->tex = (ImTextureID)g.srv;
    app->tex_w = w;
    app->tex_h = h;
}

// ---------------------------------------------------------------------------
// --shot self-check: copy the back buffer to a PNG.
// ---------------------------------------------------------------------------

static bool capture_backbuffer(const char* png_path) {
    if (!g.dev || !g.sc) return false;
    ID3D11Texture2D* bb = nullptr;
    g.sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb);
    if (!bb) return false;
    D3D11_TEXTURE2D_DESC d;
    bb->GetDesc(&d);
    D3D11_TEXTURE2D_DESC sd = d;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    ID3D11Texture2D* st = nullptr;
    if (FAILED(g.dev->CreateTexture2D(&sd, nullptr, &st))) {
        bb->Release();
        return false;
    }
    g.ctx->CopyResource(st, bb);
    D3D11_MAPPED_SUBRESOURCE ms{};
    bool ok = false;
    if (SUCCEEDED(g.ctx->Map(st, 0, D3D11_MAP_READ, 0, &ms))) {
        std::vector<unsigned char> rgb((size_t)d.Width * d.Height * 3);
        const unsigned char* src = (const unsigned char*)ms.pData;
        for (UINT y = 0; y < d.Height; y++) {
            const unsigned char* row = src + (size_t)y * ms.RowPitch;
            unsigned char* dst = rgb.data() + (size_t)y * d.Width * 3;
            for (UINT x = 0; x < d.Width; x++) {
                // Swapchain format is R8G8B8A8 — channels map 1:1 to RGB.
                dst[x * 3 + 0] = row[x * 4 + 0];
                dst[x * 3 + 1] = row[x * 4 + 1];
                dst[x * 3 + 2] = row[x * 4 + 2];
            }
        }
        g.ctx->Unmap(st, 0);
        // stbi_write_png's fopen is ANSI and would fail on non-ASCII paths —
        // write through a wide-char sink instead.
        struct Sink {
            FILE* f;
        } sk;
        sk.f = _wfopen(utf8_to_wide(png_path).c_str(), L"wb");
        if (sk.f) {
            ok = stbi_write_png_to_func(
                     [](void* ctx, void* data, int size) {
                         fwrite(data, 1, (size_t)size, ((Sink*)ctx)->f);
                     },
                     &sk, (int)d.Width, (int)d.Height, 3, rgb.data(), (int)d.Width * 3) != 0;
            fclose(sk.f);
        }
    }
    st->Release();
    bb->Release();
    return ok;
}

// ---------------------------------------------------------------------------
// window
// ---------------------------------------------------------------------------

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
        case WM_SIZE:
            if (g.dev && wp != SIZE_MINIMIZED) resize_swapchain();
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)lp;
            mmi->ptMinTrackSize.x = 1180;
            mmi->ptMinTrackSize.y = 720;
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static std::string utf8_wide_to_utf8(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.pop_back();
    return s;
}

static std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static std::string find_file_near_exe(const std::vector<std::string>& rel) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    fs::path exe_dir = fs::path(exe).parent_path();
    for (auto& r : rel) {
        fs::path p = exe_dir / fs::u8path(r);
        std::error_code ec;
        if (fs::exists(p, ec)) return p.u8string();
    }
    return "";
}

static void set_dpi_aware() {
    // Per-monitor v2 on Win10 1703+; plain aware as fallback.
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    auto fn = (BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT))GetProcAddress(
        u32, "SetProcessDpiAwarenessContext");
    if (fn && fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return;
    auto fn2 = (BOOL(WINAPI*)())GetProcAddress(u32, "SetProcessDPIAware");
    if (fn2) fn2();
}

// ---------------------------------------------------------------------------
// entry
// ---------------------------------------------------------------------------

static void show_usage() {
    MessageBoxW(nullptr,
                L"Chamina Studio — 音乐可视化成片工作台\n\n"
                L"chamina-studio.exe [选项]\n"
                L"  --lrc <file>     启动时加载歌词\n"
                L"  --audio <file>   启动时加载音频（生成频谱包络）\n"
                L"  --shot <png>     渲染若干帧 UI 后截图退出（自检模式）\n"
                L"  --frames <n>     自检模式帧数（默认 12）\n"
                L"  --novsync        关闭垂直同步\n"
                L"  --help           显示本说明",
                L"Chamina Studio", MB_OK | MB_ICONINFORMATION);
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, PWSTR, int) {
    set_dpi_aware();

    // ---- command line ----
    int argc = 0;
    wchar_t** wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::string lrc_arg, audio_arg, shot_arg;
    int shot_frames = 12;
    bool no_vsync = false;
    for (int i = 1; i < argc; i++) {
        std::string a = utf8_wide_to_utf8(wargv[i]);
        auto next = [&]() -> std::string {
            return i + 1 < argc ? utf8_wide_to_utf8(wargv[i + 1]) : "";
        };
        if (a == "--lrc") lrc_arg = next(), i++;
        else if (a == "--audio") audio_arg = next(), i++;
        else if (a == "--shot") shot_arg = next(), i++;
        else if (a == "--frames") shot_frames = atoi(next().c_str()), i++;
        else if (a == "--novsync") no_vsync = true;
        else if (a == "--help" || a == "-h") {
            show_usage();
            return 0;
        }
    }

    // ---- work dir + stderr log ----
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    fs::path work = fs::path(tmp) / "chamina-studio";
    fs::create_directories(work);
    std::string log_path = (work / "engine.log").u8string();
    FILE* logf = _wfreopen((work / "engine.log").c_str(), L"a", stderr); // engine diagnostics
    (void)logf;
    (void)log_path;

    // ---- window ----
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"ChaminaStudioWindow";
    RegisterClassExW(&wc);

    RECT wr{0, 0, 1580, 920};
    AdjustWindowRectEx(&wr, WS_OVERLAPPEDWINDOW, FALSE, 0);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Chamina Studio — 音乐可视化成片工作台",
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                wr.right - wr.left, wr.bottom - wr.top, nullptr, nullptr, hinst,
                                nullptr);
    if (!hwnd) return 1;
    g.hwnd = hwnd;
    g.vsync = !no_vsync;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    if (!create_swapchain()) {
        MessageBoxW(hwnd, L"无法创建 D3D11 设备", L"Chamina Studio", MB_OK | MB_ICONERROR);
        return 1;
    }

    // ---- ImGui ----
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    float dpi = (float)GetDpiForWindow(hwnd);
    float dpi_scale = dpi / 96.0f;
    ImFont* bold = setup_fonts(dpi_scale, 15.0f);
    apply_theme(dpi_scale);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g.dev, g.ctx);

    // ---- app ----
    App app;
    snprintf(app.card_title, sizeof app.card_title, "%s", app.params.title.c_str());
    snprintf(app.card_subtitle, sizeof app.card_subtitle, "%s", app.params.subtitle.c_str());
    snprintf(app.card_outro, sizeof app.card_outro, "%s", app.params.outro_text.c_str());
    snprintf(app.card_wish, sizeof app.card_wish, "%s", app.params.outro_wish.c_str());

    std::string tpl = find_file_near_exe({"gift.json", "../examples/gift.json", "examples/gift.json"});
    if (tpl.empty()) {
        MessageBoxW(hwnd, L"找不到舞台模板 gift.json（应位于程序目录或 ../examples/）",
                    L"Chamina Studio", MB_OK | MB_ICONERROR);
        return 1;
    }
    app.example_lrc = find_file_near_exe({"../examples/bird.lrc", "examples/bird.lrc", "bird.lrc"});

    // First run: preload the sample lyrics for an immediate show.
    if (lrc_arg.empty() && !app.example_lrc.empty()) {
        std::string txt;
        if (chamina::read_file(app.example_lrc.c_str(), txt)) {
            app.lrc = txt;
            app.mark_lrc_dirty();
        }
    } else if (!lrc_arg.empty()) {
        std::string txt;
        if (chamina::read_file(lrc_arg.c_str(), txt)) {
            app.lrc = txt;
            app.mark_lrc_dirty();
        }
    }

    Bridge bridge;
    bridge.start(work.u8string(), tpl, app.params, app.lrc);
    if (!audio_arg.empty()) {
        app.audio_path = audio_arg;
        bridge.set_audio_file(audio_arg);
    }

    // ---- main loop ----
    bool running = true;
    int frame_no = 0;
    auto shot_t0 = std::chrono::steady_clock::now();
    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) running = false;
        }
        if (!running) break;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        draw_app(app, bridge, &upload_frame, &app, bold);
        ImGui::Render();

        const float clear[4] = {0.051f, 0.059f, 0.082f, 1.0f};
        g.ctx->OMSetRenderTargets(1, &g.rtv, nullptr);
        g.ctx->ClearRenderTargetView(g.rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g.sc->Present(g.vsync ? 1 : 0, 0);

        if (!shot_arg.empty()) {
            // Count frames only once the first rendered frame reached the GPU;
            // bail out after 90 s no matter what.
            double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - shot_t0)
                            .count();
            if ((app.engine_ok && app.tex) || el > 90.0) frame_no++;
            if (frame_no >= shot_frames) {
                if (capture_backbuffer(shot_arg.c_str()))
                    fprintf(stderr, "[studio] shot ok -> %s\n", shot_arg.c_str());
                else
                    fprintf(stderr, "[studio] shot failed\n");
                break;
            }
        }
    }

    // ---- shutdown ----
    if (app.audio_thread.joinable()) app.audio_thread.join();
    bridge.stop();
    app.player.shutdown();

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    release_tex();
    if (g.rtv) g.rtv->Release();
    if (g.sc) g.sc->Release();
    if (g.ctx) g.ctx->Release();
    if (g.dev) g.dev->Release();
    DestroyWindow(hwnd);
    return 0;
}

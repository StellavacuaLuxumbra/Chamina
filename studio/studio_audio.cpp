// ---------------------------------------------------------------------------
// studio_audio.cpp — Player implementation (ffmpeg decode + waveOut).
// ---------------------------------------------------------------------------
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "studio_audio.h"

namespace studio {

static std::wstring utf8_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static std::string ffmpeg_exe() {
    wchar_t buf[32767];
    DWORD n = GetEnvironmentVariableW(L"CHAMINA_FFMPEG", buf, 32767);
    if (n > 0 && n < 32767) {
        int len = WideCharToMultiByte(CP_UTF8, 0, buf, (int)n, nullptr, 0, nullptr, nullptr);
        std::string s((size_t)len, '\0');
        WideCharToMultiByte(CP_UTF8, 0, buf, (int)n, &s[0], len, nullptr, nullptr);
        return s;
    }
    return "ffmpeg";
}

// ffmpeg → stdout binary, stderr silenced, no console window. Returns false
// if the child cannot start; appends its stdout to `out`.
static bool run_ffmpeg_stdout(std::wstring cmd, std::string& out, std::string& err) {
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 20)) {
        err = "无法创建管道";
        return false;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0,
                             nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = wr;
    si.hStdError = nul ? nul : GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                             nullptr, nullptr, &si, &pi);
    if (nul) CloseHandle(nul);
    CloseHandle(wr);
    if (!ok) {
        CloseHandle(rd);
        err = "无法启动 ffmpeg（检查 PATH 或 CHAMINA_FFMPEG）";
        return false;
    }
    char buf[1 << 16];
    DWORD got = 0;
    while (ReadFile(rd, buf, sizeof buf, &got, nullptr) && got > 0) out.append(buf, got);
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (code != 0 || out.empty()) {
        err = "ffmpeg 解码失败（退出码 " + std::to_string(code) + "）";
        return false;
    }
    return true;
}

struct Player::Impl {
    std::vector<int16_t> pcm;
    int rate = 48000;
    bool ok = false;

    HWAVEOUT hwo = nullptr;
    enum { NBUFS = 4, MS = 40 };
    WAVEHDR hdr[NBUFS] = {};
    int chunk = 0;
    volatile LONG hdr_free[NBUFS] = {1, 1, 1, 1};

    std::atomic<long long> played{0}; // frames delivered to the device
    std::atomic<long long> sent{0};   // frames written into headers
    std::atomic<bool> is_playing{false};

    double base_seek = 0;                 // seconds at play()/seek()
    std::chrono::steady_clock::time_point t0;
    double drift = 0;                     // soft correction toward device clock

    static void CALLBACK wave_proc(HWAVEOUT, UINT msg, DWORD_PTR inst, DWORD_PTR p1,
                                   DWORD_PTR) {
        Impl* self = (Impl*)inst;
        if (msg == WOM_DONE) {
            WAVEHDR* h = (WAVEHDR*)p1;
            long long n = (long long)(h->dwBufferLength / sizeof(int16_t));
            self->played.fetch_add(n);
            for (int i = 0; i < NBUFS; i++)
                if (&self->hdr[i] == h) InterlockedExchange(&self->hdr_free[i], 1);
        }
    }

    bool open_wave() {
        WAVEFORMATEX fmt{};
        fmt.wFormatTag = WAVE_FORMAT_PCM;
        fmt.nChannels = 1;
        fmt.nSamplesPerSec = (DWORD)rate;
        fmt.wBitsPerSample = 16;
        fmt.nBlockAlign = 2;
        fmt.nAvgBytesPerSec = (DWORD)rate * 2;
        MMRESULT r = waveOutOpen(&hwo, WAVE_MAPPER, &fmt, (DWORD_PTR)&wave_proc,
                                 (DWORD_PTR)this, CALLBACK_FUNCTION);
        return r == MMSYSERR_NOERROR;
    }

    void fill_header(int i) {
        long long start = sent.load();
        WAVEHDR& h = hdr[i];
        h.lpData = (LPSTR)(pcm.data() + start);
        DWORD n = (DWORD)chunk;
        DWORD avail = (DWORD)(pcm.size() - (size_t)start);
        if (avail < n) {
            // Silence pad past the end (keeps the last buffer playing out).
            static std::vector<int16_t> silence;
            if ((int)silence.size() < chunk) silence.assign((size_t)chunk, 0);
            size_t have = avail;
            memcpy(h.lpData, pcm.data() + start, have * sizeof(int16_t));
            memset(h.lpData + have * sizeof(int16_t), 0, (n - have) * sizeof(int16_t));
        }
        h.dwBufferLength = n * sizeof(int16_t);
        h.dwFlags = 0;
        h.dwUser = (DWORD_PTR)i;
        waveOutPrepareHeader(hwo, &h, sizeof h);
        waveOutWrite(hwo, &h, sizeof h);
        sent.fetch_add((long long)n);
        InterlockedExchange(&hdr_free[i], 0);
    }

    void reset_stream() {
        if (!hwo) return;
        waveOutReset(hwo);
        for (int i = 0; i < NBUFS; i++)
            if (hdr[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(hwo, &hdr[i], sizeof hdr[i]);
        played.store(0);
        sent.store(0);
        for (int i = 0; i < NBUFS; i++) InterlockedExchange(&hdr_free[i], 1);
    }
};

Player::~Player() { shutdown(); }

void Player::shutdown() {
    if (!impl_) return;
    if (impl_->hwo) {
        waveOutReset(impl_->hwo);
        for (int i = 0; i < Impl::NBUFS; i++)
            if (impl_->hdr[i].dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(impl_->hwo, &impl_->hdr[i], sizeof impl_->hdr[i]);
        waveOutClose(impl_->hwo);
        impl_->hwo = nullptr;
    }
    impl_->is_playing.store(false);
    delete impl_;
    impl_ = nullptr;
}

bool Player::load(const std::string& audio_path, std::string& err) {
    shutdown();
    Impl* im = new Impl();
    std::wstring cmd = L"\"" + utf8_wide(ffmpeg_exe()) + L"\" -hide_banner -loglevel error -i \"" +
                       utf8_wide(audio_path) + L"\" -vn -ac 1 -ar 48000 -f s16le pipe:1";
    std::string bytes;
    if (!run_ffmpeg_stdout(cmd, bytes, err)) {
        delete im;
        return false;
    }
    size_t n = bytes.size() / 2;
    im->pcm.resize(n);
    memcpy(im->pcm.data(), bytes.data(), n * 2);
    im->ok = n > 0;
    if (!im->ok) {
        err = "音频为空";
        delete im;
        return false;
    }
    im->chunk = (int)(im->rate * Impl::MS / 1000);
    if (!im->open_wave()) {
        err = "无法打开音频设备";
        delete im;
        return false;
    }
    impl_ = im;
    return true;
}

bool Player::loaded() const { return impl_ && impl_->ok; }
double Player::duration() const {
    return impl_ ? (double)impl_->pcm.size() / impl_->rate : 0;
}
bool Player::playing() const { return impl_ && impl_->is_playing.load(); }

void Player::play() {
    if (!loaded() || playing()) return;
    impl_->base_seek = position();
    impl_->t0 = std::chrono::steady_clock::now();
    impl_->drift = 0;
    impl_->is_playing.store(true);
    impl_->reset_stream();
    impl_->played.store((long long)(impl_->base_seek * impl_->rate));
    impl_->sent.store((long long)(impl_->base_seek * impl_->rate));
    for (int i = 0; i < Impl::NBUFS; i++) impl_->fill_header(i);
    waveOutRestart(impl_->hwo);
}

void Player::pause() {
    if (!impl_) return;
    impl_->is_playing.store(false);
    if (impl_->hwo) waveOutPause(impl_->hwo);
}

void Player::stop() {
    if (!impl_) return;
    pause();
    impl_->reset_stream();
    impl_->base_seek = 0;
    impl_->played.store(0);
    impl_->sent.store(0);
}

void Player::seek(double sec) {
    if (!loaded()) return;
    bool was_playing = playing();
    if (!was_playing && impl_->hwo) impl_->reset_stream();
    impl_->base_seek = sec;
    impl_->played.store((long long)(sec * impl_->rate));
    impl_->sent.store((long long)(sec * impl_->rate));
    if (was_playing) {
        impl_->t0 = std::chrono::steady_clock::now();
        impl_->drift = 0;
        impl_->reset_stream();
        for (int i = 0; i < Impl::NBUFS; i++) impl_->fill_header(i);
        waveOutRestart(impl_->hwo);
    }
}

double Player::position() const {
    if (!impl_) return 0;
    double wall = impl_->base_seek;
    if (impl_->is_playing.load()) {
        double el = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - impl_->t0)
                        .count();
        wall += el + impl_->drift;
    }
    if (wall > duration()) wall = duration();
    return wall < 0 ? 0 : wall;
}

void Player::tick() {
    if (!impl_ || !impl_->is_playing.load()) return;
    Impl* im = impl_;
    // Refill completed buffers.
    for (int i = 0; i < Impl::NBUFS; i++)
        if (InterlockedCompareExchange(&im->hdr_free[i], 0, 1) == 1) {
            waveOutUnprepareHeader(im->hwo, &im->hdr[i], sizeof im->hdr[i]);
            im->fill_header(i);
        }
    // Drift correction: nudge the wall clock toward the device clock.
    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - im->t0).count();
    double device = (double)im->played.load() / im->rate - im->base_seek;
    double err = device - el;
    im->drift = im->drift * 0.92 + err * 0.08;
    if (im->drift > 0.25) im->drift = 0.25;
    if (im->drift < -0.25) im->drift = -0.25;
    // End of track: everything sent, everything played.
    if (im->sent.load() >= (long long)im->pcm.size() &&
        im->played.load() >= (long long)im->pcm.size()) {
        im->is_playing.store(false);
        if (im->hwo) waveOutReset(im->hwo);
    }
}

} // namespace studio

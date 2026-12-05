// ---------------------------------------------------------------------------
// studio_audio.h — synchronous audio playback for the preview.
//
// Decodes any ffmpeg-readable file to mono 48 kHz s16 in memory (same ffmpeg
// the engine uses: CHAMINA_FFMPEG or PATH), then plays it with waveOut. The
// position() clock is wall-time based with soft drift correction toward the
// real device delivery count, so lyric sync stays tight. tick() must be
// called from the UI thread once per frame.
// ---------------------------------------------------------------------------
#pragma once

#include <string>

namespace studio {

class Player {
public:
    Player() = default;
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // ffmpeg → mono 48 kHz s16 in memory. err gets a UTF-8 message on failure.
    bool load(const std::string& audio_path, std::string& err);
    void shutdown();

    bool loaded() const;
    double duration() const; // seconds

    void play();
    void pause();
    void stop();
    void seek(double sec);
    bool playing() const;
    double position() const; // seconds; valid while loaded()

    void tick(); // UI thread: refill completed wave buffers + end detection

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace studio

// Native XAudio2 UI sound effects & ambient background music engine.
//
// Proven Xbox Dev Mode audio stack (xaudio2_9.dll, inbox UWP API, zero desktop
// DLLs). All UI SFX and built-in ambient BGM loops are synthesized cleanly in
// memory at 48 kHz 16-bit stereo PCM; custom 16-bit PCM .wav files are also
// supported from LocalState\music\*.wav or E:\xbvault-bgm.wav.
#pragma once

#include "Core/Settings.h"

#include <string>

namespace xbv::audio {

enum class Sfx {
    Focus,       // D-pad navigation tick
    BladeLeft,   // LB blade swoosh (slight left stereo motion)
    BladeRight,  // RB blade swoosh (slight right stereo motion)
    TabSwitch,   // LT/RT category tab tick
    Accept,      // A confirm / open / toggle ON
    Back,        // B back / cancel / toggle OFF
    Action,      // X/Y/Menu secondary action / QR / search
    KeyTap,      // on-screen keyboard letter press
    SliderTick,  // settings volume/option adjustment tick
    Success,     // install complete chime
    Error,       // failed / blocked soft thud
    Count
};

class Engine {
public:
    Engine();
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Initializes XAudio2, synthesizes UI SFX, and starts BGM preparation asynchronously
    // so CoreWindow::Activate() and the first rendered frame are never blocked.
    void Init(const core::AppSettings& initial);
    void Shutdown();

    // Live-updates volumes, enable flags, and active BGM track (safe from UI thread).
    void ApplySettings(const core::AppSettings& settings);

    // Pauses/resumes audio cleanly on UWP suspend/resume or visibility loss.
    void SetSuspended(bool suspended);

    // Plays a UI sound effect (fire-and-forget, never blocks the UI thread).
    // pitchRatio allows subtle variation (e.g. slider step pitch).
    void Play(Sfx sfx, float pitchRatio = 1.0f);

    // Name of the custom WAV file if one was found (empty otherwise).
    std::string CustomWavName() const;

private:
    struct Impl;
    Impl* m_impl = nullptr;
};

}  // namespace xbv::audio

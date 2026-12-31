// Native XAudio2 UI sound effects & streamed soundtrack engine.
//
// Proven Xbox Dev Mode audio stack (xaudio2_9.dll, inbox UWP API, zero desktop
// DLLs). UI SFX are synthesized in memory at 48 kHz 16-bit stereo PCM. The
// soundtrack is every file in Assets\Music (plus LocalState\music for user
// files), decoded with Media Foundation and streamed in file-name order; the
// playlist repeats forever and is switched on/off from Settings.
#pragma once

#include "Core/Settings.h"

#include <string>

namespace xbv::audio {

enum class Sfx {
    Focus,       // D-pad navigation tick
    BladeLeft,   // LB blade swoosh (slight left stereo motion)
    BladeRight,  // RB blade swoosh (slight right stereo motion)
    TabSwitch,   // category tab tick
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

    // Live-updates volumes and enable flags (safe from UI thread).
    void ApplySettings(const core::AppSettings& settings);

    // Pauses/resumes audio cleanly on UWP suspend/resume or visibility loss.
    void SetSuspended(bool suspended);

    // Plays a UI sound effect (fire-and-forget, never blocks the UI thread).
    // pitchRatio allows subtle variation (e.g. slider step pitch).
    void Play(Sfx sfx, float pitchRatio = 1.0f);

    // File stem of the soundtrack track being played (empty before the first track opens).
    std::string NowPlaying() const;

private:
    struct Impl;
    Impl* m_impl = nullptr;
};

}  // namespace xbv::audio

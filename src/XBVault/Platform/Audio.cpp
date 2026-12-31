#include "pch.h"
#include "Platform/Audio.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#if !defined(XBV_UI_PREVIEW)

#include <fileapifromapp.h>
#include <xaudio2.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

namespace xbv::audio {

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr uint16_t kChannels = 2;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

struct PcmBuffer {
    uint32_t sampleRate = kSampleRate;
    uint16_t channels = kChannels;
    std::vector<int16_t> samples;  // interleaved 16-bit PCM
};

inline int16_t FloatToI16(float x) {
    x = (std::clamp)(x, -1.0f, 1.0f);
    return static_cast<int16_t>(std::lround(x * 32767.0f));
}

// Fast deterministic PRNG for soft filtered noise swells (blade swoosh).
struct Lcg {
    uint32_t s = 0x12345678u;
    float NextSigned() {
        s = s * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<int32_t>(s)) / 2147483648.0f;
    }
};

// Smooth fade-in/out edge guard to guarantee zero clicks at buffer boundaries.
void ApplyEdgeFade(std::vector<float>& L, std::vector<float>& R, size_t fadeInSamples, size_t fadeOutSamples) {
    const size_t n = L.size();
    for (size_t i = 0; i < (std::min)(fadeInSamples, n); ++i) {
        const float w = static_cast<float>(i) / static_cast<float>(fadeInSamples);
        L[i] *= w;
        R[i] *= w;
    }
    for (size_t i = 0; i < (std::min)(fadeOutSamples, n); ++i) {
        const float w = static_cast<float>(i) / static_cast<float>(fadeOutSamples);
        const size_t idx = n - 1 - i;
        L[idx] *= w;
        R[idx] *= w;
    }
}

PcmBuffer PackStereo(const std::vector<float>& L, const std::vector<float>& R) {
    PcmBuffer out;
    out.sampleRate = kSampleRate;
    out.channels = 2;
    out.samples.resize(L.size() * 2);
    for (size_t i = 0; i < L.size(); ++i) {
        out.samples[i * 2] = FloatToI16(L[i]);
        out.samples[i * 2 + 1] = FloatToI16(R[i]);
    }
    return out;
}

// Soft bell/marimba note helper added into stereo mix buffers.
void AddBellNote(std::vector<float>& L, std::vector<float>& R, float startSec, float durSec, float freq, float gain,
                 float pan = 0.0f) {
    const size_t startIdx = static_cast<size_t>(startSec * kSampleRate);
    const size_t len = static_cast<size_t>(durSec * kSampleRate);
    const float gL = gain * (std::clamp)(0.5f - pan * 0.5f + 0.5f, 0.25f, 1.0f);
    const float gR = gain * (std::clamp)(0.5f + pan * 0.5f + 0.5f, 0.25f, 1.0f);
    for (size_t i = 0; i < len && startIdx + i < L.size(); ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSampleRate);
        const float att = (std::min)(1.0f, t / 0.0045f);
        const float dec = std::exp(-t * (5.2f / (std::max)(0.05f, durSec)));
        const float dec2 = std::exp(-t * (11.5f / (std::max)(0.05f, durSec)));
        const float env = att * dec;
        const float sig = std::sin(kTwoPi * freq * t) * env + 0.28f * std::sin(kTwoPi * freq * 2.0f * t) * att * dec2 +
                          0.09f * std::sin(kTwoPi * freq * 3.0f * t) * att * dec2;
        L[startIdx + i] += sig * gL;
        R[startIdx + i] += sig * gR;
    }
}

PcmBuffer SynthSfx(Sfx sfx) {
    switch (sfx) {
        case Sfx::Focus: {
            // Silky tactile wood/glass micro-tap (48 ms, very gentle for fast scrolling).
            const size_t n = static_cast<size_t>(0.048f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            float phase = 0.0f;
            for (size_t i = 0; i < n; ++i) {
                const float t = static_cast<float>(i) / kSampleRate;
                const float freq = 510.0f + 170.0f * std::exp(-t * 85.0f);
                phase += kTwoPi * freq / kSampleRate;
                const float att = (std::min)(1.0f, t / 0.0025f);
                const float env = att * std::exp(-t * 78.0f);
                const float v = (std::sin(phase) + 0.22f * std::sin(phase * 2.0f)) * env * 0.26f;
                L[i] = v;
                R[i] = v;
            }
            ApplyEdgeFade(L, R, 40, 120);
            return PackStereo(L, R);
        }

        case Sfx::BladeLeft:
        case Sfx::BladeRight: {
            // Iconic Xbox-blades-inspired airy stereo whoosh + warm harmonic fifth shimmer (220 ms).
            const bool right = (sfx == Sfx::BladeRight);
            const size_t n = static_cast<size_t>(0.220f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            Lcg rng;
            float lp1 = 0.0f, lp2 = 0.0f, bp = 0.0f;
            float p1 = 0.0f, p2 = 0.0f;
            for (size_t i = 0; i < n; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(n);
                const float t = static_cast<float>(i) / kSampleRate;
                // Smooth arched swell peaking around 38%
                const float swell = std::sin(std::pow(u, 0.78f) * kPi);
                // Sweeping resonant low-pass / band-pass filtered air noise
                const float noise = rng.NextSigned();
                const float cut = right ? (0.045f + 0.16f * swell) : (0.17f - 0.11f * u);
                lp1 += cut * (noise - lp1);
                lp2 += (cut * 0.55f) * (lp1 - lp2);
                bp = lp1 - lp2;

                // Warm subtle fifth chord glide beneath the swoosh
                const float baseF = right ? (293.66f + 58.0f * u) : (349.23f - 55.0f * u);
                p1 += kTwoPi * baseF / kSampleRate;
                p2 += kTwoPi * (baseF * 1.498f) / kSampleRate;
                const float tone = (std::sin(p1) * 0.65f + std::sin(p2) * 0.35f) * swell * std::exp(-t * 9.5f) * 0.17f;
                const float whoosh = bp * swell * 0.52f;

                // Gentle directional stereo sweep across the soundstage
                const float pan = right ? (-0.38f + 0.76f * u) : (0.38f - 0.76f * u);
                const float gL = 0.72f - 0.28f * pan;
                const float gR = 0.72f + 0.28f * pan;
                L[i] = (whoosh + tone) * gL;
                R[i] = (whoosh + tone) * gR;
            }
            ApplyEdgeFade(L, R, 120, 400);
            return PackStereo(L, R);
        }

        case Sfx::TabSwitch: {
            // Crisp light glass tick (70 ms).
            const size_t n = static_cast<size_t>(0.070f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            AddBellNote(L, R, 0.0f, 0.068f, 783.99f, 0.26f, 0.0f);   // G5
            AddBellNote(L, R, 0.012f, 0.056f, 1046.50f, 0.14f, 0.15f);  // C6
            ApplyEdgeFade(L, R, 32, 160);
            return PackStereo(L, R);
        }

        case Sfx::Accept: {
            // Warm confident ascending two-note console chime (155 ms, C5 -> E5).
            const size_t n = static_cast<size_t>(0.165f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            AddBellNote(L, R, 0.000f, 0.110f, 523.25f, 0.28f, -0.10f);  // C5
            AddBellNote(L, R, 0.036f, 0.128f, 659.25f, 0.30f, 0.12f);   // E5
            ApplyEdgeFade(L, R, 32, 240);
            return PackStereo(L, R);
        }

        case Sfx::Back: {
            // Soft descending glassy resolve (145 ms, B4 -> G4).
            const size_t n = static_cast<size_t>(0.150f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            AddBellNote(L, R, 0.000f, 0.090f, 493.88f, 0.24f, 0.08f);   // B4
            AddBellNote(L, R, 0.034f, 0.115f, 392.00f, 0.25f, -0.08f);  // G4
            ApplyEdgeFade(L, R, 32, 240);
            return PackStereo(L, R);
        }

        case Sfx::Action: {
            // Crisp sparkling secondary chime (110 ms, E5 + B5).
            const size_t n = static_cast<size_t>(0.120f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            AddBellNote(L, R, 0.000f, 0.110f, 659.25f, 0.24f, -0.08f);  // E5
            AddBellNote(L, R, 0.020f, 0.098f, 987.77f, 0.20f, 0.12f);   // B5
            ApplyEdgeFade(L, R, 32, 200);
            return PackStereo(L, R);
        }

        case Sfx::KeyTap: {
            // Minimal tactile key-press pop (36 ms).
            const size_t n = static_cast<size_t>(0.036f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            float phase = 0.0f;
            for (size_t i = 0; i < n; ++i) {
                const float t = static_cast<float>(i) / kSampleRate;
                const float freq = 860.0f - 240.0f * (t / 0.036f);
                phase += kTwoPi * freq / kSampleRate;
                const float env = (std::min)(1.0f, t / 0.0018f) * std::exp(-t * 110.0f);
                const float v = std::sin(phase) * env * 0.24f;
                L[i] = v;
                R[i] = v;
            }
            ApplyEdgeFade(L, R, 24, 90);
            return PackStereo(L, R);
        }

        case Sfx::SliderTick: {
            // Crisp short pip scaled via voice SetFrequencyRatio for slider feedback.
            const size_t n = static_cast<size_t>(0.042f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            AddBellNote(L, R, 0.0f, 0.040f, 620.0f, 0.25f, 0.0f);
            ApplyEdgeFade(L, R, 24, 96);
            return PackStereo(L, R);
        }

        case Sfx::Success: {
            // Uplifting warm triad arpeggio shimmer (420 ms, D5 -> F#5 -> A5 -> D6).
            const size_t n = static_cast<size_t>(0.440f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            AddBellNote(L, R, 0.000f, 0.220f, 587.33f, 0.22f, -0.25f);  // D5
            AddBellNote(L, R, 0.055f, 0.240f, 739.99f, 0.22f, -0.08f);  // F#5
            AddBellNote(L, R, 0.110f, 0.260f, 880.00f, 0.24f, 0.10f);   // A5
            AddBellNote(L, R, 0.165f, 0.270f, 1174.66f, 0.26f, 0.25f);  // D6
            ApplyEdgeFade(L, R, 40, 480);
            return PackStereo(L, R);
        }

        case Sfx::Error: {
            // Gentle muted double low-tone (210 ms, soft and never jarring).
            const size_t n = static_cast<size_t>(0.210f * kSampleRate);
            std::vector<float> L(n, 0.0f), R(n, 0.0f);
            AddBellNote(L, R, 0.000f, 0.095f, 233.08f, 0.28f, -0.05f);  // Bb3
            AddBellNote(L, R, 0.082f, 0.125f, 185.00f, 0.30f, 0.05f);   // F#3
            ApplyEdgeFade(L, R, 40, 320);
            return PackStereo(L, R);
        }

        default:
            return {};
    }
}

// Synthesizes a lush, warm, mathematically seamless 24-second ambient console BGM loop.
// Every oscillator wraps cleanly via an overlapping 3-second crossfade tail into the head,
// guaranteeing zero clicks or seams when played with XAUDIO2_LOOP_INFINITE.
PcmBuffer SynthBgm(core::BgmTrack track) {
    constexpr float kLoopSec = 24.0f;
    constexpr float kTailSec = 3.0f;
    const size_t loopN = static_cast<size_t>(kLoopSec * kSampleRate);
    const size_t totalN = static_cast<size_t>((kLoopSec + kTailSec) * kSampleRate);
    std::vector<float> L(totalN, 0.0f), R(totalN, 0.0f);

    struct Chord {
        float notes[5];  // Hz
    };
    // 4 chords x 6 seconds each = 24 s
    const Chord vaultChords[4] = {
        {{146.83f, 220.00f, 293.66f, 369.99f, 440.00f}},  // Dmaj9  (D3 A3 D4 F#4 A4)
        {{123.47f, 185.00f, 246.94f, 293.66f, 369.99f}},  // Bm7    (B2 F#3 B3 D4 F#4)
        {{98.00f, 196.00f, 246.94f, 293.66f, 369.99f}},   // Gmaj7  (G2 G3 B3 D4 F#4)
        {{110.00f, 164.81f, 220.00f, 277.18f, 329.63f}},  // A6     (A2 E3 A3 C#4 E4)
    };
    const Chord neonChords[4] = {
        {{110.00f, 164.81f, 220.00f, 261.63f, 329.63f}},  // Am7    (A2 E3 A3 C4 E4)
        {{87.31f, 174.61f, 220.00f, 261.63f, 329.63f}},   // Fmaj7  (F2 F3 A3 C4 E4)
        {{130.81f, 196.00f, 246.94f, 293.66f, 329.63f}},  // Cmaj9  (C3 G3 B3 D4 E4)
        {{98.00f, 146.83f, 196.00f, 246.94f, 293.66f}},   // G6     (G2 D3 G3 B3 D4)
    };
    const Chord* chords = (track == core::BgmTrack::NeonHorizon) ? neonChords : vaultChords;
    const bool neon = (track == core::BgmTrack::NeonHorizon);

    // 1) Warm evolving stereo pad chords (slightly detuned pairs + gentle LFO breathing).
    for (int cIdx = 0; cIdx < 4; ++cIdx) {
        const float startSec = static_cast<float>(cIdx) * 6.0f;
        const float durSec = 7.6f;  // overlap softly into the next chord
        const size_t s0 = static_cast<size_t>(startSec * kSampleRate);
        const size_t len = static_cast<size_t>(durSec * kSampleRate);
        for (int nIdx = 0; nIdx < 5; ++nIdx) {
            const float f0 = chords[cIdx].notes[nIdx];
            const float detune = neon ? 0.0032f : 0.0022f;
            const float fL = f0 * (1.0f - detune);
            const float fR = f0 * (1.0f + detune);
            const float voiceGain = (nIdx == 0) ? 0.14f : (nIdx == 1 ? 0.11f : 0.085f);
            const float lfoFreq = 0.18f + 0.05f * static_cast<float>(nIdx);
            const float lfoPhase = static_cast<float>(cIdx * 5 + nIdx) * 0.9f;
            for (size_t i = 0; i < len && s0 + i < totalN; ++i) {
                const float t = static_cast<float>(i) / kSampleRate;
                const float u = t / durSec;
                // Smooth raised-cosine pad envelope (slow fade-in & long tail)
                float env = 1.0f;
                if (u < 0.24f) env = 0.5f - 0.5f * std::cos(kPi * (u / 0.24f));
                else if (u > 0.62f) env = 0.5f + 0.5f * std::cos(kPi * ((u - 0.62f) / 0.38f));
                const float breath = 0.84f + 0.16f * std::sin(kTwoPi * lfoFreq * t + lfoPhase);
                const float w = env * breath * voiceGain;
                // Warm sine + subtle 2nd harmonic warmth (low-passed feel)
                const float sL = std::sin(kTwoPi * fL * t) + 0.14f * std::sin(kTwoPi * fL * 2.0f * t);
                const float sR = std::sin(kTwoPi * fR * t) + 0.14f * std::sin(kTwoPi * fR * 2.0f * t);
                L[s0 + i] += sL * w;
                R[s0 + i] += sR * w;
            }
        }
    }

    // 2) Sparse delicate crystalline bell drops / subtle chill arpeggio shimmer.
    if (!neon) {
        // Vault Ambient: sparse floating glassy bell harmonics (D major pentatonic)
        const struct Drop {
            float sec;
            float hz;
            float pan;
        } drops[] = {
            {1.2f, 587.33f, -0.35f}, {3.8f, 880.00f, 0.30f},  {7.5f, 739.99f, -0.25f}, {10.4f, 587.33f, 0.40f},
            {13.6f, 659.25f, -0.30f}, {16.2f, 987.77f, 0.25f}, {19.4f, 880.00f, -0.20f}, {21.8f, 739.99f, 0.35f},
        };
        for (const auto& d : drops) AddBellNote(L, R, d.sec, 2.2f, d.hz, 0.055f, d.pan);
    } else {
        // Neon Horizon: gentle slow pulsing synth-glass arpeggio (0.75 s steps)
        const float arp[4][4] = {
            {440.00f, 523.25f, 659.25f, 783.99f},
            {349.23f, 440.00f, 523.25f, 659.25f},
            {392.00f, 493.88f, 587.33f, 659.25f},
            {392.00f, 493.88f, 587.33f, 783.99f},
        };
        for (int cIdx = 0; cIdx < 4; ++cIdx) {
            for (int step = 0; step < 8; ++step) {
                const float sec = static_cast<float>(cIdx) * 6.0f + static_cast<float>(step) * 0.75f + 0.15f;
                const float hz = arp[cIdx][step % 4];
                const float pan = (step % 2 == 0) ? -0.32f : 0.32f;
                AddBellNote(L, R, sec, 0.95f, hz, 0.048f, pan);
            }
        }
    }

    // 3) Fold the 3-second overlap tail smoothly back into the start of the loop for a 100% seamless loop.
    const size_t tailN = totalN - loopN;
    for (size_t i = 0; i < tailN; ++i) {
        L[i] += L[loopN + i];
        R[i] += R[loopN + i];
    }
    L.resize(loopN);
    R.resize(loopN);

    // Soft-clip gently to keep headroom clean and warm.
    for (size_t i = 0; i < loopN; ++i) {
        L[i] = std::tanh(L[i] * 0.85f) * 0.72f;
        R[i] = std::tanh(R[i] * 0.85f) * 0.72f;
    }
    return PackStereo(L, R);
}

// Minimal 16-bit PCM WAV loader for user-supplied BGM (LocalState\music\*.wav or E:\xbvault-bgm.wav).
bool LoadWavFile(const std::wstring& path, PcmBuffer& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    char hdr[12];
    if (!f.read(hdr, 12)) return false;
    if (memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) return false;

    uint16_t audioFmt = 0, channels = 0, bitsPerSample = 0;
    uint32_t sampleRate = 0;
    std::vector<char> dataBytes;

    while (f) {
        char id[4];
        uint32_t sz = 0;
        if (!f.read(id, 4) || !f.read(reinterpret_cast<char*>(&sz), 4)) break;
        if (memcmp(id, "fmt ", 4) == 0 && sz >= 16) {
            std::vector<char> fmt(sz);
            if (!f.read(fmt.data(), sz)) break;
            memcpy(&audioFmt, fmt.data() + 0, 2);
            memcpy(&channels, fmt.data() + 2, 2);
            memcpy(&sampleRate, fmt.data() + 4, 4);
            memcpy(&bitsPerSample, fmt.data() + 14, 2);
        } else if (memcmp(id, "data", 4) == 0 && sz > 0 && sz <= 64u * 1024u * 1024u) {
            dataBytes.resize(sz);
            if (!f.read(dataBytes.data(), sz)) dataBytes.clear();
        } else {
            f.seekg(sz, std::ios::cur);
        }
        if (sz & 1u) f.seekg(1, std::ios::cur);
    }

    if (audioFmt != 1 || bitsPerSample != 16 || (channels != 1 && channels != 2) || sampleRate < 8000 ||
        sampleRate > 96000 || dataBytes.size() < 4)
        return false;

    out.sampleRate = sampleRate;
    out.channels = channels;
    const size_t sampleCount = dataBytes.size() / 2;
    out.samples.resize(sampleCount);
    memcpy(out.samples.data(), dataBytes.data(), sampleCount * 2);
    return true;
}

std::wstring FindCustomWav() {
    // 1) LocalState\music\*.wav
    const std::wstring musicDir = paths::LocalState() + L"\\music";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExFromAppW((musicDir + L"\\*.wav").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                       nullptr, 0);
    if (h != INVALID_HANDLE_VALUE) {
        std::wstring found;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                found = musicDir + L"\\" + fd.cFileName;
                break;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (!found.empty()) return found;
    }
    // 2) USB root: E:\xbvault-bgm.wav (or D:/F:)
    for (wchar_t drive : {L'E', L'D', L'F'}) {
        const std::wstring direct = std::wstring(1, drive) + L":\\xbvault-bgm.wav";
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExFromAppW(direct.c_str(), GetFileExInfoStandard, &fad) != 0 &&
            !(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            return direct;
    }
    return {};
}

}  // namespace

struct Engine::Impl {
    static constexpr size_t kSfxVoicePool = 8;

    Microsoft::WRL::ComPtr<IXAudio2> xaudio;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* sfxVoices[kSfxVoicePool] = {};
    size_t nextSfxVoice = 0;

    IXAudio2SourceVoice* bgmVoice = nullptr;
    PcmBuffer sfxBuffers[static_cast<size_t>(Sfx::Count)];
    PcmBuffer bgmBuffers[static_cast<size_t>(core::BgmTrack::Count)];
    bool bgmReady[static_cast<size_t>(core::BgmTrack::Count)] = {};
    int activeBgmTrack = -1;
    std::string customWavName;

    core::AppSettings settings;
    bool suspended = false;
    bool initialized = false;
    std::atomic<bool> stopWorker{false};
    std::mutex mutex;
    std::thread bgmThread;

    void StartBgmLocked(int trackIdx) {
        if (!initialized || !xaudio || suspended || !settings.bgmEnabled || settings.bgmVolume <= 0) {
            StopBgmLocked();
            return;
        }
        if (trackIdx < 0 || trackIdx >= static_cast<int>(core::BgmTrack::Count)) trackIdx = 0;
        if (!bgmReady[trackIdx] || bgmBuffers[trackIdx].samples.empty()) {
            StopBgmLocked();
            return;
        }
        if (bgmVoice && activeBgmTrack == trackIdx) {
            bgmVoice->SetVolume(static_cast<float>(settings.bgmVolume) / 100.0f * 0.42f);
            bgmVoice->Start(0);
            return;
        }
        StopBgmLocked();

        const PcmBuffer& buf = bgmBuffers[trackIdx];
        WAVEFORMATEX wf{};
        wf.wFormatTag = WAVE_FORMAT_PCM;
        wf.nChannels = buf.channels;
        wf.nSamplesPerSec = buf.sampleRate;
        wf.wBitsPerSample = 16;
        wf.nBlockAlign = wf.nChannels * 2;
        wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;

        if (FAILED(xaudio->CreateSourceVoice(&bgmVoice, &wf))) {
            bgmVoice = nullptr;
            return;
        }
        XAUDIO2_BUFFER xb{};
        xb.AudioBytes = static_cast<UINT32>(buf.samples.size() * sizeof(int16_t));
        xb.pAudioData = reinterpret_cast<const BYTE*>(buf.samples.data());
        xb.Flags = XAUDIO2_END_OF_STREAM;
        xb.LoopCount = XAUDIO2_LOOP_INFINITE;

        bgmVoice->SetVolume(static_cast<float>(settings.bgmVolume) / 100.0f * 0.42f);
        if (SUCCEEDED(bgmVoice->SubmitSourceBuffer(&xb)) && SUCCEEDED(bgmVoice->Start(0))) {
            activeBgmTrack = trackIdx;
        } else {
            StopBgmLocked();
        }
    }

    void StopBgmLocked() {
        if (bgmVoice) {
            bgmVoice->Stop(0);
            bgmVoice->FlushSourceBuffers();
            bgmVoice->DestroyVoice();
            bgmVoice = nullptr;
        }
        activeBgmTrack = -1;
    }
};

Engine::Engine() : m_impl(new Impl()) {}
Engine::~Engine() {
    Shutdown();
    delete m_impl;
    m_impl = nullptr;
}

void Engine::Init(const core::AppSettings& initial) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if (m_impl->initialized) return;
    m_impl->settings = initial;

    HRESULT hr = XAudio2Create(m_impl->xaudio.GetAddressOf(), 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr) || !m_impl->xaudio) {
        XBV_LOG_WARN("XAudio2Create failed: 0x%08X (audio disabled)", static_cast<unsigned>(hr));
        return;
    }
    hr = m_impl->xaudio->CreateMasteringVoice(&m_impl->master);
    if (FAILED(hr) || !m_impl->master) {
        XBV_LOG_WARN("CreateMasteringVoice failed: 0x%08X (audio disabled)", static_cast<unsigned>(hr));
        m_impl->xaudio.Reset();
        return;
    }

    // Create reusable stereo 48 kHz SFX voice pool.
    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = kChannels;
    wf.nSamplesPerSec = kSampleRate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = kChannels * 2;
    wf.nAvgBytesPerSec = kSampleRate * wf.nBlockAlign;
    for (size_t i = 0; i < Impl::kSfxVoicePool; ++i) {
        if (FAILED(m_impl->xaudio->CreateSourceVoice(&m_impl->sfxVoices[i], &wf)))
            m_impl->sfxVoices[i] = nullptr;
    }

    // Pre-synthesize the short UI SFX buffers (all < 450 ms, finishes in ~5 ms total).
    for (size_t i = 0; i < static_cast<size_t>(Sfx::Count); ++i)
        m_impl->sfxBuffers[i] = SynthSfx(static_cast<Sfx>(i));

    m_impl->initialized = true;
    XBV_LOG_INFO("XAudio2 audio engine ready (%u Hz stereo, %zu SFX voices)", kSampleRate, Impl::kSfxVoicePool);

    // Synthesize ambient BGM loops & scan for custom WAV asynchronously so startup never stalls.
    m_impl->stopWorker = false;
    m_impl->bgmThread = std::thread([impl = m_impl]() {
        // Build the initially selected track first so music fades in almost immediately.
        int firstTrack = 0;
        {
            std::lock_guard<std::mutex> lk(impl->mutex);
            firstTrack = impl->settings.bgmTrack;
        }
        auto loadTrack = [&](int idx) {
            if (impl->stopWorker.load()) return;
            PcmBuffer buf;
            std::string customName;
            if (idx == static_cast<int>(core::BgmTrack::CustomWav)) {
                const std::wstring wavPath = FindCustomWav();
                if (!wavPath.empty() && LoadWavFile(wavPath, buf)) {
                    const size_t slash = wavPath.find_last_of(L"\\/");
                    customName = paths::ToUtf8(slash != std::wstring::npos ? wavPath.substr(slash + 1) : wavPath);
                    XBV_LOG_INFO("Audio: loaded custom WAV '%s' (%u Hz, %u ch)", customName.c_str(), buf.sampleRate,
                                 buf.channels);
                }
            } else {
                buf = SynthBgm(static_cast<core::BgmTrack>(idx));
            }
            if (impl->stopWorker.load()) return;
            std::lock_guard<std::mutex> lk(impl->mutex);
            if (!customName.empty()) impl->customWavName = customName;
            if (!buf.samples.empty()) {
                impl->bgmBuffers[idx] = std::move(buf);
                impl->bgmReady[idx] = true;
                if (impl->settings.bgmTrack == idx) impl->StartBgmLocked(idx);
            }
        };

        loadTrack(firstTrack);
        for (int idx = 0; idx < static_cast<int>(core::BgmTrack::Count); ++idx) {
            if (idx != firstTrack) loadTrack(idx);
        }
    });
}

void Engine::Shutdown() {
    if (!m_impl) return;
    m_impl->stopWorker = true;
    if (m_impl->bgmThread.joinable()) m_impl->bgmThread.join();

    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->StopBgmLocked();
    for (size_t i = 0; i < Impl::kSfxVoicePool; ++i) {
        if (m_impl->sfxVoices[i]) {
            m_impl->sfxVoices[i]->Stop(0);
            m_impl->sfxVoices[i]->DestroyVoice();
            m_impl->sfxVoices[i] = nullptr;
        }
    }
    if (m_impl->master) {
        m_impl->master->DestroyVoice();
        m_impl->master = nullptr;
    }
    m_impl->xaudio.Reset();
    m_impl->initialized = false;
}

void Engine::ApplySettings(const core::AppSettings& settings) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->settings = settings;
    if (!m_impl->initialized) return;
    if (!m_impl->settings.bgmEnabled || m_impl->settings.bgmVolume <= 0 || m_impl->suspended) {
        m_impl->StopBgmLocked();
    } else {
        m_impl->StartBgmLocked(m_impl->settings.bgmTrack);
    }
}

void Engine::SetSuspended(bool suspended) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if (m_impl->suspended == suspended) return;
    m_impl->suspended = suspended;
    if (!m_impl->initialized || !m_impl->xaudio) return;
    if (suspended) {
        m_impl->xaudio->StopEngine();
    } else {
        m_impl->xaudio->StartEngine();
        if (m_impl->settings.bgmEnabled && m_impl->settings.bgmVolume > 0)
            m_impl->StartBgmLocked(m_impl->settings.bgmTrack);
    }
}

void Engine::Play(Sfx sfx, float pitchRatio) {
    if (!m_impl) return;
    const size_t idx = static_cast<size_t>(sfx);
    if (idx >= static_cast<size_t>(Sfx::Count)) return;
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if (!m_impl->initialized || m_impl->suspended || !m_impl->settings.sfxEnabled || m_impl->settings.sfxVolume <= 0)
        return;
    const PcmBuffer& buf = m_impl->sfxBuffers[idx];
    if (buf.samples.empty()) return;

    // Pick a free voice from the pool, or steal the oldest round-robin voice.
    IXAudio2SourceVoice* v = nullptr;
    for (size_t k = 0; k < Impl::kSfxVoicePool; ++k) {
        IXAudio2SourceVoice* cand = m_impl->sfxVoices[(m_impl->nextSfxVoice + k) % Impl::kSfxVoicePool];
        if (!cand) continue;
        XAUDIO2_VOICE_STATE st{};
        cand->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (st.BuffersQueued == 0) {
            v = cand;
            m_impl->nextSfxVoice = (m_impl->nextSfxVoice + k + 1) % Impl::kSfxVoicePool;
            break;
        }
    }
    if (!v) {
        v = m_impl->sfxVoices[m_impl->nextSfxVoice];
        m_impl->nextSfxVoice = (m_impl->nextSfxVoice + 1) % Impl::kSfxVoicePool;
        if (!v) return;
        v->Stop(0);
        v->FlushSourceBuffers();
    }

    const float vol = static_cast<float>(m_impl->settings.sfxVolume) / 100.0f * 0.75f;
    v->SetVolume(vol);
    v->SetFrequencyRatio((std::clamp)(pitchRatio, 0.5f, 2.0f));

    XAUDIO2_BUFFER xb{};
    xb.AudioBytes = static_cast<UINT32>(buf.samples.size() * sizeof(int16_t));
    xb.pAudioData = reinterpret_cast<const BYTE*>(buf.samples.data());
    xb.Flags = XAUDIO2_END_OF_STREAM;
    if (SUCCEEDED(v->SubmitSourceBuffer(&xb))) v->Start(0);
}

std::string Engine::CustomWavName() const {
    if (!m_impl) return {};
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->customWavName;
}

}  // namespace xbv::audio

#else  // XBV_UI_PREVIEW — silent headless stub

namespace xbv::audio {

struct Engine::Impl {};
Engine::Engine() = default;
Engine::~Engine() = default;
void Engine::Init(const core::AppSettings&) {}
void Engine::Shutdown() {}
void Engine::ApplySettings(const core::AppSettings&) {}
void Engine::SetSuspended(bool) {}
void Engine::Play(Sfx, float) {}
std::string Engine::CustomWavName() const { return {}; }

}  // namespace xbv::audio

#endif

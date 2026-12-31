#include "pch.h"
#include "Platform/Audio.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"
#include "Core/Playlist.h"

#if !defined(XBV_UI_PREVIEW)

#include <fileapifromapp.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mfreadwrite.h>
#include <xaudio2.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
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

// ---------------------------------------------------------------------------------------------
// Soundtrack playlist: every track under Assets\Music (and LocalState\music for user files) is
// decoded on the fly with Media Foundation and streamed into one XAudio2 source voice, so only
// ~1.5 s of PCM is ever in memory. Tracks play in file-name order and the playlist loops forever.
// ---------------------------------------------------------------------------------------------

struct PlaylistEntry {
    std::wstring path;
    std::string name;  // display name (file stem)
};

void ScanMusicDir(const std::wstring& dir, std::vector<PlaylistEntry>& out) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExFromAppW((dir + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::string> names;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::string name = paths::ToUtf8(fd.cFileName);
        if (core::IsMusicFileName(name)) names.push_back(name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    core::SortPlaylistNames(names);
    for (const auto& n : names) out.push_back({dir + L"\\" + paths::ToWide(n), core::TrackDisplayName(n)});
}

std::vector<PlaylistEntry> BuildPlaylist() {
    std::vector<PlaylistEntry> list;
    ScanMusicDir(paths::InstalledLocation() + L"\\Assets\\Music", list);  // bundled soundtrack first
    ScanMusicDir(paths::LocalState() + L"\\music", list);                 // then any user-supplied songs
    return list;
}

// One decoded track: IMFSourceReader configured to output 16-bit PCM.
class TrackReader {
public:
    bool Open(const std::wstring& path, WAVEFORMATEX& fmtOut) {
        Close();
        if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &m_reader)) || !m_reader) return false;
        m_reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        m_reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);

        Microsoft::WRL::ComPtr<IMFMediaType> want;
        if (FAILED(MFCreateMediaType(&want))) return Fail();
        want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (FAILED(m_reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr,
                                                 want.Get())))
            return Fail();

        Microsoft::WRL::ComPtr<IMFMediaType> got;
        if (FAILED(m_reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &got)))
            return Fail();
        WAVEFORMATEX* wf = nullptr;
        UINT32 cb = 0;
        if (FAILED(MFCreateWaveFormatExFromMFMediaType(got.Get(), &wf, &cb, 0)) || !wf) return Fail();
        const bool ok = wf->wFormatTag == WAVE_FORMAT_PCM && wf->wBitsPerSample == 16 &&
                        (wf->nChannels == 1 || wf->nChannels == 2) && wf->nSamplesPerSec >= 8000;
        if (ok) fmtOut = *wf;
        CoTaskMemFree(wf);
        return ok ? true : Fail();
    }

    // Appends decoded PCM to `out`. Returns false at end of stream or on a read error.
    bool ReadChunk(std::vector<BYTE>& out) {
        if (!m_reader) return false;
        for (int guard = 0; guard < 8; ++guard) {
            DWORD flags = 0;
            Microsoft::WRL::ComPtr<IMFSample> sample;
            const HRESULT hr = m_reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr,
                                                    &flags, nullptr, &sample);
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) || (flags & MF_SOURCE_READERF_ERROR)) return false;
            if (!sample) continue;  // stream tick / media type change: ask again
            Microsoft::WRL::ComPtr<IMFMediaBuffer> buf;
            if (FAILED(sample->ConvertToContiguousBuffer(&buf))) return false;
            BYTE* data = nullptr;
            DWORD len = 0;
            if (FAILED(buf->Lock(&data, nullptr, &len))) return false;
            out.insert(out.end(), data, data + len);
            buf->Unlock();
            return true;
        }
        return false;
    }

    void Close() { m_reader.Reset(); }

private:
    bool Fail() {
        m_reader.Reset();
        return false;
    }
    Microsoft::WRL::ComPtr<IMFSourceReader> m_reader;
};

}  // namespace

struct Engine::Impl {
    static constexpr size_t kSfxVoicePool = 8;
    static constexpr float kBgmGain = 0.5f;           // music is mastered hot compared to the UI SFX
    static constexpr size_t kMaxQueuedBuffers = 8;    // ~2 s of look-ahead (0.25 s per buffer)

    Microsoft::WRL::ComPtr<IXAudio2> xaudio;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* sfxVoices[kSfxVoicePool] = {};
    size_t nextSfxVoice = 0;
    PcmBuffer sfxBuffers[static_cast<size_t>(Sfx::Count)];

    core::AppSettings settings;
    bool suspended = false;
    bool initialized = false;
    std::string nowPlaying;
    std::atomic<bool> stopWorker{false};
    std::mutex mutex;
    std::condition_variable cv;
    std::thread bgmThread;

    bool WantMusicLocked() const {
        return initialized && !suspended && settings.bgmEnabled && settings.bgmVolume > 0;
    }

    // Runs on bgmThread only: owns the Media Foundation reader and the streaming source voice.
    void MusicLoop() {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        const bool mf = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
        if (!mf) {
            XBV_LOG_WARN("Audio: Media Foundation unavailable, soundtrack disabled");
            if (com) CoUninitialize();
            return;
        }

        const std::vector<PlaylistEntry> playlist = BuildPlaylist();
        XBV_LOG_INFO("Audio: soundtrack playlist has %zu track(s)", playlist.size());
        for (const auto& e : playlist) XBV_LOG_INFO("Audio:   %s", e.name.c_str());

        TrackReader reader;
        IXAudio2SourceVoice* voice = nullptr;
        WAVEFORMATEX voiceFmt{};
        bool voicePlaying = false;
        bool readerOpen = false;
        bool endOfTrack = false;
        int current = -1;           // index of the track being decoded
        int consecutiveFailures = 0;
        std::vector<BYTE> pending;  // decoded PCM waiting to be queued
        std::deque<std::vector<BYTE>> inflight;  // buffers XAudio2 may still be reading

        auto destroyVoice = [&] {
            if (!voice) return;
            voice->Stop(0);
            voice->FlushSourceBuffers();
            voice->DestroyVoice();
            voice = nullptr;
            voicePlaying = false;
            inflight.clear();
        };
        auto openNext = [&](int idx) -> bool {
            WAVEFORMATEX fmt{};
            if (!reader.Open(playlist[static_cast<size_t>(idx)].path, fmt)) return false;
            // (Re)create the voice only when the decoded format changes between tracks.
            if (voice && (fmt.nChannels != voiceFmt.nChannels || fmt.nSamplesPerSec != voiceFmt.nSamplesPerSec)) {
                // Let the old tail drain before swapping formats.
                voice->Discontinuity();
                destroyVoice();
            }
            if (!voice) {
                if (FAILED(xaudio->CreateSourceVoice(&voice, &fmt))) {
                    voice = nullptr;
                    reader.Close();
                    return false;
                }
                voiceFmt = fmt;
            }
            std::lock_guard<std::mutex> lk(mutex);
            nowPlaying = playlist[static_cast<size_t>(idx)].name;
            return true;
        };

        while (!stopWorker.load()) {
            bool want = false;
            float volume = 0.0f;
            {
                std::unique_lock<std::mutex> lk(mutex);
                want = WantMusicLocked();
                volume = static_cast<float>(settings.bgmVolume) / 100.0f * kBgmGain;
                if (!want || playlist.empty()) {
                    if (voice && voicePlaying) {
                        voice->Stop(0);  // pause in place; resumes exactly where it stopped
                        voicePlaying = false;
                    }
                    cv.wait_for(lk, std::chrono::milliseconds(500));
                    continue;
                }
            }

            // Pick / open the track to decode.
            if (!readerOpen) {
                if (consecutiveFailures >= static_cast<int>(playlist.size())) {
                    XBV_LOG_WARN("Audio: no playable soundtrack file, retrying in 10 s");
                    consecutiveFailures = 0;
                    std::unique_lock<std::mutex> lk(mutex);
                    cv.wait_for(lk, std::chrono::seconds(10));
                    continue;
                }
                current = core::NextTrackIndex(current, static_cast<int>(playlist.size()));
                if (current < 0) continue;
                if (openNext(current)) {
                    readerOpen = true;
                    endOfTrack = false;
                    consecutiveFailures = 0;
                    XBV_LOG_INFO("Audio: now playing '%s'", playlist[static_cast<size_t>(current)].name.c_str());
                } else {
                    ++consecutiveFailures;
                    XBV_LOG_WARN("Audio: cannot decode '%s', skipping",
                                 playlist[static_cast<size_t>(current)].name.c_str());
                    continue;
                }
            }
            if (!voice) {
                readerOpen = false;
                continue;
            }

            voice->SetVolume(volume);

            // Recycle finished buffers, then top the queue up.
            XAUDIO2_VOICE_STATE st{};
            voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            while (inflight.size() > st.BuffersQueued) inflight.pop_front();

            const size_t chunkBytes = static_cast<size_t>(voiceFmt.nAvgBytesPerSec / 4);  // 0.25 s
            while ((!endOfTrack || !pending.empty()) && st.BuffersQueued < kMaxQueuedBuffers) {
                while (pending.size() < chunkBytes && !endOfTrack)
                    if (!reader.ReadChunk(pending)) endOfTrack = true;
                if (pending.empty()) break;

                inflight.push_back(std::move(pending));
                pending.clear();
                const std::vector<BYTE>& data = inflight.back();
                XAUDIO2_BUFFER xb{};
                xb.AudioBytes = static_cast<UINT32>(data.size());
                xb.pAudioData = data.data();
                if (FAILED(voice->SubmitSourceBuffer(&xb))) {
                    inflight.pop_back();
                    endOfTrack = true;
                    break;
                }
                voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            }

            if (!voicePlaying && st.BuffersQueued > 0) {
                voice->Start(0);
                voicePlaying = true;
            }
            // Track fully queued: move on to the next one right away so playback is gapless.
            if (endOfTrack && pending.empty()) {
                reader.Close();
                readerOpen = false;
                continue;
            }
            std::unique_lock<std::mutex> lk(mutex);
            cv.wait_for(lk, std::chrono::milliseconds(40));
        }

        destroyVoice();
        reader.Close();
        MFShutdown();
        if (com) CoUninitialize();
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
        if (FAILED(m_impl->xaudio->CreateSourceVoice(&m_impl->sfxVoices[i], &wf))) m_impl->sfxVoices[i] = nullptr;
    }

    // Pre-synthesize the short UI SFX buffers (all < 450 ms, finishes in ~5 ms total).
    for (size_t i = 0; i < static_cast<size_t>(Sfx::Count); ++i)
        m_impl->sfxBuffers[i] = SynthSfx(static_cast<Sfx>(i));

    m_impl->initialized = true;
    XBV_LOG_INFO("XAudio2 audio engine ready (%u Hz stereo, %zu SFX voices)", kSampleRate, Impl::kSfxVoicePool);

    // Soundtrack streaming runs on its own thread so startup and the UI thread never stall.
    m_impl->stopWorker = false;
    m_impl->bgmThread = std::thread([impl = m_impl] { impl->MusicLoop(); });
}

void Engine::Shutdown() {
    if (!m_impl) return;
    m_impl->stopWorker = true;
    m_impl->cv.notify_all();
    if (m_impl->bgmThread.joinable()) m_impl->bgmThread.join();

    std::lock_guard<std::mutex> lock(m_impl->mutex);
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
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        m_impl->settings = settings;
    }
    m_impl->cv.notify_all();  // the music thread re-evaluates on/off + volume immediately
}

void Engine::SetSuspended(bool suspended) {
    if (!m_impl) return;
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        if (m_impl->suspended == suspended) return;
        m_impl->suspended = suspended;
        if (!m_impl->initialized || !m_impl->xaudio) return;
        if (suspended) m_impl->xaudio->StopEngine();
        else m_impl->xaudio->StartEngine();
    }
    m_impl->cv.notify_all();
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

std::string Engine::NowPlaying() const {
    if (!m_impl) return {};
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->nowPlaying;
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
std::string Engine::NowPlaying() const { return {}; }

}  // namespace xbv::audio

#endif

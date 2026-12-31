// Pure C++ user preferences model + JSON serialization (persisted to LocalState\settings.json).
#pragma once

#include <string>

namespace xbv::core {

enum class BgmTrack : int {
    VaultAmbient = 0,
    NeonHorizon = 1,
    CustomWav = 2,
    Count = 3,
};

struct AppSettings {
    // Audio
    bool sfxEnabled = true;
    int sfxVolume = 80;  // 0..100 in steps of 10
    bool bgmEnabled = true;
    int bgmVolume = 45;  // 0..100 in steps of 10
    int bgmTrack = static_cast<int>(BgmTrack::VaultAmbient);

    // Appearance, language & browsing
    std::string language = "en";   // locale code matching Assets\Lang\<code>.json ("en", "pt-BR", "es", ...)
    bool animatedBg = true;        // animated aurora / silk ribbons / bokeh on active blades
    int featuredRotateSec = 12;    // 0 = Off, else 8 / 12 / 20 / 30
    bool showExperimental = true;  // show Experimental Apps in Browse

    void Clamp();
    std::string ToJson() const;
    static AppSettings FromJson(const std::string& json);
};

}  // namespace xbv::core

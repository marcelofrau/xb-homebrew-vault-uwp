#include "pch.h"
#include "Core/Settings.h"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace xbv::core {

namespace {

int SnapRotateSec(int sec) {
    constexpr int kAllowed[] = {0, 8, 12, 20, 30};
    int best = 12;
    int bestDiff = 999999;
    for (int v : kAllowed) {
        const int d = std::abs(sec - v);
        if (d < bestDiff) {
            bestDiff = d;
            best = v;
        }
    }
    return best;
}

}  // namespace

void AppSettings::Clamp() {
    sfxVolume = (std::clamp)((sfxVolume + 5) / 10 * 10, 0, 100);
    bgmVolume = (std::clamp)((bgmVolume + 5) / 10 * 10, 0, 100);
    bgmTrack = (std::clamp)(bgmTrack, 0, static_cast<int>(BgmTrack::Count) - 1);
    if (language.empty() || language.size() > 16) language = "en";
    featuredRotateSec = SnapRotateSec(featuredRotateSec);
}

std::string AppSettings::ToJson() const {
    AppSettings copy = *this;
    copy.Clamp();
    nlohmann::json j = {
        {"version", 1},
        {"language", copy.language},
        {"sfxEnabled", copy.sfxEnabled},
        {"sfxVolume", copy.sfxVolume},
        {"bgmEnabled", copy.bgmEnabled},
        {"bgmVolume", copy.bgmVolume},
        {"bgmTrack", copy.bgmTrack},
        {"animatedBg", copy.animatedBg},
        {"featuredRotateSec", copy.featuredRotateSec},
        {"showExperimental", copy.showExperimental},
    };
    return j.dump(2);
}

AppSettings AppSettings::FromJson(const std::string& jsonStr) {
    AppSettings s;
    try {
        const auto j = nlohmann::json::parse(jsonStr);
        if (!j.is_object()) return s;
        if (j.contains("language") && j["language"].is_string()) s.language = j["language"].get<std::string>();
        if (j.contains("sfxEnabled") && j["sfxEnabled"].is_boolean()) s.sfxEnabled = j["sfxEnabled"].get<bool>();
        if (j.contains("sfxVolume") && j["sfxVolume"].is_number_integer()) s.sfxVolume = j["sfxVolume"].get<int>();
        if (j.contains("bgmEnabled") && j["bgmEnabled"].is_boolean()) s.bgmEnabled = j["bgmEnabled"].get<bool>();
        if (j.contains("bgmVolume") && j["bgmVolume"].is_number_integer()) s.bgmVolume = j["bgmVolume"].get<int>();
        if (j.contains("bgmTrack") && j["bgmTrack"].is_number_integer()) s.bgmTrack = j["bgmTrack"].get<int>();
        if (j.contains("animatedBg") && j["animatedBg"].is_boolean()) s.animatedBg = j["animatedBg"].get<bool>();
        if (j.contains("featuredRotateSec") && j["featuredRotateSec"].is_number_integer())
            s.featuredRotateSec = j["featuredRotateSec"].get<int>();
        if (j.contains("showExperimental") && j["showExperimental"].is_boolean())
            s.showExperimental = j["showExperimental"].get<bool>();
    } catch (...) {
    }
    s.Clamp();
    return s;
}

}  // namespace xbv::core

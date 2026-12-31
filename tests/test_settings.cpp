#include "pch.h"
#include "TestRunner.h"
#include "Core/Settings.h"

using xbv::core::AppSettings;

TEST_CASE("Settings", "clamps volumes, track, language, and snaps rotate interval") {
    AppSettings s;
    s.sfxVolume = 133;
    s.bgmVolume = -15;
    s.language = "";
    s.featuredRotateSec = 17;  // nearest allowed in {0, 8, 12, 20, 30} is 20
    s.Clamp();

    CHECK_EQ(s.sfxVolume, 100);
    CHECK_EQ(s.bgmVolume, 0);
    CHECK_EQ(s.language, std::string("en"));
    CHECK_EQ(s.featuredRotateSec, 20);

    s.sfxVolume = 47;  // rounds to 50
    s.featuredRotateSec = 2;  // snaps to 0
    s.language = "this-language-code-is-way-too-long";
    s.Clamp();
    CHECK_EQ(s.sfxVolume, 50);
    CHECK_EQ(s.featuredRotateSec, 0);
    CHECK_EQ(s.language, std::string("en"));
}

TEST_CASE("Settings", "round-trips cleanly through JSON and survives malformed inputs") {
    AppSettings orig;
    orig.language = "pt-BR";
    orig.sfxEnabled = false;
    orig.sfxVolume = 60;
    orig.bgmEnabled = true;
    orig.bgmVolume = 30;
    orig.animatedBg = false;
    orig.featuredRotateSec = 30;
    orig.showExperimental = false;

    const std::string json = orig.ToJson();
    const AppSettings parsed = AppSettings::FromJson(json);
    CHECK_EQ(parsed.language, std::string("pt-BR"));
    CHECK_FALSE(parsed.sfxEnabled);
    CHECK_EQ(parsed.sfxVolume, 60);
    CHECK_TRUE(parsed.bgmEnabled);
    CHECK_EQ(parsed.bgmVolume, 30);
    CHECK_FALSE(parsed.animatedBg);
    CHECK_EQ(parsed.featuredRotateSec, 30);
    CHECK_FALSE(parsed.showExperimental);

    // Malformed / non-object JSON returns safe defaults.
    const AppSettings bad = AppSettings::FromJson("{not valid json");
    CHECK_EQ(bad.language, std::string("en"));
    CHECK_EQ(bad.sfxVolume, 80);

    // Legacy settings.json written by older builds (with bgmTrack) still loads.
    const AppSettings legacy = AppSettings::FromJson(R"({"bgmTrack": 2, "bgmVolume": 20, "language": "es"})");
    CHECK_EQ(legacy.bgmVolume, 20);
    CHECK_EQ(legacy.language, std::string("es"));

    const AppSettings arr = AppSettings::FromJson("[1, 2, 3]");
    CHECK_EQ(arr.featuredRotateSec, 12);
}

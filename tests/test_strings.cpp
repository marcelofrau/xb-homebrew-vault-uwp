#include "pch.h"
#include "TestRunner.h"
#include "Platform/Paths.h"
#include "Ui/Strings.h"

#include <cstdio>

using namespace xbv::ui;

namespace {

std::wstring MakeTempLangDir() {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"xbv_test_lang_" + std::to_wstring(GetCurrentProcessId());
    xbv::paths::RemoveTree(dir);
    xbv::paths::EnsureDirectory(dir);
    return dir;
}

void WriteFileText(const std::wstring& path, const std::string& content) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
        fwrite(content.data(), 1, content.size(), f);
        fclose(f);
    }
}

}  // namespace

TEST_CASE("Strings", "loads all bundled repository locales and switches languages cleanly") {
    const std::wstring langDir = std::wstring(XBV_REPO_ROOT_W) + L"src\\XBVault\\Assets\\Lang";
    InitLanguages(langDir);

    const auto& langs = AvailableLanguages();
    CHECK_TRUE(langs.size() >= 6);
    CHECK_EQ(langs[0].code, std::string("en"));
    CHECK_EQ(CurrentLanguageCode(), std::string("en"));
    CHECK_EQ(CurrentLanguageName(), std::string("English"));
    CHECK_EQ(std::string(T(S::BladeBrowse)), std::string("Browse"));

    CHECK_TRUE(SetLanguage("pt-br"));  // case-insensitive match
    CHECK_EQ(CurrentLanguageCode(), std::string("pt-BR"));
    CHECK_EQ(std::string(T(S::BladeBrowse)), std::string("Explorar"));

    CHECK_TRUE(SetLanguage("es"));
    CHECK_EQ(std::string(T(S::BladeAbout)), std::string("Acerca de"));

    CHECK_TRUE(SetLanguage("fr"));
    CHECK_EQ(std::string(T(S::BladeDownloads)), std::string("T\xC3\xA9l\xC3\xA9" "chargements"));

    CHECK_TRUE(SetLanguage("it"));
    CHECK_EQ(std::string(T(S::BladeSettings)), std::string("Impostazioni"));

    CHECK_TRUE(SetLanguage("de"));
    CHECK_EQ(std::string(T(S::BladeBrowse)), std::string("St\xC3\xB6" "bern"));

    // Unknown language falls back to English and returns false.
    CHECK_FALSE(SetLanguage("xx-ZZ"));
    CHECK_EQ(CurrentLanguageCode(), std::string("en"));
}

TEST_CASE("Strings", "handles partial locales, invalid JSON, and English fallback") {
    const std::wstring dir = MakeTempLangDir();
    WriteFileText(dir + L"\\broken.json", "{invalid");
    WriteFileText(dir + L"\\nocode.json", R"({"name":"Missing Code","strings":{}})");
    WriteFileText(dir + L"\\nl.json", R"({
      "code": "nl",
      "name": "Nederlands",
      "strings": {
        "blade_browse": "Bladeren",
        "unknown_key": "ignored",
        "blade_about": 12345
      }
    })");

    InitLanguages(dir);
    CHECK_EQ(AvailableLanguages().size(), size_t{2});
    CHECK_TRUE(SetLanguage("nl"));
    CHECK_EQ(std::string(T(S::BladeBrowse)), std::string("Bladeren"));
    // Omitted/non-string keys fall back to built-in English.
    CHECK_EQ(std::string(T(S::BladeAbout)), std::string("About"));

    xbv::paths::RemoveTree(dir);
}

TEST_CASE("Strings", "ToUpperUtf8 uppercases ASCII and Latin-1 accented letters") {
    CHECK_EQ(ToUpperUtf8("Browse 123"), std::string("BROWSE 123"));
    // "téléchargements" -> "TÉLÉCHARGEMENTS"
    CHECK_EQ(ToUpperUtf8("t\xC3\xA9l\xC3\xA9" "chargements"), std::string("T\xC3\x89L\xC3\x89" "CHARGEMENTS"));
    // "stöbern" -> "STÖBERN", "à propos" -> "À PROPOS"
    CHECK_EQ(ToUpperUtf8("st\xC3\xB6" "bern"), std::string("ST\xC3\x96" "BERN"));
    CHECK_EQ(ToUpperUtf8("\xC3\xA0 propos"), std::string("\xC3\x80 PROPOS"));
    // Already-uppercase Latin-1 stays unchanged ("É" = C3 89).
    CHECK_EQ(ToUpperUtf8("\xC3\x89"), std::string("\xC3\x89"));
}

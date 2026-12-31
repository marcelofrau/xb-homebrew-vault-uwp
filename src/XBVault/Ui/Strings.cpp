#include "pch.h"
#include "Ui/Strings.h"
#include "Core/PackageDiagnostics.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#include <fileapifromapp.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <unordered_map>

namespace xbv::ui {

namespace {

struct Entry {
    const char* key;
    const char* en;
};

// Canonical key names (used in Assets\Lang\*.json) + built-in English fallback.
constexpr Entry kTable[] = {
    {"app_title", "XB HOMEBREW VAULT"},
    {"app_subtitle", "Emulation Revival storefront"},

    {"blade_browse", "Browse"},
    {"blade_installed", "Installed"},
    {"blade_downloads", "Downloads"},
    {"blade_settings", "Settings"},
    {"blade_about", "About"},

    {"sub_browse", "Discover homebrew apps and emulators from Emulation Revival"},
    {"sub_installed", "Homebrew installed on this console"},
    {"sub_downloads", "Downloads and installs"},
    {"sub_settings", "Audio, appearance, install sources and maintenance"},
    {"sub_about", "The vault, its makers and its numbers"},

    {"tab_featured", "Featured"},
    {"tab_all", "All"},
    {"highlight", "HIGHLIGHT"},
    {"recently_updated", "RECENTLY UPDATED"},

    {"install", "Install"},
    {"update", "Update"},
    {"launch", "Launch"},
    {"uninstall", "Uninstall"},
    {"uninstalling", "Uninstalling..."},
    {"close", "Close"},
    {"details", "Details"},

    {"installed", "Installed"},
    {"not_installed", "Not installed"},
    {"update_available", "Update available"},
    {"experimental", "Experimental"},
    {"active", "ACTIVE"},

    {"hint_select", "Select"},
    {"hint_back", "Back"},
    {"hint_github", "GitHub page"},
    {"hint_search", "Search"},
    {"hint_category", "Category"},
    {"hint_blade", "Switch blade"},
    {"hint_adjust", "Adjust"},
    {"hint_toggle", "Toggle"},
    {"open_qr", "Open QR code"},

    {"loading_catalog", "Loading catalog..."},
    {"offline_catalog", "Offline: showing the cached catalog"},
    {"catalog_error", "Could not load the catalog"},
    {"no_installed", "No homebrew installed yet"},
    {"no_jobs", "No downloads yet"},
    {"no_jobs_hint", "Install an app from Browse, or use Settings to install from a URL or USB drive."},
    {"free", "free"},
    {"gamepad", "Gamepad"},
    {"no_gamepad", "No gamepad"},

    {"stage_queued", "Queued"},
    {"stage_resolving", "Resolving"},
    {"stage_downloading", "Downloading"},
    {"stage_extracting", "Extracting"},
    {"stage_installing", "Installing"},
    {"stage_done", "Done"},
    {"stage_failed", "Failed"},
    {"stage_cancelled", "Cancelled"},

    {"download_queue", "DOWNLOAD QUEUE"},
    {"overall", "OVERALL"},
    {"cancel", "Cancel"},
    {"clear_finished", "Clear finished"},
    {"update_all", "Update all"},
    {"retry", "Retry"},

    {"summary_active", "ACTIVE"},
    {"summary_done", "DONE"},
    {"summary_failed", "FAILED"},
    {"item_singular", "item"},
    {"item_plural", "items"},
    {"update_avail_singular", "update available"},
    {"update_avail_plural", "updates available"},
    {"packages_found_singular", "package found"},
    {"packages_found_plural", "packages found"},

    {"self_check", "Check for app updates"},
    {"self_checking", "Checking for updates..."},
    {"self_up_to_date", "XB Homebrew Vault is up to date"},
    {"self_available", "Update available"},
    {"self_installing", "Installing update..."},
    {"self_ready", "Update ready: restart to finish"},
    {"self_failed", "Update check failed"},
    {"self_update_now", "Update now"},
    {"restart_now", "Restart now"},
    {"self_check_short", "Check updates"},
    {"self_up_to_date_short", "Up to date"},

    {"usb_title", "Install from USB / file"},
    {"usb_scanning", "Scanning USB folder..."},
    {"usb_scanning_sub", "Looking inside xb-vault\\install for installable packages..."},
    {"usb_none", "No packages found in xb-vault\\install"},
    {"usb_empty_title", "No packages found yet"},
    {"usb_empty_drop_hint", "Copy your .msix, .appx, bundle or .zip files into the USB folder above, then press X to refresh — they will appear here ready to install."},
    {"usb_no_drive_title", "No USB drive detected"},
    {"usb_no_drive_hint", "Connect a USB drive or external HDD to your Xbox and press X to scan. XB Homebrew Vault will create E:\\xb-vault\\install automatically."},
    {"rescan", "Rescan"},
    {"url_title", "Install from URL"},
    {"url_supported_title", "SUPPORTED FORMATS & SOURCES"},
    {"url_supported_desc", "Paste a direct link to a package/archive, or a GitHub repo/release URL (also supports GoFile, Google Drive & OneDrive)."},
    {"kb_shift", "Shift"},
    {"kb_cursor", "Cursor"},
    {"kb_done", "Done"},
    {"kb_cancel", "Cancel"},
    {"kb_backspace", "Backspace"},
    {"kb_clear", "Clear"},

    {"search_title", "Search catalog"},
    {"clear_search", "Clear search"},
    {"search_placeholder", "Type app or emulator name..."},
    {"no_search_matches", "No apps match your search"},
    {"filter_prefix", "FILTER"},
    {"matches_singular", "match"},
    {"matches_plural", "matches"},

    {"confirm_uninstall", "Uninstall this app?"},
    {"yes", "Yes"},
    {"no", "No"},
    {"version", "Version"},
    {"released", "Released"},
    {"first_release", "First release"},
    {"source", "Source"},
    {"compatibility", "Compatibility"},
    {"contributors", "Contributors"},

    {"qr_open_edge", "Open in Xbox Edge"},
    {"qr_scan_hint", "Scan with your phone camera for quick access, or launch directly in Xbox Edge."},
    {"repository", "Repository"},
    {"overview", "OVERVIEW"},
    {"package_info", "PACKAGE INFO"},
    {"links_support", "LINKS & SUPPORT"},
    {"requirements", "REQUIREMENTS"},

    {"role_ported_by", "Ported by"},
    {"role_developers", "Developers"},
    {"role_maintainers", "Maintainers"},
    {"role_mod_authors", "Mod authors"},
    {"role_prebuilt_by", "Prebuilt by"},

    {"link_source_code", "Source Code"},
    {"link_setup_guide", "Setup Guide"},
    {"link_video_tutorial", "Video Tutorial"},
    {"link_release_notes", "Release Notes"},
    {"link_nav_cue_browse", "D-PAD DOWN TO BROWSE · OPENS QR CODE"},
    {"link_nav_cue_qr", "OPENS QR CODE"},
    {"author_by_prefix", "by "},

    {"link_uwp_repo", "UWP GitHub"},
    {"link_desktop_repo", "Desktop GitHub"},
    {"link_catalog", "Emulation Revival"},

    {"set_categories", "CATEGORIES"},
    {"set_quick_status", "QUICK STATUS"},
    {"set_cat_audio", "Audio"},
    {"set_cat_audio_sub", "SFX, music & volume"},
    {"set_cat_audio_title", "AUDIO & SOUND"},
    {"set_cat_audio_desc", "Tactile Xbox-style UI sound effects and ambient background music"},
    {"set_cat_appearance", "Appearance"},
    {"set_cat_appearance_sub", "Language, motion & filters"},
    {"set_cat_appearance_title", "APPEARANCE & LANGUAGE"},
    {"set_cat_appearance_desc", "Switch display language, blade motion, Featured rotation, and filters"},
    {"set_cat_install", "Install"},
    {"set_cat_install_sub", "URL, USB & updates"},
    {"set_cat_install_title", "INSTALL & SOURCES"},
    {"set_cat_install_desc", "Sideload packages directly from URLs, USB drives, or batch-update apps"},
    {"set_cat_system", "System"},
    {"set_cat_system_sub", "App updates & cache"},
    {"set_cat_system_title", "SYSTEM & MAINTENANCE"},
    {"set_cat_system_desc", "Keep XB Homebrew Vault up to date and manage local caches"},

    {"set_sfx", "UI sound effects"},
    {"set_sfx_desc", "Plays subtle tactile chimes on blade switches, focus moves and button presses."},
    {"set_sfx_vol", "Sound effects volume"},
    {"set_sfx_vol_desc", "Adjusts the loudness of UI navigation and action sound effects."},
    {"set_bgm", "Background music"},
    {"set_bgm_desc", "Plays the soundtrack playlist on repeat while you browse. Turn it off to keep only the UI sounds."},
    {"set_bgm_vol", "Music volume"},
    {"set_bgm_vol_desc", "Adjusts the soundtrack volume independently of sound effects."},

    {"set_language", "Language"},
    {"set_language_desc", "Switch interface language instantly. Drop additional .json files in Assets\\Lang to add more."},
    {"set_anim_bg", "Animated blade backgrounds"},
    {"set_anim_bg_desc", "Smooth drifting aurora glow, silk light waves and subtle bokeh particles on active blades."},
    {"set_rotate", "Featured auto-rotate"},
    {"set_rotate_desc", "How often the Browse > Featured hero card automatically rotates to another spotlight app."},
    {"set_show_exp", "Show experimental apps"},
    {"set_show_exp_desc", "Include experimental ports and early-build apps in Browse tabs and Featured highlights."},

    {"set_install_url", "Install from URL"},
    {"set_install_url_desc", "Download and install an .msix, .appx, .zip, or GitHub release directly from a web or LAN URL."},
    {"set_install_file", "Install from USB / file"},
    {"set_install_file_desc", "Install local homebrew packages placed in your USB drive's xb-vault\\install folder."},
    {"set_update_all_desc", "Queues updates for every installed homebrew app that has a newer catalog release."},

    {"set_self_desc", "Checks GitHub releases of XB Homebrew Vault UWP and stages in-place self-updates."},
    {"set_refresh", "Refresh catalog now"},
    {"set_refresh_desc", "Forces a fresh Emulation Revival catalog download and rescans installed packages."},
    {"set_clear_cache", "Clear download cache"},
    {"set_clear_cache_desc", "Deletes temporary downloaded installers and extracted files under TempState\\staging."},
    {"set_clear_img_cache", "Clear image cache"},
    {"set_clear_img_cache_desc", "Clears cached cover art from disk and memory so artwork re-fetches cleanly."},
    {"set_reset_defaults", "Reset settings to defaults"},
    {"set_reset_defaults_desc", "Restores language, audio volumes, and appearance preferences to defaults."},
    {"set_restart", "Restart app"},
    {"set_restart_desc", "Closes and relaunches XB Homebrew Vault immediately."},

    {"opt_on", "ON"},
    {"opt_off", "OFF"},
    {"opt_animated", "Animated"},
    {"opt_static", "Static"},
    {"opt_keyboard", "Keyboard"},
    {"opt_scan_drives", "Scan drives"},
    {"opt_all_up_to_date", "All up to date"},
    {"opt_temp_files", "Temp files"},
    {"opt_defaults", "Defaults"},
    {"opt_restart", "Restart"},
    {"opt_ready", "ready"},
    {"opt_cached", "cached"},
    {"opt_apps", "apps"},
    {"opt_found", "found"},
    {"coming_soon", "coming soon"},

    {"about_summary", "Native on-console homebrew storefront powered by Emulation Revival. Browse, install, update, launch and manage apps directly on your Xbox."},
    {"about_catalog_powered_by", "CATALOG POWERED BY"},
    {"about_stat_catalog", "CATALOG"},
    {"about_stat_catalog_sub", "apps & ports"},
    {"about_stat_installed", "INSTALLED"},
    {"about_stat_installed_sub", "on this console"},
    {"about_stat_updates", "UPDATES"},
    {"about_stat_updates_sub", "ready to install"},
    {"about_stat_this_app", "THIS APP"},
    {"about_credits", "CREDITS"},
    {"about_creator_role", "CREATOR & UWP PORT"},
    {"about_special_thanks", "SPECIAL THANKS"},
    {"about_porters_devs", "PORTERS & DEVELOPERS"},
    {"about_catalog_libs", "CATALOG & LIBRARIES"},
    {"about_disclaimer", "Community project. Not affiliated with or endorsed by Microsoft or Xbox."},

    {"toast_installed", "Installed"},
    {"toast_uninstalled", "Uninstalled"},
    {"toast_settings_reset", "Settings restored to defaults"},
    {"toast_staging_cleared", "Download cache cleared"},
    {"toast_images_cleared", "Image cache cleared"},
    {"job_checking_assets", "Checking release assets..."},
    {"job_copying_staging", "Copying to staging..."},

    {"diag_disk_full", "Not enough space on the console (ERROR_DISK_FULL)"},
    {"diag_open_failed", "Package could not be opened (corrupt download or invalid URI)"},
    {"diag_not_registered", "Package is not registered for this Xbox user (likely installed via Device Portal) — remove it in Device Portal"},
    {"diag_missing_dep", "A dependency is missing or the wrong version (VCLibs / UI.Xaml / .NET)"},
    {"diag_reg_failed", "Package registration failed — if this app was installed via Device Portal, uninstall it there first"},
    {"diag_install_failed", "Deployment failed — if this app was installed via Device Portal, remove it there and try again"},
    {"diag_remove_failed", "Xbox could not uninstall this app from inside Vault (likely installed via Device Portal) — remove it in Device Portal"},
    {"diag_already_exists", "This exact version is already installed with different contents or publisher (often via Device Portal) — uninstall it in Device Portal first"},
    {"diag_prereq_failed", "Package prerequisites not met (unsupported OS version or architecture)"},
    {"diag_in_use", "The app is currently running — close it first and try again"},
    {"diag_downgrade", "A newer or conflicting version is already installed (often via Device Portal) — uninstall it in Device Portal first"},
    {"diag_service_unavailable", "Xbox deployment service is unavailable — reboot the console and try again"},
    {"diag_untrusted_sig", "Package signature is not trusted on this console"},
    {"diag_access_denied", "Access denied — apps installed via Xbox Device Portal must be updated or uninstalled from Device Portal"},
    {"diag_sign_in_required", "Sign in with an Xbox profile in Dev Home to launch apps (0x8004090a)"},
    {"diag_split_reg", "Split user registration mismatch (Device Portal vs Vault) — remove the app in Device Portal and reinstall"},
    {"diag_self_update", "Update XB Homebrew Vault via Xbox Device Portal (scan the release QR in Settings or About)"},
    {"diag_uninstall_stuck", "App could not be removed from inside Vault (likely installed via Xbox Device Portal). Uninstall it in Device Portal."},
    {"diag_launch_refused", "Xbox could not launch this app from inside Vault — try opening it once from Dev Home"},
    {"diag_launch_failed_prefix", "Launch failed: "},
    {"diag_uninstall_failed_prefix", "Uninstall failed: "},

    {"relay_connected_badge", "Relay"},
    {"relay_offline_badge", "Companion offline"},
    {"relay_toast_connected", "Companion Relay connected: "},
    {"relay_toast_disconnected", "Companion Relay disconnected"},
    {"relay_required_title", "Companion Relay Required"},
    {"relay_required_msg", "Open XB Homebrew Vault (v3.0+) on your PC or Android phone on the same Wi-Fi/LAN and connect to your Xbox to unlock Install, Update, and Uninstall."},
    {"relay_guide_title", "Companion Relay Setup Guide"},
    {"relay_scan_btn", "Scan for Companion"},
    {"relay_scan_desc", "Searches your local Wi-Fi/LAN for XB Homebrew Vault Desktop or Android (v3.0+) running in Relay Mode."},
    {"relay_guide_btn", "Pairing guide & download (QR)"},
    {"relay_guide_desc", "Opens a QR code with the step-by-step Companion Relay guide and PC/Android download link."},
    {"relay_status_row", "Companion Relay"},
    {"relay_status_desc", "Xbox Dev Mode requires XB Homebrew Vault Desktop or Android on the same network to register installed apps in Dev Home."},
    {"relay_banner_hint", "Open XB Homebrew Vault (PC / Android) on the same Wi-Fi to unlock Install, Update & Uninstall"},
    {"hint_relay_guide", "Pairing guide"},
    {"opt_scanning", "Scanning..."},
    {"opt_connected", "Connected"},
    {"opt_offline", "Offline"},
    {"opt_guide_qr", "QR Guide"},
    {"reinstall_clean", "Uninstall & reinstall"},
    {"confirm_reinstall_clean", "Press A again to confirm (removes existing version first)"},
    {"job_removing_existing", "Removing existing version..."},
    {"diag_conflict_reinstall_hint", "Already installed with a different package or publisher — press A to uninstall and reinstall cleanly."},
    {"diag_downgrade_reinstall_hint", "A newer version is already installed — press A to uninstall it and install this version."},
    {"pc_only_message", "This is a PC app and cannot be installed on Xbox."},
    {"pc_only_badge", "PC ONLY"},
    {"open_project", "Project link"},
};

static_assert(std::size(kTable) == static_cast<size_t>(S::Count), "kTable out of sync with enum S");

struct LoadedLocale {
    LanguageInfo info;
    std::array<std::string, static_cast<size_t>(S::Count)> strings;
};

std::vector<LoadedLocale> g_locales;
std::vector<LanguageInfo> g_infos;
size_t g_activeIndex = 0;
bool g_initialized = false;

void EnsureDefaultLocale() {
    if (!g_locales.empty()) return;
    LoadedLocale en;
    en.info = {"en", "English"};
    for (size_t i = 0; i < static_cast<size_t>(S::Count); ++i) en.strings[i] = kTable[i].en;
    g_locales.push_back(std::move(en));
    g_infos = {{"en", "English"}};
    g_activeIndex = 0;
}

bool ReadTextFile(const std::wstring& path, std::string& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    _fseeki64(f, 0, SEEK_END);
    const int64_t sz = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    out.resize(static_cast<size_t>(sz > 0 ? sz : 0));
    const size_t got = out.empty() ? 0 : fread(out.data(), 1, out.size(), f);
    fclose(f);
    return !out.empty() && got == out.size();
}

}  // namespace

void InitLanguages(const std::wstring& langDir) {
    g_locales.clear();
    g_infos.clear();
    EnsureDefaultLocale();

    // Map key name -> enum index for O(1) JSON ingestion.
    std::unordered_map<std::string_view, size_t> keyToIdx;
    keyToIdx.reserve(static_cast<size_t>(S::Count));
    for (size_t i = 0; i < static_cast<size_t>(S::Count); ++i) keyToIdx.emplace(kTable[i].key, i);

    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExFromAppW((langDir + L"\\*.json").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                       nullptr, 0);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const std::wstring path = langDir + L"\\" + fd.cFileName;
            std::string raw;
            if (!ReadTextFile(path, raw)) continue;
            auto j = nlohmann::json::parse(raw.begin(), raw.end(), nullptr, /*allow_exceptions=*/false);
            if (j.is_discarded() || !j.is_object()) continue;

            const std::string code = j.value("code", std::string{});
            const std::string name = j.value("name", std::string{});
            if (code.empty() || name.empty()) continue;

            LoadedLocale loc;
            loc.info = {code, name};
            // Start from English fallback so partial translations never leave blank labels.
            for (size_t i = 0; i < static_cast<size_t>(S::Count); ++i) loc.strings[i] = kTable[i].en;
            if (auto it = j.find("strings"); it != j.end() && it->is_object()) {
                for (auto kv = it->begin(); kv != it->end(); ++kv) {
                    if (!kv->is_string()) continue;
                    auto found = keyToIdx.find(kv.key());
                    if (found != keyToIdx.end()) loc.strings[found->second] = kv->get<std::string>();
                }
            }

            // Replace built-in "en" if en.json is present, otherwise append.
            auto existing = std::find_if(g_locales.begin(), g_locales.end(), [&](const LoadedLocale& x) {
                return _stricmp(x.info.code.c_str(), code.c_str()) == 0;
            });
            if (existing != g_locales.end()) *existing = std::move(loc);
            else g_locales.push_back(std::move(loc));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    // Keep English first, sort all additional languages alphabetically by code.
    if (g_locales.size() > 1) {
        std::sort(g_locales.begin() + 1, g_locales.end(),
                  [](const LoadedLocale& a, const LoadedLocale& b) { return a.info.code < b.info.code; });
    }
    g_infos.clear();
    for (const auto& l : g_locales) g_infos.push_back(l.info);
    g_activeIndex = 0;
    g_initialized = true;
    XBV_LOG_INFO("i18n: loaded %zu language(s)", g_locales.size());
}

bool SetLanguage(const std::string& code) {
    EnsureDefaultLocale();
    for (size_t i = 0; i < g_locales.size(); ++i) {
        if (_stricmp(g_locales[i].info.code.c_str(), code.c_str()) == 0) {
            g_activeIndex = i;
            return true;
        }
    }
    g_activeIndex = 0;
    return false;
}

const std::string& CurrentLanguageCode() {
    EnsureDefaultLocale();
    return g_locales[g_activeIndex].info.code;
}

const std::string& CurrentLanguageName() {
    EnsureDefaultLocale();
    return g_locales[g_activeIndex].info.name;
}

const std::vector<LanguageInfo>& AvailableLanguages() {
    EnsureDefaultLocale();
    return g_infos;
}

const char* T(S key) {
    if (!g_initialized) EnsureDefaultLocale();
    return g_locales[g_activeIndex].strings[static_cast<size_t>(key)].c_str();
}

std::string LocalizeDeploymentHr(int32_t hr, const std::string& rawFallback) {
    S key = S::Count;
    switch (core::DiagForHr(hr)) {
        case core::DiagId::DiskFull: key = S::DiagDiskFull; break;
        case core::DiagId::OpenFailed: key = S::DiagOpenFailed; break;
        case core::DiagId::NotRegistered: key = S::DiagNotRegistered; break;
        case core::DiagId::MissingDep: key = S::DiagMissingDep; break;
        case core::DiagId::RegFailed: key = S::DiagRegFailed; break;
        case core::DiagId::InstallFailed: key = S::DiagInstallFailed; break;
        case core::DiagId::RemoveFailed: key = S::DiagRemoveFailed; break;
        case core::DiagId::AlreadyExists: key = S::DiagAlreadyExists; break;
        case core::DiagId::PrereqFailed: key = S::DiagPrereqFailed; break;
        case core::DiagId::InUse: key = S::DiagInUse; break;
        case core::DiagId::Downgrade: key = S::DiagDowngrade; break;
        case core::DiagId::ServiceUnavailable: key = S::DiagServiceUnavailable; break;
        case core::DiagId::UntrustedSig: key = S::DiagUntrustedSig; break;
        case core::DiagId::AccessDenied: key = S::DiagAccessDenied; break;
        case core::DiagId::SignInRequired: key = S::DiagSignInRequired; break;
        case core::DiagId::SplitReg: key = S::DiagSplitReg; break;
        case core::DiagId::None: break;
    }
    char hex[16];
    snprintf(hex, sizeof(hex), "0x%08X", static_cast<unsigned>(hr));
    if (key != S::Count) return std::string(T(key)) + " [" + hex + "]";
    if (!rawFallback.empty()) return rawFallback + " [" + hex + "]";
    return std::string(T(S::DiagInstallFailed)) + " [" + hex + "]";
}

std::string ToUpperUtf8(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    for (size_t i = 0; i < utf8.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(utf8[i]);
        if (b < 0x80) {
            out.push_back(static_cast<char>(b >= 'a' && b <= 'z' ? (b - 'a' + 'A') : b));
        } else if (b == 0xC3 && i + 1 < utf8.size()) {
            // Latin-1 Supplement lowercase block: U+00E0..U+00F6 (0xA0..0xB6) and U+00F8..U+00FE (0xB8..0xBE)
            const unsigned char b2 = static_cast<unsigned char>(utf8[i + 1]);
            out.push_back(static_cast<char>(b));
            if ((b2 >= 0xA0 && b2 <= 0xB6) || (b2 >= 0xB8 && b2 <= 0xBE))
                out.push_back(static_cast<char>(b2 - 0x20));
            else
                out.push_back(static_cast<char>(b2));
            ++i;
        } else {
            out.push_back(static_cast<char>(b));
        }
    }
    return out;
}

}  // namespace xbv::ui

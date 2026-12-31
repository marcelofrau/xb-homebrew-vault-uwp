// Localization system: JSON-driven multi-language UI string table.
//
// Built-in English fallback lives in Strings.cpp so no key is ever blank.
// Additional languages are auto-discovered from Assets\Lang\*.json at startup
// (shipped: en.json, pt-BR.json, es.json). Adding a new language requires only
// dropping a new <code.json> file into Assets\Lang\ — no C++ edits needed.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace xbv::ui {

enum class S {
    AppTitle, AppSubtitle,
    BladeBrowse, BladeInstalled, BladeDownloads, BladeSettings, BladeAbout,
    SubBrowse, SubInstalled, SubDownloads, SubSettings, SubAbout,
    TabFeatured, TabAll, Highlight, RecentlyUpdated,
    Install, Update, Launch, Uninstall, Uninstalling, Close, Details,
    Installed, NotInstalled, UpdateAvailable, Experimental, Active,
    HintSelect, HintBack, HintGitHub, HintSearch, HintCategory, HintBlade, HintAdjust, HintToggle, OpenQr,
    LoadingCatalog, OfflineCatalog, CatalogError, NoInstalled, NoJobs, NoJobsHint, Free, Gamepad, NoGamepad,
    StageQueued, StageResolving, StageDownloading, StageExtracting, StageInstalling, StageDone, StageFailed, StageCancelled,
    DownloadQueue, Overall, Cancel, ClearFinished, UpdateAll, Retry,
    SummaryActive, SummaryDone, SummaryFailed, ItemSingular, ItemPlural,
    UpdateAvailSingular, UpdateAvailPlural, PackagesFoundSingular, PackagesFoundPlural,
    SelfCheck, SelfChecking, SelfUpToDate, SelfAvailable, SelfInstalling, SelfReady, SelfFailed, SelfUpdateNow, RestartNow,
    SelfCheckShort, SelfUpToDateShort,
    UsbTitle, UsbScanning, UsbScanningSub, UsbNone, UsbEmptyTitle, UsbEmptyDropHint, UsbNoDriveTitle, UsbNoDriveHint,
    Rescan, UrlTitle, UrlSupportedTitle, UrlSupportedDesc, KbShift, KbCursor, KbDone, KbCancel, KbBackspace, KbClear,
    SearchTitle, ClearSearch, SearchPlaceholder, NoSearchMatches, FilterPrefix, MatchesSingular, MatchesPlural,
    ConfirmUninstall, Yes, No, Version, Released, FirstRelease, Source, Compatibility, Contributors,
    QrOpenEdge, QrScanHint, Repository, Overview, PackageInfo, LinksSupport, Requirements,
    RolePortedBy, RoleDevelopers, RoleMaintainers, RoleModAuthors, RolePrebuiltBy,
    LinkSourceCode, LinkSetupGuide, LinkVideoTutorial, LinkReleaseNotes, LinkNavCueBrowse, LinkNavCueQr, AuthorByPrefix,
    LinkUwpRepo, LinkDesktopRepo, LinkCatalog,
    SetCategories, SetQuickStatus,
    SetCatAudio, SetCatAudioSub, SetCatAudioTitle, SetCatAudioDesc,
    SetCatAppearance, SetCatAppearanceSub, SetCatAppearanceTitle, SetCatAppearanceDesc,
    SetCatInstall, SetCatInstallSub, SetCatInstallTitle, SetCatInstallDesc,
    SetCatSystem, SetCatSystemSub, SetCatSystemTitle, SetCatSystemDesc,
    SetSfx, SetSfxDesc, SetSfxVol, SetSfxVolDesc, SetBgm, SetBgmDesc, SetBgmVol, SetBgmVolDesc,
    SetLanguage, SetLanguageDesc, SetAnimBg, SetAnimBgDesc, SetRotate, SetRotateDesc, SetShowExp, SetShowExpDesc,
    SetInstallUrl, SetInstallUrlDesc, SetInstallFile, SetInstallFileDesc, SetUpdateAllDesc,
    SetSelfDesc, SetRefresh, SetRefreshDesc, SetClearCache, SetClearCacheDesc, SetClearImgCache, SetClearImgCacheDesc,
    SetResetDefaults, SetResetDefaultsDesc, SetRestart, SetRestartDesc,
    OptOn, OptOff, OptAnimated, OptStatic, OptKeyboard, OptScanDrives, OptAllUpToDate, OptTempFiles, OptDefaults, OptRestart,
    OptReady, OptCached, OptApps, OptFound, ComingSoon,
    AboutSummary, AboutCatalogPoweredBy, AboutStatCatalog, AboutStatCatalogSub, AboutStatInstalled, AboutStatInstalledSub,
    AboutStatUpdates, AboutStatUpdatesSub, AboutStatThisApp, AboutCredits, AboutCreatorRole, AboutSpecialThanks,
    AboutPortersDevs, AboutCatalogLibs, AboutDisclaimer,
    ToastInstalled, ToastUninstalled, ToastSettingsReset, ToastStagingCleared, ToastImagesCleared,
    JobCheckingAssets, JobCopyingStaging,
    DiagDiskFull, DiagOpenFailed, DiagNotRegistered, DiagMissingDep, DiagRegFailed, DiagInstallFailed,
    DiagRemoveFailed, DiagAlreadyExists, DiagPrereqFailed, DiagInUse, DiagDowngrade, DiagServiceUnavailable,
    DiagUntrustedSig, DiagAccessDenied, DiagSignInRequired, DiagSplitReg, DiagSelfUpdate,
    DiagUninstallStuck, DiagLaunchRefused, DiagLaunchFailedPrefix, DiagUninstallFailedPrefix,
    RelayConnectedBadge, RelayOfflineBadge, RelayToastConnected, RelayToastDisconnected,
    RelayRequiredTitle, RelayRequiredMsg, RelayGuideTitle, RelayScanBtn, RelayScanDesc,
    RelayGuideBtn, RelayGuideDesc, RelayStatusRow, RelayStatusDesc, RelayBannerHint, HintRelayGuide,
    OptScanning, OptConnected, OptOffline, OptGuideQr,
    ReinstallClean, ConfirmReinstallClean, JobRemovingExisting, DiagConflictReinstallHint, DiagDowngradeReinstallHint,
    PcOnlyMessage, PcOnlyBadge, OpenProject,
    Count
};

struct LanguageInfo {
    std::string code;  // e.g. "en", "pt-BR", "es"
    std::string name;  // native display name, e.g. "English", "Português (Brasil)", "Español"
};

// Scans `langDir` for *.json locale files and registers all valid languages.
// Safe to call once at startup (also works in tools/ui-preview).
void InitLanguages(const std::wstring& langDir);

// Switches active UI language immediately (unknown codes fall back to "en").
bool SetLanguage(const std::string& code);

const std::string& CurrentLanguageCode();
const std::string& CurrentLanguageName();
const std::vector<LanguageInfo>& AvailableLanguages();

// O(1) lookup for the active language (missing keys fall back to English).
const char* T(S key);

// Localized deployment/uninstall error formatter for Xbox Dev Mode HRESULTs.
std::string LocalizeDeploymentHr(int32_t hr, const std::string& rawFallback);

// UTF-8-aware uppercase conversion for ASCII + Latin-1 Supplement (PT/ES/FR/DE accents).
std::string ToUpperUtf8(std::string_view utf8);

}  // namespace xbv::ui

// UI string table. The app ships in English only; keeping every user-visible
// string here keeps wording consistent and makes a future translation a
// one-file change.
#pragma once

namespace xbv::ui {

enum class S {
    AppTitle, AppSubtitle,
    BladeBrowse, BladeInstalled, BladeDownloads, BladeSettings, BladeAbout,
    TabFeatured, TabAll, Highlight, RecentlyUpdated,
    Install, Update, Launch, Uninstall, Close, Details,
    Installed, UpdateAvailable, Experimental, Active,
    HintSelect, HintBack, HintGitHub, HintSearch, HintCategory, HintBlade,
    LoadingCatalog, OfflineCatalog, CatalogError, NoInstalled, NoJobs, Free, Gamepad, NoGamepad,
    StageQueued, StageResolving, StageDownloading, StageExtracting, StageInstalling, StageDone, StageFailed, StageCancelled,
    Cancel, ClearFinished, UpdateAll,
    SelfCheck, SelfChecking, SelfUpToDate, SelfAvailable, SelfInstalling, SelfReady, SelfFailed, SelfUpdateNow, RestartNow,
    UsbTitle, UsbScanning, UsbNone, Rescan, UrlTitle, KbShift, KbCursor, KbDone, KbCancel, KbBackspace,
    SetRefresh, SetClearCache, SetInstallUrl, SetInstallFile, ComingSoon,
    ConfirmUninstall, Yes, No, Version, Released, FirstRelease, Source, Compatibility, Contributors,
    SubBrowse, SubInstalled, SubDownloads, SubSettings, SubAbout,
    Count
};

const char* T(S key);

}  // namespace xbv::ui

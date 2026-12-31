// Store orchestrator: catalog + installed packages + install jobs.
//
// Threads: the UI thread only reads immutable snapshots (Snapshot()). Two
// workers do the blocking work: `control` (catalog, installed list, launch,
// uninstall) and `jobs` (download -> extract -> install, one at a time).
#pragma once

#include "Core/Catalog.h"
#include "Core/Installed.h"
#include "Core/Overrides.h"
#include "Core/RelayProtocol.h"
#include "Core/Settings.h"
#include "Platform/LocalFiles.h"

#include <set>

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace xbv::svc {

enum class JobStage { Queued, Resolving, Downloading, Extracting, Installing, Done, Failed, Cancelled };

inline bool IsFinished(JobStage s) { return s == JobStage::Done || s == JobStage::Failed || s == JobStage::Cancelled; }

struct Job {
    int id = 0;
    std::string itemId;    // empty for install-from-URL / install-from-file
    std::string title;
    std::string imageUrl;  // catalog artwork thumbnail (when available)
    JobStage stage = JobStage::Queued;
    double progress = 0.0;         // 0..1 within the current stage
    double overallProgress = 0.0;  // 0..1 across the full install pipeline
    bool hasExtractStep = false;   // true when the download includes a .zip archive
    uint64_t bytesDone = 0, bytesTotal = 0;
    uint64_t speedBytesPerSec = 0;
    std::string message;
    bool selfUpdate = false;              // installing a newer XB Homebrew Vault
    std::string conflictPackageFullName;  // non-empty when failed due to existing package conflict (offers Uninstall & Reinstall)
    std::string sourceUrl;                // retained for clean-reinstall of URL jobs
    std::wstring sourceLocalFile;         // retained for clean-reinstall of USB/local jobs
};

enum class CatalogStatus { Loading, Ready, Offline, Error };

// This app's own release channel (GitHub releases of the UWP repo).
inline constexpr const char* kSelfRepo = "marcelofrau/xb-homebrew-vault-uwp";

struct SelfUpdate {
    enum class State { Unknown, Checking, UpToDate, Available, Installing, ReadyToRestart, Failed };
    State state = State::Unknown;
    std::string current;     // running version
    std::string latest;      // newest release tag (normalized)
    std::string releaseUrl;  // html_url of the release
    std::string message;     // error / note
};

struct StoreSnapshot {
    core::Catalog catalog;
    uint64_t catalogSerial = 0;  // incremented whenever catalog contents change
    CatalogStatus catalogStatus = CatalogStatus::Loading;
    bool catalogFromCache = false;
    std::string catalogMessage;

    std::vector<core::InstalledPackage> installed;  // homebrew only (IsHomebrew)
    std::vector<int> installedToItem;               // per installed: catalog index or -1
    std::vector<int> itemToInstalled;               // per catalog item: installed index or -1

    std::shared_ptr<const core::Overrides> overrides;  // package-overrides.json (desktop's file)

    std::vector<Job> jobs;
    std::set<std::string> uninstallingPackages;  // fullNames currently running RemovePackageAsync
    SelfUpdate self;

    bool scanningLocal = false;
    bool scannedLocal = false;
    std::vector<files::LocalFile> localPackages;
    core::RelayInfo relay;
    bool relayScanning = false;
    uint64_t stagingFreeBytes = 0;
    core::AppSettings settings;
    std::string toast;  // last user-facing notice
    uint64_t toastSerial = 0;

    core::InstallState StateOf(size_t itemIndex) const;
    const core::InstalledPackage* InstalledFor(size_t itemIndex) const;
    bool HasActiveJobFor(const std::string& itemId) const;
    bool IsUninstalling(const std::string& fullName) const;
    std::vector<int> UpdatableItems() const;  // catalog indices with an update
};

class Store {
public:
    void Start();
    void Stop();

    std::shared_ptr<const StoreSnapshot> Snapshot() const;

    void RefreshCatalog(bool force);
    void RefreshInstalled();
    void Install(const std::string& itemId);
    void InstallFromUrl(const std::string& url);          // M3: needs on-screen keyboard UI
    void InstallFromFile(const std::wstring& localPath);  // M3: needs FileOpenPicker / USB browser UI
    void ReinstallClean(int failedJobId);
    void Uninstall(const std::string& fullName);
    void Launch(const std::string& familyName);
    void ClearStagingCache();
    void Cancel(int jobId);
    void ClearFinished();
    void UpdateAll();
    void CheckSelfUpdate();
    void InstallSelfUpdate();
    void ScanLocalPackages();
    void SetRelay(const core::RelayInfo& info);
    void ClearRelay(const std::string& tokenIfMatch = {});
    void DiscoverRelay();
    void UpdateSettings(const core::AppSettings& next);
    void ResetSettings();
    void Notify(const std::string& text);

    // tools/ui-preview only: show a canned snapshot without starting the workers.
    void InjectSnapshotForPreview(StoreSnapshot snap);

private:
    class Worker {
    public:
        void Start(const char* name);
        void Stop();
        void Post(std::function<void()> task);

    private:
        std::thread m_thread;
        std::mutex m_mutex;
        std::condition_variable m_cv;
        std::deque<std::function<void()>> m_queue;
        bool m_stop = false;
    };

    void Publish(const std::function<void(StoreSnapshot&)>& mutate);
    void RebuildMatches(StoreSnapshot& s) const;
    void Toast(const std::string& text);

    void DoLoadCatalog(bool force);
    void DoListInstalled();
    void DoInstall(int jobId, std::string itemId, std::string url, std::wstring localFile,
                   std::string replaceFullName = {});
    void DoLoadOverrides();
    void DoCheckSelfUpdate();
    void DoRelayWatchLoop();
    bool IsCancelled(int jobId);
    int AddJob(const std::string& itemId, const std::string& title, const std::string& imageUrl = {},
               bool selfUpdate = false, const std::string& sourceUrl = {}, const std::wstring& sourceLocalFile = {});
    void UpdateJob(int jobId, const std::function<void(Job&)>& mutate, bool throttle = false);

    mutable std::mutex m_snapMutex;
    std::shared_ptr<const StoreSnapshot> m_snap = std::make_shared<StoreSnapshot>();
    Worker m_control;
    Worker m_jobs;
    std::thread m_relayThread;
    std::mutex m_relayWaitMutex;
    std::condition_variable m_relayWaitCv;
    bool m_relayStop = false;
    bool m_relayScanRequested = false;
    std::atomic<int> m_nextJobId{1};
    std::mutex m_cancelMutex;
    std::set<int> m_cancelled;
    std::chrono::steady_clock::time_point m_lastProgressPublish{};
};

}  // namespace xbv::svc

// Store orchestrator: catalog + installed packages + install jobs.
//
// Threads: the UI thread only reads immutable snapshots (Snapshot()). Two
// workers do the blocking work: `control` (catalog, installed list, launch,
// uninstall) and `jobs` (download -> extract -> install, one at a time).
#pragma once

#include "Core/Catalog.h"
#include "Core/Installed.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace xbv::svc {

enum class JobStage { Queued, Resolving, Downloading, Extracting, Installing, Done, Failed };

struct Job {
    int id = 0;
    std::string itemId;  // empty for install-from-URL / install-from-file
    std::string title;
    JobStage stage = JobStage::Queued;
    double progress = 0.0;  // 0..1 within the current stage
    uint64_t bytesDone = 0, bytesTotal = 0;
    std::string message;
};

enum class CatalogStatus { Loading, Ready, Offline, Error };

struct StoreSnapshot {
    core::Catalog catalog;
    CatalogStatus catalogStatus = CatalogStatus::Loading;
    bool catalogFromCache = false;
    std::string catalogMessage;

    std::vector<core::InstalledPackage> installed;  // homebrew only (IsHomebrew)
    std::vector<int> installedToItem;               // per installed: catalog index or -1
    std::vector<int> itemToInstalled;               // per catalog item: installed index or -1

    std::vector<Job> jobs;
    uint64_t stagingFreeBytes = 0;
    std::string toast;  // last user-facing notice
    uint64_t toastSerial = 0;

    core::InstallState StateOf(size_t itemIndex) const;
    const core::InstalledPackage* InstalledFor(size_t itemIndex) const;
    bool HasActiveJobFor(const std::string& itemId) const;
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
    void Uninstall(const std::string& fullName);
    void Launch(const std::string& familyName);
    void ClearStagingCache();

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
    void DoInstall(int jobId, std::string itemId, std::string url, std::wstring localFile);
    void UpdateJob(int jobId, const std::function<void(Job&)>& mutate, bool throttle = false);

    mutable std::mutex m_snapMutex;
    std::shared_ptr<const StoreSnapshot> m_snap = std::make_shared<StoreSnapshot>();
    Worker m_control;
    Worker m_jobs;
    std::atomic<int> m_nextJobId{1};
    std::chrono::steady_clock::time_point m_lastProgressPublish{};
};

}  // namespace xbv::svc

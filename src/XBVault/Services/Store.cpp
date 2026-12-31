#include "pch.h"
#include "Services/Store.h"
#include "Core/AssetClassifier.h"
#include "Core/SelfUpdateCheck.h"
#include "Platform/Http.h"
#include "Platform/LocalFiles.h"
#include "Platform/Log.h"
#include "Platform/PackageService.h"
#include "Platform/Paths.h"
#include "Platform/Zip.h"
#include "Services/Resolver.h"

#include "nlohmann/json.hpp"

#include <regex>

namespace xbv::svc {

namespace {

constexpr int64_t kCatalogTtlSeconds = 6 * 60 * 60;  // same TTL as desktop (CatalogApiService.cs:24)
constexpr uint64_t kMinFreeBytes = 1ull << 30;        // refuse to stage below 1 GiB free (0x80070070 guard)

int64_t NowUnix() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

bool ReadFile(const std::wstring& path, std::string& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    _fseeki64(f, 0, SEEK_END);
    const int64_t size = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    out.resize(static_cast<size_t>(size > 0 ? size : 0));
    const size_t got = out.empty() ? 0 : fread(out.data(), 1, out.size(), f);
    fclose(f);
    return got == out.size();
}

bool WriteFileAtomic(const std::wstring& path, std::string_view data) {
    const std::wstring tmp = path + L".tmp";
    FILE* f = nullptr;
    if (_wfopen_s(&f, tmp.c_str(), L"wb") != 0 || !f) return false;
    const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    fclose(f);
    if (!ok) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::wstring CatalogCachePath() { return paths::LocalCache() + L"\\catalog.json"; }
std::wstring CatalogStampPath() { return paths::LocalCache() + L"\\catalog.fetched"; }
std::wstring StagingRoot() { return paths::TempState() + L"\\staging"; }
std::wstring OverridesCachePath() { return paths::LocalCache() + L"\\package-overrides.json"; }
std::wstring OverridesStampPath() { return paths::LocalCache() + L"\\package-overrides.fetched"; }
std::wstring SettingsPath() { return paths::LocalState() + L"\\settings.json"; }
constexpr int64_t kOverridesTtlSeconds = 24 * 60 * 60;

std::string FileNameOf(const std::wstring& path) { return paths::ToUtf8(path.substr(path.find_last_of(L"\\/") + 1)); }

}  // namespace

// ---------------------------------------------------------------- snapshot helpers

core::InstallState StoreSnapshot::StateOf(size_t itemIndex) const {
    if (itemIndex >= catalog.items.size()) return core::InstallState::NotInstalled;
    return core::StateFor(catalog.items[itemIndex], InstalledFor(itemIndex), overrides.get());
}

const core::InstalledPackage* StoreSnapshot::InstalledFor(size_t itemIndex) const {
    if (itemIndex >= itemToInstalled.size()) return nullptr;
    const int idx = itemToInstalled[itemIndex];
    return idx >= 0 ? &installed[static_cast<size_t>(idx)] : nullptr;
}

bool StoreSnapshot::HasActiveJobFor(const std::string& itemId) const {
    return std::any_of(jobs.begin(), jobs.end(), [&](const Job& j) { return j.itemId == itemId && !IsFinished(j.stage); });
}

bool StoreSnapshot::IsUninstalling(const std::string& fullName) const {
    return !fullName.empty() && uninstallingPackages.count(fullName) != 0;
}

std::vector<int> StoreSnapshot::UpdatableItems() const {
    std::vector<int> out;
    for (size_t i = 0; i < catalog.items.size(); ++i)
        if (StateOf(i) == core::InstallState::UpdateAvailable) out.push_back(static_cast<int>(i));
    return out;
}

// ---------------------------------------------------------------- worker

void Store::Worker::Start(const char* name) {
    m_stop = false;
    m_thread = std::thread([this, name] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);  // blocking .get() is legal here
        XBV_LOG_INFO("worker '%s' started", name);
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock lock(m_mutex);
                m_cv.wait(lock, [this] { return m_stop || !m_queue.empty(); });
                if (m_stop && m_queue.empty()) break;
                task = std::move(m_queue.front());
                m_queue.pop_front();
            }
            try {
                task();
            } catch (const winrt::hresult_error& e) {
                XBV_LOG_ERROR("worker '%s' task threw 0x%08X", name, static_cast<unsigned>(e.code()));
            } catch (const std::exception& e) {
                XBV_LOG_ERROR("worker '%s' task threw: %s", name, e.what());
            }
        }
        winrt::uninit_apartment();
    });
}

void Store::Worker::Stop() {
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable()) m_thread.join();
}

void Store::Worker::Post(std::function<void()> task) {
    {
        std::lock_guard lock(m_mutex);
        m_queue.push_back(std::move(task));
    }
    m_cv.notify_one();
}

// ---------------------------------------------------------------- store

void Store::Start() {
    // Load persisted preferences immediately so audio/UI boot with the user's saved choices.
    {
        std::string raw;
        if (ReadFile(SettingsPath(), raw)) {
            core::AppSettings loaded = core::AppSettings::FromJson(raw);
            Publish([&](StoreSnapshot& s) { s.settings = loaded; });
            XBV_LOG_INFO("settings: loaded from LocalState\\settings.json");
        }
    }
    m_control.Start("control");
    m_jobs.Start("jobs");
    // Remove leftover TempState\staging files (for example after a self-update terminated
    // the previous process mid-DoInstall via ForceTargetAppShutdown).
    m_jobs.Post([] { paths::RemoveTree(StagingRoot()); });
    m_control.Post([this] {
        DoLoadCatalog(false);
        DoLoadOverrides();
        DoListInstalled();
        DoCheckSelfUpdate();
    });
}

void Store::UpdateSettings(const core::AppSettings& next) {
    core::AppSettings clamped = next;
    clamped.Clamp();
    Publish([&](StoreSnapshot& s) { s.settings = clamped; });
    const std::string json = clamped.ToJson();
    m_control.Post([json] {
        paths::EnsureDirectory(paths::LocalState());
        if (!WriteFileAtomic(SettingsPath(), json)) XBV_LOG_WARN("settings: failed to save LocalState\\settings.json");
    });
}

void Store::ResetSettings() {
    UpdateSettings(core::AppSettings{});
    Toast("Settings restored to defaults");
}

void Store::Notify(const std::string& text) { Toast(text); }

void Store::Stop() {
    m_jobs.Stop();
    m_control.Stop();
}

void Store::InjectSnapshotForPreview(StoreSnapshot snap) {
    RebuildMatches(snap);
    std::lock_guard lock(m_snapMutex);
    m_snap = std::make_shared<StoreSnapshot>(std::move(snap));
}

std::shared_ptr<const StoreSnapshot> Store::Snapshot() const {
    std::lock_guard lock(m_snapMutex);
    return m_snap;
}

void Store::Publish(const std::function<void(StoreSnapshot&)>& mutate) {
    std::lock_guard lock(m_snapMutex);
    auto next = std::make_shared<StoreSnapshot>(*m_snap);
    mutate(*next);
    m_snap = std::move(next);
}

void Store::Toast(const std::string& text) {
    Publish([&](StoreSnapshot& s) {
        s.toast = text;
        ++s.toastSerial;
    });
}

void Store::RebuildMatches(StoreSnapshot& s) const {
    s.installedToItem.assign(s.installed.size(), -1);
    s.itemToInstalled.assign(s.catalog.items.size(), -1);
    for (size_t i = 0; i < s.installed.size(); ++i) {
        if (auto m = core::MatchCatalogItem(s.installed[i], s.catalog, s.overrides.get())) {
            s.installedToItem[i] = static_cast<int>(*m);
            // Several identities can map to one item; keep the highest version.
            int& slot = s.itemToInstalled[*m];
            if (slot < 0 || s.installed[static_cast<size_t>(slot)].version < s.installed[i].version)
                slot = static_cast<int>(i);
        }
    }
}

void Store::RefreshCatalog(bool force) {
    m_control.Post([this, force] { DoLoadCatalog(force); });
}

void Store::RefreshInstalled() {
    m_control.Post([this] { DoListInstalled(); });
}

void Store::DoLoadCatalog(bool force) {
    paths::EnsureDirectory(paths::LocalCache());

    // 1) Cached copy first, so the shelf renders instantly (and offline).
    std::string cached;
    int64_t fetchedAt = 0;
    if (ReadFile(CatalogCachePath(), cached)) {
        std::string stamp;
        if (ReadFile(CatalogStampPath(), stamp)) fetchedAt = _atoi64(stamp.c_str());
        core::Catalog cat;
        std::string err;
        if (core::ParseCatalog(cached, cat, err)) {
            Publish([&](StoreSnapshot& s) {
                s.catalog = std::move(cat);
                ++s.catalogSerial;
                s.catalogStatus = CatalogStatus::Ready;
                s.catalogFromCache = true;
                s.catalogMessage.clear();
                RebuildMatches(s);
            });
        }
    }

    const bool fresh = fetchedAt > 0 && NowUnix() - fetchedAt < kCatalogTtlSeconds;
    if (fresh && !force) {
        XBV_LOG_INFO("catalog: using cache (%lld s old)", static_cast<long long>(NowUnix() - fetchedAt));
        return;
    }

    // 2) Network refresh.
    const net::Response resp = net::GetString(core::kCatalogUrl);
    core::Catalog cat;
    std::string err;
    if (resp.ok && core::ParseCatalog(resp.body, cat, err)) {
        if (cat.schemaVersion != core::kExpectedSchemaVersion)
            XBV_LOG_WARN("catalog schemaVersion %d (expected %d)", cat.schemaVersion, core::kExpectedSchemaVersion);
        WriteFileAtomic(CatalogCachePath(), resp.body);
        WriteFileAtomic(CatalogStampPath(), std::to_string(NowUnix()));
        XBV_LOG_INFO("catalog: %zu items from network", cat.items.size());
        Publish([&](StoreSnapshot& s) {
            s.catalog = std::move(cat);
            ++s.catalogSerial;
            s.catalogStatus = CatalogStatus::Ready;
            s.catalogFromCache = false;
            s.catalogMessage.clear();
            RebuildMatches(s);
        });
        return;
    }

    const std::string why = resp.ok ? err : resp.error;
    XBV_LOG_WARN("catalog refresh failed: %s", why.c_str());
    Publish([&](StoreSnapshot& s) {
        // Stale cache beats nothing (desktop does the same, CatalogApiService.cs:103-112).
        s.catalogStatus = s.catalog.items.empty() ? CatalogStatus::Error : CatalogStatus::Offline;
        s.catalogMessage = why;
    });
}

void Store::DoListInstalled() {
    std::string err;
    auto all = pkg::ListInstalled(err);
    std::vector<core::InstalledPackage> homebrew;
    for (auto& p : all)
        if (p.IsHomebrew()) homebrew.push_back(std::move(p));
    std::sort(homebrew.begin(), homebrew.end(), [](const auto& a, const auto& b) {
        return _stricmp(a.displayName.c_str(), b.displayName.c_str()) < 0;
    });
    const uint64_t freeBytes = paths::FreeBytes(paths::TempState());
    XBV_LOG_INFO("installed: %zu packages, %zu homebrew, %llu MB free", all.size(), homebrew.size(),
                 static_cast<unsigned long long>(freeBytes >> 20));
    Publish([&](StoreSnapshot& s) {
        s.installed = std::move(homebrew);
        s.stagingFreeBytes = freeBytes;
        RebuildMatches(s);
    });
    if (!err.empty()) Toast("Could not list installed apps: " + err);
}

void Store::Install(const std::string& itemId) {
    const auto snap = Snapshot();
    if (snap->HasActiveJobFor(itemId)) return;
    std::string title = itemId;
    std::string imageUrl;
    for (const auto& it : snap->catalog.items)
        if (it.id == itemId) {
            title = it.title;
            imageUrl = it.imageUrl;
            break;
        }

    const int id = AddJob(itemId, title, imageUrl);
    m_jobs.Post([this, id, itemId] { DoInstall(id, itemId, {}, {}); });
}

void Store::InstallFromUrl(const std::string& url) {
    const int id = AddJob({}, FileNameFromUrl(url));
    m_jobs.Post([this, id, url] { DoInstall(id, {}, url, {}); });
}

void Store::InstallFromFile(const std::wstring& localPath) {
    const int id = AddJob({}, FileNameOf(localPath));
    m_jobs.Post([this, id, localPath] { DoInstall(id, {}, {}, localPath); });
}

void Store::UpdateJob(int jobId, const std::function<void(Job&)>& mutate, bool throttle) {
    if (throttle) {
        const auto now = std::chrono::steady_clock::now();
        if (now - m_lastProgressPublish < std::chrono::milliseconds(100)) return;
        m_lastProgressPublish = now;
    }
    Publish([&](StoreSnapshot& s) {
        for (Job& j : s.jobs)
            if (j.id == jobId) mutate(j);
    });
}

int Store::AddJob(const std::string& itemId, const std::string& title, const std::string& imageUrl, bool selfUpdate) {
    const int id = m_nextJobId++;
    Job j;
    j.id = id;
    j.itemId = itemId;
    j.title = title;
    j.imageUrl = imageUrl;
    j.selfUpdate = selfUpdate;
    Publish([&](StoreSnapshot& s) { s.jobs.push_back(j); });
    return id;
}

bool Store::IsCancelled(int jobId) {
    std::lock_guard lock(m_cancelMutex);
    return m_cancelled.count(jobId) != 0;
}

void Store::Cancel(int jobId) {
    {
        std::lock_guard lock(m_cancelMutex);
        m_cancelled.insert(jobId);
    }
    // Queued jobs flip right away; running ones stop at the next progress tick or stage.
    UpdateJob(jobId, [](Job& j) {
        if (j.stage == JobStage::Queued) {
            j.stage = JobStage::Cancelled;
            j.message = "Cancelled";
        }
    });
}

void Store::ClearFinished() {
    Publish([](StoreSnapshot& s) {
        s.jobs.erase(std::remove_if(s.jobs.begin(), s.jobs.end(), [](const Job& j) { return IsFinished(j.stage); }),
                     s.jobs.end());
    });
}

void Store::UpdateAll() {
    const auto snap = Snapshot();
    for (int i : snap->UpdatableItems()) Install(snap->catalog.items[static_cast<size_t>(i)].id);
}

void Store::DoInstall(int jobId, std::string itemId, std::string url, std::wstring localFile) {
    if (IsCancelled(jobId)) return;  // cancelled while queued
    const std::wstring staging = StagingRoot() + L"\\" + std::to_wstring(jobId);
    auto finish = [&](JobStage stage, const std::string& why) {
        if (stage == JobStage::Failed) XBV_LOG_WARN("job %d failed: %s", jobId, why.c_str());
        UpdateJob(jobId, [&](Job& j) {
            j.stage = stage;
            j.message = why;
            j.speedBytesPerSec = 0;
            if (stage == JobStage::Done) {
                j.progress = 1.0;
                j.overallProgress = 1.0;
            }
        });
        paths::RemoveTree(staging);
    };
    auto fail = [&](const std::string& why) { finish(JobStage::Failed, why); };
    auto cancelled = [&] {
        if (!IsCancelled(jobId)) return false;
        finish(JobStage::Cancelled, "Cancelled");
        return true;
    };

    // Overall pipeline weights so overallProgress increases smoothly across stages:
    //   Network + zip:   Resolve 0..5%, Download 5..55%, Extract 55..72%, Install 72..100%
    //   Network direct:  Resolve 0..5%, Download 5..65%, Install 65..100%
    //   Local + zip:     Extract 0..35%, Install 35..100%
    //   Local direct:    Install 0..100%
    const bool isLocal = !localFile.empty();
    bool hasZip = false;
    auto overallFor = [&](JobStage st, double stageP) -> double {
        stageP = (std::clamp)(stageP, 0.0, 1.0);
        if (isLocal) {
            if (hasZip) {
                if (st == JobStage::Extracting) return 0.35 * stageP;
                if (st == JobStage::Installing) return 0.35 + 0.65 * stageP;
            } else {
                if (st == JobStage::Installing) return stageP;
            }
            return stageP;
        }
        if (st == JobStage::Resolving) return 0.05 * stageP;
        if (hasZip) {
            if (st == JobStage::Downloading) return 0.05 + 0.50 * stageP;
            if (st == JobStage::Extracting) return 0.55 + 0.17 * stageP;
            if (st == JobStage::Installing) return 0.72 + 0.28 * stageP;
        } else {
            if (st == JobStage::Downloading) return 0.05 + 0.60 * stageP;
            if (st == JobStage::Installing) return 0.65 + 0.35 * stageP;
        }
        return stageP;
    };

    // 0) Space guard before touching the disk (0x80070070 aborts mid-install otherwise).
    const uint64_t freeBytes = paths::FreeBytes(paths::TempState());
    if (freeBytes && freeBytes < kMinFreeBytes) return fail(pkg::HintFor(static_cast<int32_t>(0x80070070)));

    // Capture catalog fallback URLs (releaseNotesUrl / sourceCodeUrl) in case a
    // catalog download link points to a setup/helper zip without a .msix/.appx.
    std::string fallbackReleaseNotesUrl, fallbackSourceCodeUrl;
    if (!itemId.empty()) {
        const auto snap = Snapshot();
        for (const auto& it : snap->catalog.items)
            if (it.id == itemId) {
                fallbackReleaseNotesUrl = it.releaseNotesUrl;
                fallbackSourceCodeUrl = it.sourceCodeUrl;
                break;
            }
    }

    // 1) Resolve.
    std::vector<core::ReleaseAsset> toFetch;
    std::vector<std::wstring> localFiles;
    if (isLocal) {
        localFiles.push_back(localFile);
    } else {
        UpdateJob(jobId, [&](Job& j) {
            j.stage = JobStage::Resolving;
            j.progress = 0.25;
            j.overallProgress = overallFor(JobStage::Resolving, 0.25);
            j.message = "Checking release assets...";
        });
        Resolved res;
        if (!itemId.empty()) {
            const auto snap = Snapshot();
            const core::CatalogItem* item = nullptr;
            for (const auto& it : snap->catalog.items)
                if (it.id == itemId) item = &it;
            if (!item) return fail("item vanished from the catalog");
            res = ResolveItem(*item);
        } else {
            res = ResolveUrl(url);
        }
        if (!res.ok) return fail(res.error);
        toFetch.push_back(res.main);
        for (auto& d : res.dependencies) toFetch.push_back(std::move(d));
    }
    if (cancelled()) return;

    // 2 + 3) Download & extract. If a downloaded archive turns out to be a PC setup/data
    //        zip (like GameVault-Setup.zip) with no .msix/.appx inside, fall back once to
    //        the parent GitHub release so we pick the real Xbox package next to it.
    std::vector<std::wstring> packages;
    std::set<std::string> triedUrls;
    bool triedReleaseFallback = false;

    for (;;) {
        hasZip = std::any_of(toFetch.begin(), toFetch.end(),
                             [](const core::ReleaseAsset& a) {
                                 return core::KindFromFileName(a.name) == core::PackageKind::Zip;
                             }) ||
                 std::any_of(localFiles.begin(), localFiles.end(), [](const std::wstring& f) {
                     return core::KindFromFileName(FileNameOf(f)) == core::PackageKind::Zip;
                 });
        UpdateJob(jobId, [&](Job& j) { j.hasExtractStep = hasZip; });

        // 2) Download into TempState\staging\<job>\.
        if (!toFetch.empty()) {
            paths::EnsureDirectory(staging);
            const size_t totalAssets = toFetch.size();
            for (size_t idx = 0; idx < totalAssets; ++idx) {
                const auto& asset = toFetch[idx];
                triedUrls.insert(asset.url);
                std::string label = asset.name;
                if (totalAssets > 1)
                    label += " (" + std::to_string(idx + 1) + "/" + std::to_string(totalAssets) + ")";
                UpdateJob(jobId, [&](Job& j) {
                    j.stage = JobStage::Downloading;
                    j.message = label;
                    j.progress = 0.0;
                    j.bytesDone = 0;
                    j.bytesTotal = asset.size;
                    j.speedBytesPerSec = 0;
                    j.overallProgress = overallFor(JobStage::Downloading,
                                                   static_cast<double>(idx) / static_cast<double>(totalAssets));
                });

                const auto dlStart = std::chrono::steady_clock::now();
                auto prevTick = dlStart;
                uint64_t prevBytes = 0;
                double smoothBps = 0.0;

                const std::wstring dest = staging + L"\\" + paths::ToWide(asset.name);
                const net::Response r = net::DownloadToFile(asset.url, dest, [&](uint64_t done, uint64_t total) {
                    const auto now = std::chrono::steady_clock::now();
                    const double dt = std::chrono::duration<double>(now - prevTick).count();
                    if (dt >= 0.15) {
                        const double inst = static_cast<double>(done - prevBytes) / dt;
                        smoothBps = smoothBps > 0.0 ? (smoothBps * 0.65 + inst * 0.35) : inst;
                        prevTick = now;
                        prevBytes = done;
                    }
                    const double fileP = total ? static_cast<double>(done) / static_cast<double>(total) : 0.0;
                    const double allDlP = (static_cast<double>(idx) + fileP) / static_cast<double>(totalAssets);
                    UpdateJob(
                        jobId,
                        [&](Job& j) {
                            j.bytesDone = done;
                            j.bytesTotal = total;
                            j.progress = fileP;
                            j.speedBytesPerSec = static_cast<uint64_t>(smoothBps > 0.0 ? smoothBps : 0.0);
                            j.overallProgress = overallFor(JobStage::Downloading, allDlP);
                        },
                        /*throttle=*/true);
                    return !IsCancelled(jobId);
                });
                if (cancelled()) return;
                if (!r.ok) return fail("download failed: " + r.error);
                localFiles.push_back(dest);
            }
        }

        // 3) Unzip release archives; keep only installable files.
        packages.clear();
        std::string lastZipError;
        size_t zipCount = 0;
        for (const auto& f : localFiles)
            if (core::KindFromFileName(FileNameOf(f)) == core::PackageKind::Zip) ++zipCount;
        size_t zipDone = 0;

        for (const auto& f : localFiles) {
            if (core::KindFromFileName(FileNameOf(f)) == core::PackageKind::Zip) {
                UpdateJob(jobId, [&](Job& j) {
                    j.stage = JobStage::Extracting;
                    j.progress = 0.0;
                    j.bytesDone = 0;
                    j.bytesTotal = 0;
                    j.speedBytesPerSec = 0;
                    j.message = FileNameOf(f);
                    j.overallProgress = overallFor(JobStage::Extracting,
                                                   static_cast<double>(zipDone) / static_cast<double>(zipCount));
                });
                zip::Extracted ex = zip::ExtractPackages(
                    f, staging + L"\\unzipped",
                    [&](uint64_t done, uint64_t total, const std::string& entryName) {
                        const double zp = total ? static_cast<double>(done) / static_cast<double>(total) : 0.0;
                        const double allZp = (static_cast<double>(zipDone) + zp) / static_cast<double>(zipCount);
                        UpdateJob(
                            jobId,
                            [&](Job& j) {
                                j.bytesDone = done;
                                j.bytesTotal = total;
                                j.progress = zp;
                                j.message = entryName;
                                j.overallProgress = overallFor(JobStage::Extracting, allZp);
                            },
                            /*throttle=*/true);
                        return !IsCancelled(jobId);
                    });
                if (ex.cancelled || cancelled()) return;
                if (ex.ok) {
                    for (auto& p : ex.files) packages.push_back(std::move(p));
                } else {
                    lastZipError = ex.error;
                }
                ++zipDone;
            } else {
                packages.push_back(f);
            }
        }
        if (cancelled()) return;

        // Check if we have a main installable package.
        std::vector<core::ReleaseAsset> probeAssets;
        for (const auto& p : packages) probeAssets.push_back({FileNameOf(p), paths::ToUtf8(p), 0});
        if (core::SelectBestAsset(probeAssets).has_value()) break;

        // No installable package inside the downloaded zip(s): try the sibling GitHub release once!
        if (!triedReleaseFallback && !isLocal) {
            triedReleaseFallback = true;
            std::vector<std::string> candidates;
            for (const auto& a : toFetch)
                if (auto ghRel = GitHubReleaseUrlFromAsset(a.url)) candidates.push_back(*ghRel);
            if (!fallbackReleaseNotesUrl.empty()) candidates.push_back(fallbackReleaseNotesUrl);
            if (!fallbackSourceCodeUrl.empty()) candidates.push_back(fallbackSourceCodeUrl);

            Resolved alt;
            for (const auto& cand : candidates) {
                UpdateJob(jobId, [&](Job& j) {
                    j.stage = JobStage::Resolving;
                    j.progress = 0.6;
                    j.speedBytesPerSec = 0;
                    j.message = "Archive had no package; checking GitHub release...";
                });
                alt = ResolveGitHubRelease(cand, triedUrls);
                if (alt.ok) {
                    XBV_LOG_INFO("job %d: zip had no package; switching to GitHub release asset %s", jobId,
                                 alt.main.name.c_str());
                    break;
                }
            }
            if (alt.ok) {
                toFetch.clear();
                localFiles.clear();
                paths::RemoveTree(staging);
                toFetch.push_back(std::move(alt.main));
                for (auto& d : alt.dependencies) toFetch.push_back(std::move(d));
                continue;
            }
        }

        return fail(lastZipError.empty() ? "no installable package found" : lastZipError);
    }

    // 4) Split main package vs dependencies with the same scorer as the desktop app.
    std::vector<core::ReleaseAsset> asAssets;
    for (const auto& p : packages) asAssets.push_back({FileNameOf(p), paths::ToUtf8(p), 0});
    const auto main = core::SelectBestAsset(asAssets);
    if (!main) return fail("no installable package found");
    std::vector<std::wstring> deps;
    for (const auto& d : core::SelectDependencies(asAssets))
        if (d.url != main->url) deps.push_back(paths::ToWide(d.url));
    std::wstring mainPath = paths::ToWide(main->url);

    // 5) Self-update guard: on Xbox Dev Mode, Device Portal installs packages for both
    //    XBOX\DefaultAccount and XBOX\UserMgr2, whereas in-app PackageManager can only
    //    update UserMgr2 (all-user APIs return E_ACCESSDENIED). Self-updating via
    //    PackageManager leaves DefaultAccount on the old version and bricks the Dev Home
    //    tile with 0x80073D06 / 0x8D160120 (measured live on Series X). Refuse safely
    //    here instead of corrupting the installed package; the UI opens the release QR.
    const auto identity = pkg::ReadIdentity(mainPath);
    const core::PackageIdentity self = pkg::CurrentIdentity();
    const bool isSelf = identity && !self.name.empty() && identity->name == self.name;
    if (isSelf) {
        XBV_LOG_WARN("job %d: blocked in-place self-update (%s -> %s) to avoid Xbox DefaultAccount split registration",
                     jobId, self.version.ToString().c_str(), identity->version.ToString().c_str());
        return fail("Update XB Homebrew Vault via Xbox Device Portal (scan the release QR in Settings or About)");
    }

    // 6) Install.
    // On Xbox Dev Mode, DeferRegistrationWhenPackagesAreInUse=true stages the new
    // package only under NT AUTHORITY\SYSTEM and neither RequestRestartAsync nor
    // relaunching from Dev Home completes user registration (verified on Series X:
    // 0.9.0.17 stayed registered for UserMgr2 while 0.9.1.18 remained SYSTEM-only).
    // Using ForceShutdown (ForceTargetAppShutdown=true, Defer=false) lets the
    // out-of-process AppXDeploymentServer terminate this process, register the new
    // version immediately for the active user, and clean up the old version.
    UpdateJob(jobId, [&](Job& j) {
        j.stage = JobStage::Installing;
        j.progress = 0.0;
        j.bytesDone = 0;
        j.bytesTotal = 0;
        j.speedBytesPerSec = 0;
        j.overallProgress = overallFor(JobStage::Installing, 0.0);
        j.message = isSelf ? "Applying update (app will close/restart)..."
                           : (identity && !identity->displayName.empty()
                                  ? identity->displayName + "  v" + identity->version.ToString()
                                  : main->name);
    });
    auto install = [&](const std::wstring& path) {
        return pkg::Install(
            path, deps,
            [&](double p) {
                UpdateJob(
                    jobId,
                    [&](Job& j) {
                        j.progress = p;
                        j.overallProgress = overallFor(JobStage::Installing, p);
                    },
                    /*throttle=*/true);
            },
            pkg::InstallMode::ForceShutdown);
    };
    pkg::Result r = install(mainPath);

    // A file installed in place from USB may be unreadable for the deployment service:
    // copy it into staging and retry once. (UNVERIFIED on Xbox which case applies.)
    const bool inStaging = mainPath.rfind(StagingRoot(), 0) == 0;
    if (!r.ok && !inStaging &&
        (static_cast<uint32_t>(r.hr) == 0x80070005 || static_cast<uint32_t>(r.hr) == 0x80073CF0)) {
        paths::EnsureDirectory(staging);
        const std::wstring copy = staging + L"\\" + paths::ToWide(main->name);
        UpdateJob(jobId, [](Job& j) { j.message = "Copying to staging..."; });
        if (files::CopyPackageFile(mainPath, copy)) r = install(copy);
    }
    paths::RemoveTree(staging);  // always free TempState, success or not
    if (!r.ok) {
        if (isSelf) Publish([&](StoreSnapshot& s) {
            s.self.state = SelfUpdate::State::Failed;
            s.self.message = r.error;
        });
        return fail(r.error.empty() ? log::Format("install failed 0x%08X", static_cast<unsigned>(r.hr)) : r.error);
    }

    if (isSelf) {
        Publish([&](StoreSnapshot& s) {
            s.self.state = SelfUpdate::State::ReadyToRestart;
            s.self.latest = identity->version.ToString();
        });
        finish(JobStage::Done, r.deferred ? "Update ready: restart to finish" : "Updated");
        Toast("Update ready. Restart XB Homebrew Vault to finish.");
        return;
    }
    finish(JobStage::Done, "Installed");
    DoListInstalled();
    Toast("Installed");
}

// ---------------------------------------------------------------- overrides / self-update / USB

void Store::DoLoadOverrides() {
    // Same file the desktop app uses (AppUrls.cs:21-22), cached for 24 h, stale copy if offline.
    std::string body, stamp;
    int64_t fetchedAt = 0;
    const bool cached = ReadFile(OverridesCachePath(), body);
    if (ReadFile(OverridesStampPath(), stamp)) fetchedAt = _atoi64(stamp.c_str());
    if (!cached || NowUnix() - fetchedAt >= kOverridesTtlSeconds) {
        const net::Response r = net::GetString(core::kOverridesUrl);
        if (r.ok) {
            body = r.body;
            WriteFileAtomic(OverridesCachePath(), body);
            WriteFileAtomic(OverridesStampPath(), std::to_string(NowUnix()));
        } else {
            XBV_LOG_WARN("package-overrides fetch failed: %s", r.error.c_str());
        }
    }
    if (body.empty()) return;
    auto ov = std::make_shared<core::Overrides>();
    std::string err;
    if (!core::ParseOverrides(body, *ov, err)) {
        XBV_LOG_WARN("package-overrides parse failed: %s", err.c_str());
        return;
    }
    Publish([&](StoreSnapshot& s) {
        s.overrides = ov;
        RebuildMatches(s);
    });
}

void Store::CheckSelfUpdate() {
    m_control.Post([this] { DoCheckSelfUpdate(); });
}

void Store::DoCheckSelfUpdate() {
    const core::PackageIdentity self = pkg::CurrentIdentity();
    if (self.name.empty()) return;  // no package identity (preview host)
    Publish([&](StoreSnapshot& s) {
        s.self.state = SelfUpdate::State::Checking;
        s.self.current = self.version.ToString();
    });

    const std::string api = std::string("https://api.github.com/repos/") + kSelfRepo + "/releases/latest";
    const net::Response r = net::GetString(api, {{"Accept", "application/vnd.github+json"}});
    if (r.status == 404) {  // no release published yet
        Publish([](StoreSnapshot& s) {
            s.self.state = SelfUpdate::State::UpToDate;
            s.self.message = "No releases published yet";
        });
        return;
    }
    if (!r.ok) {
        Publish([&](StoreSnapshot& s) {
            s.self.state = SelfUpdate::State::Failed;
            s.self.message = r.error;
        });
        return;
    }
    const core::SelfUpdateRelease parsed = core::ParseSelfUpdateRelease(r.body, self.version);
    if (!parsed.ok) {
        Publish([&](StoreSnapshot& s) {
            s.self.state = SelfUpdate::State::Failed;
            s.self.message = parsed.error;
        });
        return;
    }
    Publish([&](StoreSnapshot& s) {
        s.self.releaseUrl = parsed.releaseUrl;
        s.self.latest = parsed.latestVersion;
        s.self.state = parsed.updateAvailable ? SelfUpdate::State::Available : SelfUpdate::State::UpToDate;
        s.self.message.clear();
    });
    XBV_LOG_INFO("self-update: running %s, latest %s (tag %s)", self.version.ToString().c_str(),
                 parsed.latestVersion.c_str(), parsed.tagName.c_str());
}

void Store::InstallSelfUpdate() {
    const auto snap = Snapshot();
    if (snap->self.state != SelfUpdate::State::Available) return;
    const std::string url = std::string("https://github.com/") + kSelfRepo + "/releases/latest";
    const int id = AddJob({}, "XB Homebrew Vault " + snap->self.latest, {}, /*selfUpdate=*/true);
    m_jobs.Post([this, id, url] { DoInstall(id, {}, url, {}); });
}

void Store::ScanLocalPackages() {
    Publish([](StoreSnapshot& s) { s.scanningLocal = true; });
    m_control.Post([this] {
        auto found = files::FindPackageFiles();
        Publish([&](StoreSnapshot& s) {
            s.localPackages = std::move(found);
            s.scanningLocal = false;
            s.scannedLocal = true;
        });
    });
}

void Store::Uninstall(const std::string& fullName) {
    if (fullName.empty()) return;
    if (Snapshot()->IsUninstalling(fullName)) return;
    Publish([&](StoreSnapshot& s) { s.uninstallingPackages.insert(fullName); });
    m_control.Post([this, fullName] {
        const pkg::Result r = pkg::Uninstall(fullName);
        DoListInstalled();
        Publish([&](StoreSnapshot& s) { s.uninstallingPackages.erase(fullName); });
        Toast(r.ok ? "Uninstalled" : "Uninstall failed: " + r.error);
    });
}

void Store::Launch(const std::string& familyName) {
    m_control.Post([this, familyName] {
        const pkg::Result r = pkg::Launch(familyName);
        if (!r.ok) Toast("Launch failed: " + r.error);
    });
}

void Store::ClearStagingCache() {
    // On the jobs worker so it can never delete files of an install in progress.
    m_jobs.Post([this] {
        paths::RemoveTree(StagingRoot());
        Publish([](StoreSnapshot& s) { s.stagingFreeBytes = paths::FreeBytes(paths::TempState()); });
        Toast("Staging cache cleared");
    });
}

}  // namespace xbv::svc

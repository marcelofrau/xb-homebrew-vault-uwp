#include "pch.h"
#include "Services/Store.h"
#include "Core/AssetClassifier.h"
#include "Platform/Http.h"
#include "Platform/Log.h"
#include "Platform/PackageService.h"
#include "Platform/Paths.h"
#include "Platform/Zip.h"
#include "Services/Resolver.h"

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

}  // namespace

// ---------------------------------------------------------------- snapshot helpers

core::InstallState StoreSnapshot::StateOf(size_t itemIndex) const {
    if (itemIndex >= catalog.items.size()) return core::InstallState::NotInstalled;
    return core::StateFor(catalog.items[itemIndex], InstalledFor(itemIndex));
}

const core::InstalledPackage* StoreSnapshot::InstalledFor(size_t itemIndex) const {
    if (itemIndex >= itemToInstalled.size()) return nullptr;
    const int idx = itemToInstalled[itemIndex];
    return idx >= 0 ? &installed[static_cast<size_t>(idx)] : nullptr;
}

bool StoreSnapshot::HasActiveJobFor(const std::string& itemId) const {
    return std::any_of(jobs.begin(), jobs.end(), [&](const Job& j) {
        return j.itemId == itemId && j.stage != JobStage::Done && j.stage != JobStage::Failed;
    });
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
    m_control.Start("control");
    m_jobs.Start("jobs");
    m_control.Post([this] {
        DoLoadCatalog(false);
        DoListInstalled();
    });
}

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
        if (auto m = core::MatchCatalogItem(s.installed[i], s.catalog)) {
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
    for (const auto& it : snap->catalog.items)
        if (it.id == itemId) title = it.title;

    const int id = m_nextJobId++;
    Publish([&](StoreSnapshot& s) { s.jobs.push_back(Job{id, itemId, title}); });
    m_jobs.Post([this, id, itemId] { DoInstall(id, itemId, {}, {}); });
}

void Store::InstallFromUrl(const std::string& url) {
    const int id = m_nextJobId++;
    Publish([&](StoreSnapshot& s) { s.jobs.push_back(Job{id, {}, FileNameFromUrl(url)}); });
    m_jobs.Post([this, id, url] { DoInstall(id, {}, url, {}); });
}

void Store::InstallFromFile(const std::wstring& localPath) {
    const int id = m_nextJobId++;
    Publish([&](StoreSnapshot& s) { s.jobs.push_back(Job{id, {}, paths::ToUtf8(localPath)}); });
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

void Store::DoInstall(int jobId, std::string itemId, std::string url, std::wstring localFile) {
    const std::wstring staging = StagingRoot() + L"\\" + std::to_wstring(jobId);
    auto fail = [&](const std::string& why) {
        XBV_LOG_WARN("job %d failed: %s", jobId, why.c_str());
        UpdateJob(jobId, [&](Job& j) {
            j.stage = JobStage::Failed;
            j.message = why;
        });
        paths::RemoveTree(staging);
    };

    // 0) Space guard before touching the disk (0x80070070 aborts mid-install otherwise).
    const uint64_t freeBytes = paths::FreeBytes(paths::TempState());
    if (freeBytes && freeBytes < kMinFreeBytes) return fail(pkg::HintFor(static_cast<int32_t>(0x80070070)));

    // 1) Resolve.
    std::vector<core::ReleaseAsset> toFetch;
    std::vector<std::wstring> localFiles;
    if (!localFile.empty()) {
        localFiles.push_back(localFile);
    } else {
        UpdateJob(jobId, [](Job& j) { j.stage = JobStage::Resolving; });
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

    // 2) Download into TempState\staging\<job>\.
    paths::EnsureDirectory(staging);
    for (const auto& asset : toFetch) {
        UpdateJob(jobId, [&](Job& j) {
            j.stage = JobStage::Downloading;
            j.message = asset.name;
            j.progress = 0;
        });
        const std::wstring dest = staging + L"\\" + paths::ToWide(asset.name);
        const net::Response r = net::DownloadToFile(asset.url, dest, [&](uint64_t done, uint64_t total) {
            UpdateJob(jobId, [&](Job& j) {
                j.bytesDone = done;
                j.bytesTotal = total;
                j.progress = total ? static_cast<double>(done) / static_cast<double>(total) : 0.0;
            }, /*throttle=*/true);
            return true;  // TODO(M1): cancel from the Downloads blade
        });
        if (!r.ok) return fail("download failed: " + r.error);
        localFiles.push_back(dest);
    }

    // 3) Unzip release archives; keep only installable files.
    std::vector<std::wstring> packages;
    for (const auto& f : localFiles) {
        const std::string name = paths::ToUtf8(f.substr(f.find_last_of(L"\\/") + 1));
        if (core::KindFromFileName(name) == core::PackageKind::Zip) {
            UpdateJob(jobId, [](Job& j) {
                j.stage = JobStage::Extracting;
                j.progress = 0;
            });
            const std::wstring outDir = staging + L"\\unzipped";
            zip::Extracted ex = zip::ExtractPackages(f, outDir);
            if (!ex.ok) return fail(ex.error);
            for (auto& p : ex.files) packages.push_back(std::move(p));
        } else {
            packages.push_back(f);
        }
    }

    // 4) Split main package vs dependencies with the same scorer as the desktop app.
    std::vector<core::ReleaseAsset> asAssets;
    for (const auto& p : packages) asAssets.push_back({paths::ToUtf8(p.substr(p.find_last_of(L"\\/") + 1)), paths::ToUtf8(p), 0});
    const auto main = core::SelectBestAsset(asAssets);
    if (!main) return fail("no installable package found");
    std::vector<std::wstring> deps;
    for (const auto& d : core::SelectDependencies(asAssets))
        if (d.url != main->url) deps.push_back(paths::ToWide(d.url));

    // TODO(M1): if the main package is *this* app, ForceApplicationShutdown kills us
    // mid-install. Detect our own family name and use a deferred self-update path.

    // 5) Install.
    UpdateJob(jobId, [&](Job& j) {
        j.stage = JobStage::Installing;
        j.progress = 0;
        j.message = main->name;
    });
    const pkg::Result r = pkg::Install(paths::ToWide(main->url), deps, [&](double p) {
        UpdateJob(jobId, [&](Job& j) { j.progress = p; }, /*throttle=*/true);
    });
    paths::RemoveTree(staging);  // always free TempState, success or not
    if (!r.ok) return fail(r.error.empty() ? log::Format("install failed 0x%08X", static_cast<unsigned>(r.hr)) : r.error);

    UpdateJob(jobId, [](Job& j) {
        j.stage = JobStage::Done;
        j.progress = 1.0;
        j.message = "Installed";
    });
    DoListInstalled();
    Toast("Installed");
}

void Store::Uninstall(const std::string& fullName) {
    m_control.Post([this, fullName] {
        const pkg::Result r = pkg::Uninstall(fullName);
        Toast(r.ok ? "Uninstalled" : "Uninstall failed: " + r.error);
        DoListInstalled();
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

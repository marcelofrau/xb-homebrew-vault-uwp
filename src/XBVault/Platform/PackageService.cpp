#include "pch.h"
#include "Platform/PackageService.h"
#include "Core/PackageDiagnostics.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"
#include "Platform/Zip.h"

#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.System.h>

#include <future>

using namespace winrt;
using namespace winrt::Windows::ApplicationModel;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Foundation::Collections;
using namespace winrt::Windows::Management::Deployment;

namespace xbv::pkg {

namespace {

core::SignatureKind ToKind(PackageSignatureKind k) {
    switch (k) {
        case PackageSignatureKind::None: return core::SignatureKind::None;
        case PackageSignatureKind::Developer: return core::SignatureKind::Developer;
        case PackageSignatureKind::Enterprise: return core::SignatureKind::Enterprise;
        case PackageSignatureKind::Store: return core::SignatureKind::Store;
        case PackageSignatureKind::System: return core::SignatureKind::System;
    }
    return core::SignatureKind::Unknown;
}

Result FromException(const hresult_error& e) {
    Result r;
    r.hr = static_cast<int32_t>(e.code());
    r.error = paths::ToUtf8(e.message());
    const std::string hint = HintFor(r.hr);
    if (!hint.empty()) r.error = hint + " — " + r.error;
    return r;
}

}  // namespace

std::string HintFor(int32_t hr) { return core::DeploymentHint(hr); }

std::vector<core::InstalledPackage> ListInstalled(std::string& error) {
    std::vector<core::InstalledPackage> out;
    try {
        PackageManager pm;
        for (const Package& p : pm.FindPackagesForUser(L"")) {
            core::InstalledPackage ip;
            const PackageId id = p.Id();
            ip.name = paths::ToUtf8(id.Name());
            ip.familyName = paths::ToUtf8(id.FamilyName());
            ip.fullName = paths::ToUtf8(id.FullName());
            ip.publisher = paths::ToUtf8(id.Publisher());
            const PackageVersion v = id.Version();
            ip.version = {v.Major, v.Minor, v.Build, v.Revision};
            ip.isFramework = p.IsFramework();
            ip.isResource = p.IsResourcePackage();
            ip.isDevelopmentMode = p.IsDevelopmentMode();
            ip.signature = ToKind(p.SignatureKind());
            if (ip.IsHomebrew()) {
                try {
                    ip.displayName = paths::ToUtf8(p.DisplayName());
                } catch (const hresult_error&) {
                    // Some sideloaded packages lack a resolved DisplayName resource; keep the identity.
                }
            }
            out.push_back(std::move(ip));
        }
    } catch (const hresult_error& e) {
        error = paths::ToUtf8(e.message());
        XBV_LOG_ERROR("FindPackagesForUser failed 0x%08X", static_cast<unsigned>(e.code()));
    }
    return out;
}

namespace {

Result FromDeployment(const DeploymentResult& res) {
    Result r;
    r.hr = static_cast<int32_t>(res.ExtendedErrorCode());
    r.ok = r.hr >= 0;
    if (!r.ok) {
        r.error = paths::ToUtf8(res.ErrorText());
        const std::string hint = HintFor(r.hr);
        if (!hint.empty()) r.error = hint + " — " + r.error;
    }
    return r;
}

// Skips framework dependencies (e.g. Microsoft.VCLibs.140.00) that are already
// installed for this user at >= the bundled version. Re-registering a shared
// framework that XBVault itself depends on is what causes Windows to shut down
// and restart XBVault when installing another app (such as Helion).
std::vector<std::wstring> FilterNeededDependencies(PackageManager& pm, const std::vector<std::wstring>& depPaths) {
    if (depPaths.empty()) return {};
    using winrt::Windows::System::ProcessorArchitecture;
    struct InstalledFw {
        std::string name;
        std::string publisher;
        core::Version version;
    };
    std::vector<InstalledFw> installed;
    try {
        for (const Package& p : pm.FindPackagesForUser(L"")) {
            if (!p.IsFramework()) continue;
            const PackageId id = p.Id();
            const auto arch = id.Architecture();
            if (arch != ProcessorArchitecture::X64 && arch != ProcessorArchitecture::Neutral) continue;
            const PackageVersion v = id.Version();
            installed.push_back({paths::ToUtf8(id.Name()), paths::ToUtf8(id.Publisher()),
                                 {v.Major, v.Minor, v.Build, v.Revision}});
        }
    } catch (const hresult_error& e) {
        XBV_LOG_WARN("framework query failed (0x%08X); keeping all %zu deps", static_cast<unsigned>(e.code()),
                     depPaths.size());
        return depPaths;
    }

    std::vector<std::wstring> needed;
    for (const auto& depPath : depPaths) {
        const auto depId = ReadIdentity(depPath);
        if (!depId || depId->name.empty()) {
            needed.push_back(depPath);
            continue;
        }
        const bool satisfied = std::any_of(installed.begin(), installed.end(), [&](const InstalledFw& fw) {
            if (_stricmp(fw.name.c_str(), depId->name.c_str()) != 0) return false;
            if (!depId->publisher.empty() && !fw.publisher.empty() &&
                _stricmp(fw.publisher.c_str(), depId->publisher.c_str()) != 0)
                return false;
            return !(fw.version < depId->version);
        });
        if (satisfied) {
            XBV_LOG_INFO("skipping already-installed framework dependency %s v%s", depId->name.c_str(),
                         depId->version.ToString().c_str());
        } else {
            needed.push_back(depPath);
        }
    }
    return needed;
}

}  // namespace

Result Install(const std::wstring& mainPath, const std::vector<std::wstring>& depPaths,
               const std::function<void(double)>& progress01, InstallMode mode) {
    PackageManager pm;
    Uri mainUri(paths::ToFileUri(mainPath));
    auto onProgress = [progress01](auto const&, DeploymentProgress const& p) {
        if (progress01) progress01(static_cast<double>(p.percentage) / 100.0);
    };

    const std::vector<std::wstring> filteredDeps = FilterNeededDependencies(pm, depPaths);

    auto runAdd = [&](const std::vector<std::wstring>& depsToUse) -> Result {
        // Prefer AddPackageByUriAsync + AddPackageOptions so ForceAppShutdown stays false:
        // ForceApplicationShutdown kills EVERY app sharing a framework dependency (including
        // XBVault itself when another app ships VCLibs). ForceTargetAppShutdown only closes
        // the target app being installed or updated.
        try {
            AddPackageOptions options;
            for (const auto& d : depsToUse) options.DependencyPackageUris().Append(Uri(paths::ToFileUri(d)));
            if (mode == InstallMode::DeferIfInUse) {
                options.DeferRegistrationWhenPackagesAreInUse(true);
                options.ForceAppShutdown(false);
                options.ForceTargetAppShutdown(false);
            } else {
                options.DeferRegistrationWhenPackagesAreInUse(false);
                options.ForceAppShutdown(false);
                options.ForceTargetAppShutdown(true);
            }
            XBV_LOG_INFO("AddPackageByUriAsync (%s) %s (+%zu deps)",
                         mode == InstallMode::DeferIfInUse ? "deferred" : "target-only",
                         paths::ToUtf8(mainPath).c_str(), depsToUse.size());
            auto op = pm.AddPackageByUriAsync(mainUri, options);
            op.Progress(onProgress);
            const DeploymentResult res = op.get();
            Result r = FromDeployment(res);
            if (r.ok && mode == InstallMode::DeferIfInUse) {
                try {
                    r.deferred = !res.IsRegistered();
                } catch (const hresult_error&) {
                    r.deferred = true;  // IsRegistered missing: assume it waits for us to close
                }
            }
            XBV_LOG_INFO("AddPackageByUriAsync -> 0x%08X deferred=%d %s", static_cast<unsigned>(r.hr),
                         r.deferred ? 1 : 0, r.error.c_str());
            return r;
        } catch (const hresult_error& e) {
            // E_NOINTERFACE / class not registered on older OS builds: fall back below.
            XBV_LOG_WARN("AddPackageByUriAsync unavailable (0x%08X), falling back to AddPackageAsync",
                         static_cast<unsigned>(e.code()));
        }

        try {
            IVector<Uri> deps = single_threaded_vector<Uri>();
            for (const auto& d : depsToUse) deps.Append(Uri(paths::ToFileUri(d)));
            // Use DeploymentOptions::None when dependencies are included so we never
            // force-close XBVault via a shared framework dependency.
            const DeploymentOptions opts =
                depsToUse.empty() && mode != InstallMode::DeferIfInUse ? DeploymentOptions::ForceApplicationShutdown
                                                                       : DeploymentOptions::None;
            XBV_LOG_INFO("AddPackageAsync %s (+%zu deps)", paths::ToUtf8(mainPath).c_str(), depsToUse.size());
            auto op = pm.AddPackageAsync(mainUri, deps, opts);
            op.Progress(onProgress);
            Result r = FromDeployment(op.get());
            XBV_LOG_INFO("AddPackageAsync -> 0x%08X %s", static_cast<unsigned>(r.hr), r.error.c_str());
            return r;
        } catch (const hresult_error& e) {
            XBV_LOG_ERROR("AddPackageAsync threw 0x%08X", static_cast<unsigned>(e.code()));
            return FromException(e);
        }
    };

    Result r = runAdd(filteredDeps);
    // Safety net: if a skipped dependency was actually needed (e.g. different variant/version),
    // retry once with the full dependency list (still with ForceAppShutdown=false).
    if (!r.ok && static_cast<uint32_t>(r.hr) == 0x80073CF3 && filteredDeps.size() < depPaths.size()) {
        XBV_LOG_WARN("dependency resolution failed (0x80073CF3); retrying with all %zu deps", depPaths.size());
        r = runAdd(depPaths);
    }
    return r;
}

core::PackageIdentity CurrentIdentity() {
    core::PackageIdentity id;
    try {
        const PackageId pid = Package::Current().Id();
        id.name = paths::ToUtf8(pid.Name());
        id.publisher = paths::ToUtf8(pid.Publisher());
        const PackageVersion v = pid.Version();
        id.version = {v.Major, v.Minor, v.Build, v.Revision};
    } catch (const hresult_error&) {
        // No package identity (desktop preview host).
    }
    return id;
}

std::string CurrentFamilyName() {
    try {
        return paths::ToUtf8(Package::Current().Id().FamilyName());
    } catch (const hresult_error&) {
        return {};
    }
}

std::optional<core::PackageIdentity> ReadIdentity(const std::wstring& packagePath) {
    std::string xml;
    if (zip::ReadEntry(packagePath, "AppxManifest.xml", xml)) return core::ParseManifestIdentity(xml, false);
    if (zip::ReadEntry(packagePath, "AppxMetadata/AppxBundleManifest.xml", xml)) return core::ParseManifestIdentity(xml, true);
    return std::nullopt;
}

void RestartApp() {
    using namespace winrt::Windows::ApplicationModel::Core;
    try {
        auto op = CoreApplication::RequestRestartAsync(L"");
        op.Completed([](auto const& o, auto const&) {
            AppRestartFailureReason reason = AppRestartFailureReason::Other;
            try {
                reason = o.GetResults();
            } catch (...) {
            }
            if (reason != AppRestartFailureReason::RestartPending) {
                XBV_LOG_WARN("RequestRestartAsync refused (%d); exiting", static_cast<int>(reason));
                CoreApplication::Exit();
            }
        });
    } catch (const hresult_error& e) {
        XBV_LOG_WARN("RequestRestartAsync threw 0x%08X; exiting", static_cast<unsigned>(e.code()));
        CoreApplication::Exit();
    }
}

Result Uninstall(const std::string& fullName) {
    const std::wstring targetW = paths::ToWide(fullName);
    try {
        PackageManager pm;
        XBV_LOG_INFO("RemovePackageAsync starting for '%s'", fullName.c_str());
        DeploymentResult res = pm.RemovePackageAsync(targetW).get();
        Result r;
        r.hr = static_cast<int32_t>(res.ExtendedErrorCode());
        r.ok = r.hr >= 0;
        const std::string rawErr = paths::ToUtf8(res.ErrorText());
        if (!r.ok) {
            r.error = core::FormatUninstallFailure(r.hr, rawErr, false);
            XBV_LOG_ERROR("RemovePackageAsync '%s' failed hr=0x%08X raw='%s'", fullName.c_str(),
                          static_cast<unsigned>(r.hr), rawErr.c_str());
            return r;
        }
        // Verify the package is actually gone for the active user (Device Portal installs can
        // stay registered or fail silently under split DefaultAccount / UserMgr2 ownership).
        bool stillPresent = false;
        try {
            for (const Package& p : pm.FindPackagesForUser(L"")) {
                if (_wcsicmp(p.Id().FullName().c_str(), targetW.c_str()) == 0) {
                    stillPresent = true;
                    break;
                }
            }
        } catch (const hresult_error& e) {
            XBV_LOG_WARN("post-uninstall verify query failed 0x%08X", static_cast<unsigned>(e.code()));
        }
        if (stillPresent) {
            r.ok = false;
            r.error = core::FormatUninstallFailure(r.hr, rawErr, true);
            XBV_LOG_WARN("RemovePackageAsync '%s' returned S_OK but package is STILL registered (Device Portal copy?)",
                         fullName.c_str());
        } else {
            XBV_LOG_INFO("RemovePackageAsync '%s' succeeded (verified removed for active user)", fullName.c_str());
        }
        return r;
    } catch (const hresult_error& e) {
        Result r;
        r.hr = static_cast<int32_t>(e.code());
        const std::string rawErr = paths::ToUtf8(e.message());
        r.error = core::FormatUninstallFailure(r.hr, rawErr, false);
        XBV_LOG_ERROR("RemovePackageAsync '%s' threw 0x%08X raw='%s'", fullName.c_str(), static_cast<unsigned>(r.hr),
                      rawErr.c_str());
        return r;
    }
}

Result Launch(const std::string& familyName) {
    using namespace winrt::Windows::ApplicationModel::Core;
    using namespace winrt::Windows::System;
    using namespace winrt::Windows::UI::Core;
    const std::wstring targetW = paths::ToWide(familyName);
    const char* step = "FindPackagesForUser";
    try {
        PackageManager pm;
        // Use the 1-arg FindPackagesForUser(L"") proven on Xbox and match FamilyName directly,
        // avoiding any stricter check on the 2-arg overload.
        Package target{nullptr};
        for (const Package& p : pm.FindPackagesForUser(L"")) {
            try {
                if (_wcsicmp(p.Id().FamilyName().c_str(), targetW.c_str()) == 0) {
                    target = p;
                    break;
                }
            } catch (const hresult_error&) {
            }
        }
        if (!target) {
            XBV_LOG_WARN("Launch(%s): package not found", familyName.c_str());
            Result r;
            r.error = "package not found: " + familyName;
            return r;
        }

        step = "GetAppListEntriesAsync";
        auto entries = target.GetAppListEntriesAsync().get();
        XBV_LOG_INFO("Launch(%s): GetAppListEntriesAsync -> %u entries", familyName.c_str(), entries.Size());
        if (entries.Size() == 0) {
            Result r;
            r.error = "package has no launchable app entry";
            return r;
        }
        AppListEntry entry = entries.GetAt(0);

        // Probe active signed-in Xbox user (gamepad user first, then User::FindAllAsync) so we can
        // try LaunchForUserAsync(user) before falling back to LaunchAsync(). On Xbox Dev Mode,
        // launching a Game without an active signed-in user context triggers 0x8004090a.
        User activeUser{nullptr};
        try {
            auto pads = winrt::Windows::Gaming::Input::Gamepad::Gamepads();
            for (const auto& pad : pads) {
                if (User u = pad.User()) {
                    activeUser = u;
                    XBV_LOG_INFO("Launch(%s): gamepad user auth=%d type=%d", familyName.c_str(),
                                 static_cast<int>(u.AuthenticationStatus()), static_cast<int>(u.Type()));
                    break;
                }
            }
        } catch (const hresult_error& e) {
            XBV_LOG_WARN("Launch(%s): Gamepad::User query 0x%08X", familyName.c_str(),
                         static_cast<unsigned>(e.code()));
        }
        if (!activeUser) {
            try {
                auto users = User::FindAllAsync().get();
                XBV_LOG_INFO("Launch(%s): User::FindAllAsync -> %u user(s)", familyName.c_str(), users.Size());
                for (const User& u : users) {
                    XBV_LOG_INFO("  user auth=%d type=%d", static_cast<int>(u.AuthenticationStatus()),
                                 static_cast<int>(u.Type()));
                    if (!activeUser || u.AuthenticationStatus() == UserAuthenticationStatus::LocallyAuthenticated)
                        activeUser = u;
                }
            } catch (const hresult_error& e) {
                XBV_LOG_WARN("Launch(%s): User::FindAllAsync failed 0x%08X", familyName.c_str(),
                             static_cast<unsigned>(e.code()));
            }
        }

        // Dispatch activation on the CoreWindow UI thread (non-blocking there, awaited here).
        step = "LaunchAsync";
        CoreDispatcher dispatcher{nullptr};
        try {
            dispatcher = CoreApplication::MainView().CoreWindow().Dispatcher();
        } catch (const hresult_error&) {
        }

        auto runOnUi = [&](std::function<IAsyncOperation<bool>()> startOp, const char* tag) -> Result {
            if (dispatcher && !dispatcher.HasThreadAccess()) {
                auto done = std::make_shared<std::promise<Result>>();
                auto fut = done->get_future();
                dispatcher.RunAsync(CoreDispatcherPriority::Normal, [startOp = std::move(startOp), done, familyName, tag]() {
                    try {
                        auto op = startOp();
                        op.Completed([done, familyName, tag](auto const& o, auto const&) {
                            Result r;
                            try {
                                const bool launched = o.GetResults();
                                r.ok = launched;
                                if (!launched) r.error = std::string(tag) + " returned false";
                                XBV_LOG_INFO("Launch(%s): %s (UI thread) -> %s", familyName.c_str(), tag,
                                             launched ? "true" : "false");
                            } catch (const hresult_error& e) {
                                r = FromException(e);
                                XBV_LOG_ERROR("Launch(%s): %s (UI thread) threw 0x%08X (%s)", familyName.c_str(), tag,
                                              static_cast<unsigned>(e.code()), r.error.c_str());
                            }
                            done->set_value(std::move(r));
                        });
                    } catch (const hresult_error& e) {
                        Result r = FromException(e);
                        XBV_LOG_ERROR("Launch(%s): %s start threw 0x%08X (%s)", familyName.c_str(), tag,
                                      static_cast<unsigned>(e.code()), r.error.c_str());
                        done->set_value(std::move(r));
                    }
                });
                return fut.get();
            }
            try {
                const bool launched = startOp().get();
                XBV_LOG_INFO("Launch(%s): %s -> %s", familyName.c_str(), tag, launched ? "true" : "false");
                Result r;
                r.ok = launched;
                if (!launched) r.error = std::string(tag) + " returned false";
                return r;
            } catch (const hresult_error& e) {
                Result r = FromException(e);
                XBV_LOG_ERROR("Launch(%s): %s threw 0x%08X (%s)", familyName.c_str(), tag,
                              static_cast<unsigned>(e.code()), r.error.c_str());
                return r;
            }
        };

        if (activeUser) {
            Result ur = runOnUi([&] { return entry.LaunchForUserAsync(activeUser); }, "LaunchForUserAsync");
            if (ur.ok) return ur;
        }
        Result lr = runOnUi([&] { return entry.LaunchAsync(); }, "LaunchAsync");
        if (!lr.ok && lr.hr == 0 && lr.error.find("returned false") != std::string::npos) {
            lr.error = "Xbox could not launch this app from inside Vault — try launching it once from Dev Home";
        }
        return lr;
    } catch (const hresult_error& e) {
        Result r = FromException(e);
        XBV_LOG_ERROR("Launch(%s) failed at %s: 0x%08X (%s)", familyName.c_str(), step,
                      static_cast<unsigned>(e.code()), r.error.c_str());
        return r;
    }
}

void OpenUri(const std::string& url) {
    try {
        winrt::Windows::System::Launcher::LaunchUriAsync(Uri(paths::ToWide(url)));
    } catch (const hresult_error& e) {
        XBV_LOG_WARN("LaunchUriAsync %s failed 0x%08X", url.c_str(), static_cast<unsigned>(e.code()));
    }
}

}  // namespace xbv::pkg

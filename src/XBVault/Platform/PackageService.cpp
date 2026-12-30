#include "pch.h"
#include "Platform/PackageService.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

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

std::string HintFor(int32_t hr) {
    switch (static_cast<uint32_t>(hr)) {
        case 0x80070070: return "Not enough space on the console (ERROR_DISK_FULL)";
        case 0x80073CF0: return "Package could not be opened (corrupt download or http:// URI)";
        case 0x80073CF3: return "A dependency is missing or the wrong version (VCLibs / UI.Xaml / .NET)";
        case 0x80073CFB: return "This exact version is already installed with different contents";
        case 0x80073D02: return "The app is running; close it and try again";
        case 0x800B0109:
        case 0x800B010A: return "Package signature is not trusted";
        case 0x80070005: return "Access denied (is the packageManagement capability present?)";
        default: return {};
    }
}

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
            try {
                ip.displayName = paths::ToUtf8(p.DisplayName());
                ip.installedPath = std::wstring(p.InstalledLocation().Path());
            } catch (const hresult_error&) {
                // Some system packages throw on DisplayName/InstalledLocation; keep the identity.
            }
            out.push_back(std::move(ip));
        }
    } catch (const hresult_error& e) {
        error = paths::ToUtf8(e.message());
        XBV_LOG_ERROR("FindPackagesForUser failed 0x%08X", static_cast<unsigned>(e.code()));
    }
    return out;
}

Result Install(const std::wstring& mainPath, const std::vector<std::wstring>& depPaths,
               const std::function<void(double)>& progress01) {
    try {
        PackageManager pm;
        Uri mainUri(paths::ToFileUri(mainPath));
        IVector<Uri> deps = single_threaded_vector<Uri>();
        for (const auto& d : depPaths) deps.Append(Uri(paths::ToFileUri(d)));

        XBV_LOG_INFO("AddPackageAsync %s (+%zu deps)", paths::ToUtf8(mainPath).c_str(), depPaths.size());
        auto op = pm.AddPackageAsync(mainUri, deps, DeploymentOptions::ForceApplicationShutdown);
        if (progress01) {
            op.Progress([progress01](auto const&, DeploymentProgress const& p) {
                progress01(static_cast<double>(p.percentage) / 100.0);
            });
        }
        DeploymentResult res = op.get();
        Result r;
        r.hr = static_cast<int32_t>(res.ExtendedErrorCode());
        r.ok = r.hr >= 0;
        if (!r.ok) {
            r.error = paths::ToUtf8(res.ErrorText());
            const std::string hint = HintFor(r.hr);
            if (!hint.empty()) r.error = hint + " — " + r.error;
        }
        XBV_LOG_INFO("AddPackageAsync -> 0x%08X %s", static_cast<unsigned>(r.hr), r.error.c_str());
        return r;
    } catch (const hresult_error& e) {
        XBV_LOG_ERROR("AddPackageAsync threw 0x%08X", static_cast<unsigned>(e.code()));
        return FromException(e);
    }
}

Result Uninstall(const std::string& fullName) {
    try {
        PackageManager pm;
        DeploymentResult res = pm.RemovePackageAsync(paths::ToWide(fullName)).get();
        Result r;
        r.hr = static_cast<int32_t>(res.ExtendedErrorCode());
        r.ok = r.hr >= 0;
        if (!r.ok) r.error = paths::ToUtf8(res.ErrorText());
        XBV_LOG_INFO("RemovePackageAsync %s -> 0x%08X", fullName.c_str(), static_cast<unsigned>(r.hr));
        return r;
    } catch (const hresult_error& e) {
        return FromException(e);
    }
}

Result Launch(const std::string& familyName) {
    try {
        PackageManager pm;
        for (const Package& p : pm.FindPackagesForUser(L"", paths::ToWide(familyName))) {
            auto entries = p.GetAppListEntriesAsync().get();
            if (entries.Size() == 0) continue;
            const bool launched = entries.GetAt(0).LaunchAsync().get();
            Result r;
            r.ok = launched;
            if (!launched) r.error = "LaunchAsync returned false";
            return r;
        }
        Result r;
        r.error = "package not found: " + familyName;
        return r;
    } catch (const hresult_error& e) {
        return FromException(e);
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

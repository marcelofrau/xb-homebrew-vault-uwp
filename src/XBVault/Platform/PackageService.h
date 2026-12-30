// Native package management via Windows.Management.Deployment.PackageManager.
//
// Needs <rescap:Capability Name="packageManagement"/>. Every call below was
// measured on a retail Series X by xbox-uwp-lab
// (docs/native-package-management.md:58-72 in that repo). Blocking: worker threads only.
#pragma once

#include "Core/Installed.h"
#include "Core/PackageIdentity.h"

#include <optional>

#include <functional>
#include <string>
#include <vector>

namespace xbv::pkg {

struct Result {
    bool ok = false;
    int32_t hr = 0;         // HRESULT / ExtendedErrorCode
    std::string error;      // ErrorText or a hint (see HintFor)
    bool deferred = false;  // staged, registration waits until the app closes (self-update)
};

enum class InstallMode {
    // DeploymentOptions::ForceApplicationShutdown: close the target app if it runs.
    ForceShutdown,
    // Self-update: AddPackageByUriAsync with AddPackageOptions::DeferRegistrationWhenPackagesAreInUse
    // (Windows 10 2004+), so installing a newer XB Homebrew Vault doesn't kill us
    // mid-install; the new version registers when the app exits. Falls back to
    // ForceShutdown if the API isn't available. UNVERIFIED on Xbox (roadmap M1).
    DeferIfInUse,
};

// FindPackagesForUser(L"") (FindPackages() is admin-only: 0x80070005).
std::vector<core::InstalledPackage> ListInstalled(std::string& error);

// mainPath/deps are local paths under TempState; they are turned into file:/// URIs
// (AddPackageAsync rejects http:// with 0x80073CF0). Uses ForceApplicationShutdown.
Result Install(const std::wstring& mainPath, const std::vector<std::wstring>& depPaths,
               const std::function<void(double)>& progress01, InstallMode mode = InstallMode::ForceShutdown);

// Identity of this app (Package::Current()).
core::PackageIdentity CurrentIdentity();
std::string CurrentFamilyName();

// Reads the identity from a .msix/.appx (AppxManifest.xml) or bundle
// (AppxMetadata/AppxBundleManifest.xml) without installing it.
std::optional<core::PackageIdentity> ReadIdentity(const std::wstring& packagePath);

// Asks the OS to restart this app (CoreApplication::RequestRestartAsync). If the
// request is refused, exits so the deferred update can register; the user then
// relaunches from the tile. UI thread, non-blocking.
void RestartApp();

Result Uninstall(const std::string& fullName);

// Package.GetAppListEntriesAsync() -> first entry -> LaunchAsync().
Result Launch(const std::string& familyName);

// Opens a web page in the system browser (Edge on Xbox). Call on the UI thread;
// it does not block (fire and forget).
void OpenUri(const std::string& url);

// Human hint for well-known deployment errors (shown in the UI).
std::string HintFor(int32_t hr);

}  // namespace xbv::pkg

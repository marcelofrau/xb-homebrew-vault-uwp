// Native package management via Windows.Management.Deployment.PackageManager.
//
// Needs <rescap:Capability Name="packageManagement"/>. Every call below was
// measured on a retail Series X by xbox-uwp-lab
// (docs/native-package-management.md:58-72 in that repo). Blocking: worker threads only.
#pragma once

#include "Core/Installed.h"

#include <functional>
#include <string>
#include <vector>

namespace xbv::pkg {

struct Result {
    bool ok = false;
    int32_t hr = 0;     // HRESULT / ExtendedErrorCode
    std::string error;  // ErrorText or a hint (see HintFor)
};

// FindPackagesForUser(L"") (FindPackages() is admin-only: 0x80070005).
std::vector<core::InstalledPackage> ListInstalled(std::string& error);

// mainPath/deps are local paths under TempState; they are turned into file:/// URIs
// (AddPackageAsync rejects http:// with 0x80073CF0). Uses ForceApplicationShutdown.
Result Install(const std::wstring& mainPath, const std::vector<std::wstring>& depPaths,
               const std::function<void(double)>& progress01);

Result Uninstall(const std::string& fullName);

// Package.GetAppListEntriesAsync() -> first entry -> LaunchAsync().
Result Launch(const std::string& familyName);

// Opens a web page in the system browser (Edge on Xbox). Call on the UI thread;
// it does not block (fire and forget).
void OpenUri(const std::string& url);

// Human hint for well-known deployment errors (shown in the UI).
std::string HintFor(int32_t hr);

}  // namespace xbv::pkg

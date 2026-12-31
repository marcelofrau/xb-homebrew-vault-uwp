// Pure, unit-testable diagnostics for Xbox Dev Mode AppX deployment errors and
// Device Portal vs in-app PackageManager install/uninstall conflicts.
#pragma once

#include "Core/Installed.h"
#include "Core/PackageIdentity.h"

#include <cstdint>
#include <string>
#include <vector>

namespace xbv::core {

enum class ConflictKind {
    None,
    SelfUpdateBlocked,   // incoming package has the same identity Name as XB Homebrew Vault itself
    Downgrade,           // same Name + Publisher, incoming version < installed version
    SameVersion,         // same Name + Publisher, incoming version == installed version
    Upgrade,             // same Name + Publisher, incoming version > installed version
    DifferentPublisher,  // same Name, different Publisher (installs side-by-side or conflicts)
};

struct InstallConflict {
    ConflictKind kind = ConflictKind::None;
    std::string existingFullName;
    std::string existingPublisher;
    Version existingVersion;
    std::string userMessage;
};

enum class DiagId {
    None,
    DiskFull,
    OpenFailed,
    NotRegistered,
    MissingDep,
    RegFailed,
    InstallFailed,
    RemoveFailed,
    AlreadyExists,
    PrereqFailed,
    InUse,
    Downgrade,
    ServiceUnavailable,
    UntrustedSig,
    AccessDenied,
    SignInRequired,
    SplitReg,
};

// Maps an Xbox Dev Mode / AppX HRESULT to a semantic diagnostic id (for localization).
DiagId DiagForHr(int32_t hr);

// Human-readable English hint for common Xbox Dev Mode / AppX deployment HRESULTs.
std::string DeploymentHint(int32_t hr);

// True when the HRESULT is commonly caused by an app previously installed via
// Xbox Device Portal (DefaultAccount + UserMgr2 split ownership).
bool IsPortalConflictHr(int32_t hr);

// Analyzes an incoming package against the app's own identity and currently installed packages.
InstallConflict AnalyzeInstallConflict(const PackageIdentity& incoming, const PackageIdentity& self,
                                       const std::vector<InstalledPackage>& installed);

// Formats a clear user-facing error for install failures (combining HRESULT hints,
// Device Portal conflict context, and raw deployment error text).
std::string FormatInstallFailure(int32_t hr, const std::string& rawError, const InstallConflict& conflict);

// Formats a clear user-facing error for uninstall failures (including the case where
// RemovePackageAsync returned S_OK for UserMgr2 but the package remains registered).
std::string FormatUninstallFailure(int32_t hr, const std::string& rawError, bool stillPresentAfterOk);

}  // namespace xbv::core

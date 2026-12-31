#include "pch.h"
#include "Core/PackageDiagnostics.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace xbv::core {

namespace {

bool EqualsNoCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
               return std::tolower(x) == std::tolower(y);
           });
}

std::string HexHr(int32_t hr) {
    char buf[16];
    snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(hr));
    return buf;
}

}  // namespace

DiagId DiagForHr(int32_t hr) {
    switch (static_cast<uint32_t>(hr)) {
        case 0x80070070: return DiagId::DiskFull;
        case 0x80073CF0: return DiagId::OpenFailed;
        case 0x80073CF1: return DiagId::NotRegistered;
        case 0x80073CF3: return DiagId::MissingDep;
        case 0x80073CF6: return DiagId::RegFailed;
        case 0x80073CF9: return DiagId::InstallFailed;
        case 0x80073CFA: return DiagId::RemoveFailed;
        case 0x80073CFB: return DiagId::AlreadyExists;
        case 0x80073CFD: return DiagId::PrereqFailed;
        case 0x80073D02: return DiagId::InUse;
        case 0x80073D06: return DiagId::Downgrade;
        case 0x80073D0A: return DiagId::ServiceUnavailable;
        case 0x800B0109:
        case 0x800B010A: return DiagId::UntrustedSig;
        case 0x80070005: return DiagId::AccessDenied;
        case 0x8004090A: return DiagId::SignInRequired;
        case 0x8D160120: return DiagId::SplitReg;
        default: return DiagId::None;
    }
}

std::string DeploymentHint(int32_t hr) {
    switch (DiagForHr(hr)) {
        case DiagId::DiskFull: return "Not enough space on the console (ERROR_DISK_FULL)";
        case DiagId::OpenFailed: return "Package could not be opened (corrupt download or invalid URI)";
        case DiagId::NotRegistered:
            return "Package is not registered for this Xbox user (likely installed via Device Portal or another account) — remove it in Xbox Device Portal";
        case DiagId::MissingDep: return "A dependency is missing or the wrong version (VCLibs / UI.Xaml / .NET)";
        case DiagId::RegFailed:
            return "Package registration failed — if this app was installed via Xbox Device Portal, uninstall it there first";
        case DiagId::InstallFailed:
            return "Deployment failed — if this app was installed via Xbox Device Portal, remove it there and try again";
        case DiagId::RemoveFailed:
            return "Xbox could not uninstall this app from inside Vault (likely installed via Device Portal) — remove it in Xbox Device Portal";
        case DiagId::AlreadyExists:
            return "This exact version is already installed with different contents or publisher (often via Device Portal) — uninstall it in Device Portal first";
        case DiagId::PrereqFailed: return "Package prerequisites not met (unsupported OS version or architecture)";
        case DiagId::InUse: return "The app is currently running — close it first and try again";
        case DiagId::Downgrade:
            return "A newer or conflicting version is already installed (often via Device Portal) — uninstall it in Xbox Device Portal first";
        case DiagId::ServiceUnavailable: return "Xbox deployment/firewall service is unavailable — reboot the console and try again";
        case DiagId::UntrustedSig: return "Package signature is not trusted on this console";
        case DiagId::AccessDenied:
            return "Access denied — apps installed via Xbox Device Portal or another account must be updated or uninstalled from Device Portal";
        case DiagId::SignInRequired: return "Sign in with an Xbox profile in Dev Home to launch apps (0x8004090a)";
        case DiagId::SplitReg:
            return "Split user registration mismatch (Device Portal vs Vault) — remove the app in Xbox Device Portal and reinstall";
        case DiagId::None: return {};
    }
    return {};
}

bool IsPortalConflictHr(int32_t hr) {
    switch (static_cast<uint32_t>(hr)) {
        case 0x80070005:
        case 0x80073CF1:
        case 0x80073CF6:
        case 0x80073CF9:
        case 0x80073CFA:
        case 0x80073CFB:
        case 0x80073D06:
        case 0x8D160120: return true;
        default: return false;
    }
}

InstallConflict AnalyzeInstallConflict(const PackageIdentity& incoming, const PackageIdentity& self,
                                       const std::vector<InstalledPackage>& installed) {
    InstallConflict out;
    if (incoming.name.empty()) return out;

    if (!self.name.empty() && EqualsNoCase(incoming.name, self.name)) {
        out.kind = ConflictKind::SelfUpdateBlocked;
        out.existingVersion = self.version;
        out.existingPublisher = self.publisher;
        out.userMessage =
            "Update XB Homebrew Vault via Xbox Device Portal (scan the release QR in Settings or About)";
        return out;
    }

    const InstalledPackage* samePub = nullptr;
    const InstalledPackage* diffPub = nullptr;
    for (const auto& pkg : installed) {
        if (!EqualsNoCase(pkg.name, incoming.name)) continue;
        if (!incoming.publisher.empty() && !pkg.publisher.empty() && !EqualsNoCase(pkg.publisher, incoming.publisher)) {
            if (!diffPub || diffPub->version < pkg.version) diffPub = &pkg;
        } else {
            if (!samePub || samePub->version < pkg.version) samePub = &pkg;
        }
    }

    if (samePub) {
        out.existingFullName = samePub->fullName;
        out.existingPublisher = samePub->publisher;
        out.existingVersion = samePub->version;
        if (incoming.version < samePub->version) {
            out.kind = ConflictKind::Downgrade;
            out.userMessage = "Cannot install v" + incoming.version.ToString() + " over newer installed v" +
                              samePub->version.ToString() +
                              " — uninstall the existing app first (use Xbox Device Portal if installed there)";
        } else if (incoming.version == samePub->version) {
            out.kind = ConflictKind::SameVersion;
            out.userMessage = "Version v" + incoming.version.ToString() +
                              " is already installed; if it was installed via Device Portal, uninstall it there first";
        } else {
            out.kind = ConflictKind::Upgrade;
            out.userMessage = "Upgrading v" + samePub->version.ToString() + " -> v" + incoming.version.ToString();
        }
        return out;
    }

    if (diffPub) {
        out.kind = ConflictKind::DifferentPublisher;
        out.existingFullName = diffPub->fullName;
        out.existingPublisher = diffPub->publisher;
        out.existingVersion = diffPub->version;
        out.userMessage = "Another copy (v" + diffPub->version.ToString() +
                          ") signed by a different publisher is installed (likely from Device Portal)";
    }
    return out;
}

std::string FormatInstallFailure(int32_t hr, const std::string& rawError, const InstallConflict& conflict) {
    const std::string hint = DeploymentHint(hr);
    std::string msg = !hint.empty() ? hint : (!rawError.empty() ? rawError : ("Install failed (" + HexHr(hr) + ")"));

    if ((conflict.kind == ConflictKind::SameVersion || conflict.kind == ConflictKind::Upgrade ||
         conflict.kind == ConflictKind::DifferentPublisher) &&
        IsPortalConflictHr(hr) && msg.find("Device Portal") == std::string::npos) {
        msg += " — this app was likely installed via Xbox Device Portal; remove it there and install again";
    }
    if (!hint.empty() && !rawError.empty() && rawError.find(hint) == std::string::npos && msg.size() < 260) {
        msg += " [" + HexHr(hr) + "]";
    }
    return msg;
}

std::string FormatUninstallFailure(int32_t hr, const std::string& rawError, bool stillPresentAfterOk) {
    if (stillPresentAfterOk) {
        return "App could not be removed from inside Vault — it was likely installed via Xbox Device Portal or another account. Uninstall it in Device Portal.";
    }
    const std::string hint = DeploymentHint(hr);
    if (!hint.empty()) return hint + " [" + HexHr(hr) + "]";
    if (!rawError.empty()) {
        return "Uninstall failed: " + rawError + " [" + HexHr(hr) +
               "] (if installed via Device Portal, remove it there)";
    }
    return "Uninstall failed [" + HexHr(hr) + "] — if this app was installed via Xbox Device Portal, remove it there";
}

}  // namespace xbv::core

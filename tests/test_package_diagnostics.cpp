#include "pch.h"
#include "TestRunner.h"
#include "Core/PackageDiagnostics.h"

using namespace xbv::core;

namespace {

InstalledPackage MakeInstalled(const std::string& name, const std::string& publisher, Version v) {
    InstalledPackage p;
    p.name = name;
    p.publisher = publisher;
    p.version = v;
    p.fullName = name + "_" + v.ToString() + "_x64__testpub";
    p.familyName = name + "_testpub";
    p.signature = SignatureKind::Developer;
    return p;
}

}  // namespace

TEST_CASE("PackageDiagnostics", "maps Xbox Dev Mode and Device Portal HRESULTs to clear hints") {
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80070070)), "space");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073CF0)), "opened");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073CF1)), "Device Portal");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073CF3)), "dependency");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073CF6)), "Device Portal");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073CF9)), "Device Portal");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073CFA)), "Device Portal");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073CFB)), "Device Portal");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073CFD)), "prerequisites");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073D02)), "running");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073D06)), "Device Portal");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80073D0A)), "service");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x800B0109)), "signature");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x800B010A)), "signature");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x80070005)), "Device Portal");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x8004090A)), "Sign in");
    CHECK_STR_CONTAINS(DeploymentHint(static_cast<int32_t>(0x8D160120)), "Device Portal");
    CHECK_EQ(DeploymentHint(0), std::string(""));

    CHECK_TRUE(IsPortalConflictHr(static_cast<int32_t>(0x80070005)));
    CHECK_TRUE(IsPortalConflictHr(static_cast<int32_t>(0x80073CFA)));
    CHECK_TRUE(IsPortalConflictHr(static_cast<int32_t>(0x80073CFB)));
    CHECK_TRUE(IsPortalConflictHr(static_cast<int32_t>(0x80073D06)));
    CHECK_TRUE(IsPortalConflictHr(static_cast<int32_t>(0x8D160120)));
    CHECK_FALSE(IsPortalConflictHr(static_cast<int32_t>(0x80070070)));
    CHECK_FALSE(IsPortalConflictHr(static_cast<int32_t>(0x80073D02)));
}

TEST_CASE("PackageDiagnostics", "detects self-update, downgrade, same-version, upgrade, and publisher conflicts") {
    const PackageIdentity self{"XBHomebrewVault.Uwp", "CN=XBHomebrewVault Dev", {0, 9, 3, 22}, "XB Homebrew Vault"};
    const std::vector<InstalledPackage> installed = {
        MakeInstalled("Ymir.SaturnEmulator.UWP", "CN=YmirDev", {0, 4, 4, 1440}),
        MakeInstalled("DOSBoxPure.UWP", "CN=OldSigner", {1, 0, 0, 263}),
    };

    // Empty incoming -> no conflict
    CHECK_EQ(AnalyzeInstallConflict({}, self, installed).kind, ConflictKind::None);

    // Self-update blocked
    const PackageIdentity selfNext{"XBHomebrewVault.Uwp", "CN=XBHomebrewVault Dev", {0, 9, 4, 25}, "XB Homebrew Vault"};
    const auto cSelf = AnalyzeInstallConflict(selfNext, self, installed);
    CHECK_EQ(cSelf.kind, ConflictKind::SelfUpdateBlocked);
    CHECK_STR_CONTAINS(cSelf.userMessage, "Device Portal");

    // Brand new app -> None
    const PackageIdentity fresh{"Flycast.Xbox", "CN=Flycast", {2, 7, 0, 0}, "Flycast"};
    CHECK_EQ(AnalyzeInstallConflict(fresh, self, installed).kind, ConflictKind::None);

    // Downgrade
    const PackageIdentity older{"Ymir.SaturnEmulator.UWP", "CN=YmirDev", {0, 4, 3, 100}, "Ymir"};
    const auto cDown = AnalyzeInstallConflict(older, self, installed);
    CHECK_EQ(cDown.kind, ConflictKind::Downgrade);
    CHECK_STR_CONTAINS(cDown.userMessage, "Device Portal");

    // Same version
    const PackageIdentity same{"Ymir.SaturnEmulator.UWP", "CN=YmirDev", {0, 4, 4, 1440}, "Ymir"};
    const auto cSame = AnalyzeInstallConflict(same, self, installed);
    CHECK_EQ(cSame.kind, ConflictKind::SameVersion);
    CHECK_STR_CONTAINS(cSame.userMessage, "already installed");

    // Upgrade
    const PackageIdentity newer{"Ymir.SaturnEmulator.UWP", "CN=YmirDev", {0, 5, 0, 0}, "Ymir"};
    const auto cUp = AnalyzeInstallConflict(newer, self, installed);
    CHECK_EQ(cUp.kind, ConflictKind::Upgrade);
    CHECK_STR_CONTAINS(cUp.userMessage, "Upgrading");

    // Different publisher (classic Device Portal vs Emulation Revival signing difference)
    const PackageIdentity diffPub{"DOSBoxPure.UWP", "CN=NewSigner", {1, 1, 0, 265}, "DOSBox Pure"};
    const auto cDiff = AnalyzeInstallConflict(diffPub, self, installed);
    CHECK_EQ(cDiff.kind, ConflictKind::DifferentPublisher);
    CHECK_STR_CONTAINS(cDiff.userMessage, "different publisher");
}

TEST_CASE("PackageDiagnostics", "formats install and uninstall failures clearly for users") {
    InstallConflict sameConflict;
    sameConflict.kind = ConflictKind::SameVersion;

    const std::string instPortal = FormatInstallFailure(static_cast<int32_t>(0x80073CFB), "already exists", sameConflict);
    CHECK_STR_CONTAINS(instPortal, "Device Portal");
    CHECK_STR_CONTAINS(instPortal, "0x80073CFB");

    const std::string instUnknown = FormatInstallFailure(static_cast<int32_t>(0x80004005), "E_FAIL", {});
    CHECK_STR_CONTAINS(instUnknown, "E_FAIL");

    const std::string instEmpty = FormatInstallFailure(static_cast<int32_t>(0x80004005), "", {});
    CHECK_STR_CONTAINS(instEmpty, "0x80004005");

    // Uninstall returned S_OK for UserMgr2, but package is still registered (Device Portal copy)
    const std::string uninstStuck = FormatUninstallFailure(0, "", true);
    CHECK_STR_CONTAINS(uninstStuck, "Device Portal");

    // Uninstall returned explicit error HRESULT
    const std::string uninstDenied = FormatUninstallFailure(static_cast<int32_t>(0x80070005), "Access is denied.", false);
    CHECK_STR_CONTAINS(uninstDenied, "Device Portal");
    CHECK_STR_CONTAINS(uninstDenied, "0x80070005");

    // Uninstall returned unknown error with raw text
    const std::string uninstRaw = FormatUninstallFailure(static_cast<int32_t>(0x80004005), "custom error", false);
    CHECK_STR_CONTAINS(uninstRaw, "custom error");
    CHECK_STR_CONTAINS(uninstRaw, "Device Portal");

    // Uninstall returned unknown error with empty text
    const std::string uninstBare = FormatUninstallFailure(static_cast<int32_t>(0x80004005), "", false);
    CHECK_STR_CONTAINS(uninstBare, "0x80004005");
}

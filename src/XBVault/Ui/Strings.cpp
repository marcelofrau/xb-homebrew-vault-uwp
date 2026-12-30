#include "pch.h"
#include "Ui/Strings.h"

namespace xbv::ui {

namespace {

const char* const kEn[] = {
    "XB HOMEBREW VAULT", "Emulation Revival storefront",
    "Browse", "Installed", "Downloads", "Settings", "About",
    "Featured", "All", "HIGHLIGHT", "RECENTLY UPDATED",
    "Install", "Update", "Launch", "Uninstall", "Close", "Details",
    "Installed", "Update available", "Experimental", "ACTIVE",
    "Select", "Back", "GitHub page", "Search", "Category", "Switch blade",
    "Loading catalog...", "Offline: showing the cached catalog", "Could not load the catalog",
    "No homebrew installed yet", "No downloads yet", "free", "Gamepad", "No gamepad",
    "Queued", "Resolving", "Downloading", "Extracting", "Installing", "Done", "Failed", "Cancelled",
    "Cancel", "Clear finished", "Update all",
    "Check for app updates", "Checking for updates...", "XB Homebrew Vault is up to date", "Update available",
    "Installing update...", "Update ready: restart to finish", "Update check failed", "Update now", "Restart now",
    "Install from USB / file", "Scanning drives...", "No .msix / .appx / .zip packages found on D:\\DevelopmentFiles or USB drives",
    "Rescan", "Install from URL", "Shift", "Cursor", "Done", "Cancel", "Backspace",
    "Refresh catalog now", "Clear download cache", "Install from URL", "Install from USB / file", "coming soon",
    "Uninstall this app?", "Yes", "No", "Version", "Released", "First release", "Source", "Compatibility",
    "Contributors",
    "Discover homebrew apps and emulators from Emulation Revival", "Homebrew installed on this console",
    "Downloads and installs", "Install sources, updates and housekeeping", "The vault, its makers and its numbers",
};

static_assert(std::size(kEn) == static_cast<size_t>(S::Count), "kEn out of sync with enum S");

}  // namespace

const char* T(S key) { return kEn[static_cast<size_t>(key)]; }

}  // namespace xbv::ui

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
    "Queued", "Resolving", "Downloading", "Extracting", "Installing", "Done", "Failed",
    "Refresh catalog now", "Clear download cache", "Install from URL", "Install from USB / file", "coming soon",
    "Uninstall this app?", "Yes", "No", "Version", "Released", "First release", "Source", "Compatibility",
    "Contributors",
};

static_assert(std::size(kEn) == static_cast<size_t>(S::Count), "kEn out of sync with enum S");

}  // namespace

const char* T(S key) { return kEn[static_cast<size_t>(key)]; }

}  // namespace xbv::ui

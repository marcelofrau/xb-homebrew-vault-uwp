#include "pch.h"
#include "Ui/Fonts.h"
#include "Platform/Log.h"

namespace xbv::ui {

Fonts LoadFonts(const std::string& dir, float baseSize) {
    ImGuiIO& io = ImGui::GetIO();
    ImFont* fallback = nullptr;
    auto load = [&](const char* file) -> ImFont* {
        const std::string path = dir + "\\" + file;
        if (ImFont* f = io.Fonts->AddFontFromFileTTF(path.c_str(), baseSize)) return f;
        XBV_LOG_WARN("font missing: %s", path.c_str());
        if (!fallback) fallback = io.Fonts->AddFontDefault();
        return fallback;
    };

    Fonts f;
    f.body = load("Barlow-Medium.ttf");  // first font = ImGui default for stock widgets
    f.bodyBold = load("Barlow-SemiBold.ttf");
    f.condensed = load("BarlowCondensed-Medium.ttf");
    f.condensedBold = load("BarlowCondensed-SemiBold.ttf");
    f.display = load("Oxanium-Regular.ttf");
    f.displayBold = load("Oxanium-Bold.ttf");
    f.mono = load("ShareTechMono-Regular.ttf");
    return f;
}

}  // namespace xbv::ui

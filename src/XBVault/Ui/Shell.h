// Blade shell: the whole TV UI, custom-drawn on the foreground draw list.
//
//   LB/RB  switch blade (Browse, Installed, Downloads, Settings, About)
//   LT/RT  switch tab in Browse (Featured, All, then one per catalog category)
//   D-pad / left stick  move focus, A select, B back, X GitHub page, Y search
//
// Blades are glossy concentric bands (docs/ui-design.md): the active blade and
// the ones before it stack on the left, the ones after it on the right.
#pragma once

#include "Input/Gamepad.h"
#include "Services/Store.h"
#include "Ui/BladeArt.h"
#include "Ui/Draw.h"
#include "Ui/Fonts.h"
#include "Ui/Anim.h"
#include "Ui/Keyboard.h"

#include <string>
#include <vector>

namespace xbv::gfx {
class TextureCache;
}

namespace xbv::ui {

class Shell {
public:
    void Init(svc::Store* store, gfx::TextureCache* textures, const Fonts& fonts);
    void Frame(const input::Actions& in, double time, bool gamepadConnected);
    // App icon (same as the desktop app's), e.g. "file:<pkg>\\Assets\\Brand\\xbvault-logo.png".
    void SetBrandLogo(const std::string& url) { m_logoUrl = url; }

private:
    enum Blade { Browse, Installed, Downloads, Settings, About, BladeCount };
    struct Hint {
        const char* glyph;
        const char* text;
    };

    // Per-frame context shared by the views.
    struct Ctx {
        const svc::StoreSnapshot* snap = nullptr;
        const input::Actions* in = nullptr;
        ImDrawList* dl = nullptr;
        draw::Rect area;  // content area of the active blade (inside the safe area)
        double time = 0;
        // Bottom-bar hints: only navigation and actions that are NOT drawn on screen as
        // a glyph button (docs/ui-design.md#gamepad-rules).
        std::vector<Hint> hints;
        bool overlayOpen = false;  // kept for widgets; there are no modals any more
        // Focused element this frame; the shell draws one highlight that glides to it.
        draw::Rect focus{};
        float focusRounding = 12.0f;
        bool hasFocus = false;
        float dt = 1.0f / 60.0f;
    };
    void SetFocus(Ctx& c, const draw::Rect& r, float rounding) {
        c.focus = r;
        c.focusRounding = rounding;
        c.hasFocus = true;
    }
    // 0..1 "hotness" per key, eased toward 1 while `on` (tile lift, etc.).
    float Hot(int key, bool on, float dt);
    // 0..1 fade-in for an image that just finished loading.
    float ImageAlpha(const std::string& url, bool ready, double now);

    // --- shell parts (Shell.cpp)
    void DrawBackground(ImDrawList* dl, double time);
    void DrawBlades(ImDrawList* dl, draw::Rect& content);
    void DrawHeader(Ctx& c, bool gamepadConnected);
    void DrawHints(Ctx& c);
    void DrawToast(Ctx& c);
    // In-blade sub-pages (no modals): details of a catalog item, USB package list.
    void DetailsPage(Ctx& c);
    void UsbPage(Ctx& c);
    void OpenGitHub(const svc::StoreSnapshot& snap, int itemIndex);
    bool ArmOrConfirmUninstall(const std::string& fullName, double time);  // true = uninstall started

    // --- views (Views.cpp)
    void BrowseView(Ctx& c);
    void FeaturedTab(Ctx& c, const draw::Rect& area);
    void InstalledView(Ctx& c);
    void DownloadsView(Ctx& c);
    void SettingsView(Ctx& c);
    void AboutView(Ctx& c);

    // --- widgets (Views.cpp)
    void Tile(Ctx& c, int itemIndex, const draw::Rect& r, bool focused);
    void Hero(Ctx& c, int itemIndex, const draw::Rect& r, bool focused);
    // showcase = logo letterboxed over a dimmed copy of itself (hero, details);
    // otherwise the art fills the rect (tiles).
    void ItemArt(Ctx& c, int itemIndex, const draw::Rect& r, float rounding, ImDrawFlags flags, bool showcase = false);
    std::vector<int> ItemsForTab(const svc::StoreSnapshot& snap, int tab) const;
    std::vector<int> RecentItems(const svc::StoreSnapshot& snap, size_t max) const;
    const char* PrimaryActionLabel(const svc::StoreSnapshot& snap, int itemIndex) const;
    void PrimaryAction(const svc::StoreSnapshot& snap, int itemIndex);

    // Current blade palette (set every frame) and the text colors that go on its page.
    blade::Palette m_pal{};
    ImU32 Ink() const { return m_pal.ink; }
    ImU32 InkMuted() const { return (m_pal.ink & ~IM_COL32_A_MASK) | (0xB8u << IM_COL32_A_SHIFT); }
    ImU32 OnBar() const { return IM_COL32(0xf7, 0xf8, 0xee, 255); }

    svc::Store* m_store = nullptr;
    gfx::TextureCache* m_textures = nullptr;
    Fonts m_f;
    std::string m_logoUrl;
    void DrawLogo(ImDrawList* dl, ImVec2 center, float size, double time);

    int m_blade = Browse;

    // Motion
    anim::Tween m_bladeTween;         // blade position (slides with the reference's 420 ms curve)
    blade::Palette m_palFrom{}, m_palTo{};
    anim::Tween m_palTween;           // 0..1 crossfade between blade palettes
    anim::Tween m_pageTween;          // 0..1 page-enter (fade + slide)
    float m_pageDir = 1.0f;
    std::string m_pageKey;
    anim::Glide m_focusGlide;
    anim::Glide m_tabGlide;
    std::unordered_map<int, float> m_hot;
    std::unordered_map<std::string, double> m_imageReadyAt;
    std::unordered_map<int, float> m_progressAnim;
    double m_toastShownAt = 0.0;
    std::vector<std::pair<ImVec2, double>> m_ripples;  // About page ripple emitters (pos, start)
    double m_nextRipple = 0.0;
    double m_now = 0.0;
    bool m_animInit = false;

    // Browse > Featured tab
    int m_homeRow = 0;  // 0 = hero, 1 = recent row
    int m_homeCol = 0;
    float m_homeScroll = 0.0f;
    // Browse (tab 0 = Featured, 1 = All, 2.. = catalog categories)
    int m_tab = 0;
    int m_browseIndex = 0;
    float m_browseScroll = 0.0f;
    // Installed / Downloads / Settings
    int m_vaultIndex = 0;
    float m_vaultScroll = 0.0f;
    int m_downloadsIndex = 0;
    int m_settingsIndex = 0;

    // In-blade sub-pages
    Keyboard m_keyboard;  // Settings > Install from URL
    bool m_usbOpen = false;
    int m_usbIndex = 0;
    float m_usbScroll = 0.0f;
    float m_downloadsScroll = 0.0f;
    int m_detailsItem = -1;  // catalog item shown inline in the current blade
    // Inline uninstall confirmation: first Y arms it, a second Y within a few seconds confirms.
    std::string m_armedUninstall;
    double m_armedUntil = 0.0;
    int m_lastBlade = Browse;
    bool m_detailsLive = false, m_keyboardLive = false, m_usbLive = false;  // open since the previous frame
    uint64_t m_seenToast = 0;
    double m_toastUntil = 0.0;
    std::string m_toastText;
};

}  // namespace xbv::ui

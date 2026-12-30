#include "pch.h"
#include "Input/Gamepad.h"
#include "Platform/Log.h"
#include "imgui.h"

#include <cmath>

namespace wgi = winrt::Windows::Gaming::Input;
using wgi::GamepadButtons;
using wgi::GamepadReading;

namespace xbv::input {

namespace {
constexpr double kInitialDelay = 0.350;  // x-files-uwp GamepadInputService.cs:529
constexpr double kRepeatInterval = 0.090;  // x-files-uwp GamepadInputService.cs:530
constexpr double kStickDeadzone = 0.18;    // x-files-uwp GamepadInputService.cs:531
constexpr double kStickDigital = 0.55;     // stick deflection treated as a d-pad press
constexpr double kTriggerDigital = 0.50;   // x-files-uwp GamepadInputService.cs:491-498

bool Has(GamepadButtons b, GamepadButtons flag) {
    return (static_cast<uint32_t>(b) & static_cast<uint32_t>(flag)) != 0;
}

float Deadzone(double v) {
    const double a = v < 0 ? -v : v;
    if (a < kStickDeadzone) return 0.0f;
    return static_cast<float>((a - kStickDeadzone) / (1.0 - kStickDeadzone));
}
}  // namespace

void GamepadInput::Init() {
    // GamepadAdded does not fire for pads connected before launch, so enumerate
    // Gamepads() explicitly (docs/platform-rules.md, x-files-uwp AGENTS.md:150).
    m_added = wgi::Gamepad::GamepadAdded([this](auto&&, auto&&) { Refresh(); });
    m_removed = wgi::Gamepad::GamepadRemoved([this](auto&&, auto&&) { Refresh(); });
    Refresh();
}

void GamepadInput::Shutdown() {
    if (m_added) wgi::Gamepad::GamepadAdded(m_added);
    if (m_removed) wgi::Gamepad::GamepadRemoved(m_removed);
    std::lock_guard lock(m_mutex);
    m_pads.clear();
}

void GamepadInput::Refresh() {
    std::vector<wgi::Gamepad> pads;
    for (auto const& pad : wgi::Gamepad::Gamepads()) pads.push_back(pad);
    std::lock_guard lock(m_mutex);
    if (pads.size() != m_pads.size()) XBV_LOG_INFO("Gamepads connected: %zu", pads.size());
    m_pads = std::move(pads);
}

bool GamepadInput::AnyConnected() const {
    std::lock_guard lock(m_mutex);
    return !m_pads.empty();
}

bool GamepadInput::Repeat(RepeatState& s, bool isDown, double now, bool repeats) {
    if (!isDown) {
        s.down = false;
        return false;
    }
    if (!s.down) {
        s.down = true;
        s.nextFire = now + kInitialDelay;
        return true;  // fire immediately on press
    }
    if (repeats && now >= s.nextFire) {
        s.nextFire = now + kRepeatInterval;
        return true;
    }
    return false;
}

Actions GamepadInput::Poll(double now, bool feedImGui) {
    GamepadButtons buttons = GamepadButtons::None;
    double lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;
    {
        std::lock_guard lock(m_mutex);
        for (auto const& pad : m_pads) {
            const GamepadReading r = pad.GetCurrentReading();
            buttons = static_cast<GamepadButtons>(static_cast<uint32_t>(buttons) | static_cast<uint32_t>(r.Buttons));
            if (std::abs(r.LeftThumbstickX) > std::abs(lx)) lx = r.LeftThumbstickX;
            if (std::abs(r.LeftThumbstickY) > std::abs(ly)) ly = r.LeftThumbstickY;
            if (std::abs(r.RightThumbstickX) > std::abs(rx)) rx = r.RightThumbstickX;
            if (std::abs(r.RightThumbstickY) > std::abs(ry)) ry = r.RightThumbstickY;
            lt = (std::max)(lt, r.LeftTrigger);
            rt = (std::max)(rt, r.RightTrigger);
        }
    }

    const bool up = Has(buttons, GamepadButtons::DPadUp) || ly > kStickDigital;
    const bool down = Has(buttons, GamepadButtons::DPadDown) || ly < -kStickDigital;
    const bool left = Has(buttons, GamepadButtons::DPadLeft) || lx < -kStickDigital;
    const bool right = Has(buttons, GamepadButtons::DPadRight) || lx > kStickDigital;

    struct Map {
        Action action;
        bool down;
        bool repeats;
    };
    const Map map[] = {
        {Action::Up, up, true},
        {Action::Down, down, true},
        {Action::Left, left, true},
        {Action::Right, right, true},
        {Action::Accept, Has(buttons, GamepadButtons::A), false},
        {Action::Back, Has(buttons, GamepadButtons::B), false},
        {Action::Secondary, Has(buttons, GamepadButtons::X), false},
        {Action::Search, Has(buttons, GamepadButtons::Y), false},
        {Action::PrevBlade, Has(buttons, GamepadButtons::LeftShoulder), false},
        {Action::NextBlade, Has(buttons, GamepadButtons::RightShoulder), false},
        {Action::PrevTab, lt > kTriggerDigital, false},
        {Action::NextTab, rt > kTriggerDigital, false},
        {Action::Menu, Has(buttons, GamepadButtons::Menu), false},
        {Action::View, Has(buttons, GamepadButtons::View), false},
    };

    Actions out;
    for (const Map& m : map) {
        const int i = static_cast<int>(m.action);
        out.pressed[i] = Repeat(m_state[i], m.down, now, m.repeats);
    }

    if (feedImGui) {
        ImGuiIO& io = ImGui::GetIO();
        const bool connected = AnyConnected();
        if (connected) io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        else io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;

        io.AddKeyEvent(ImGuiKey_GamepadStart, Has(buttons, GamepadButtons::Menu));
        io.AddKeyEvent(ImGuiKey_GamepadBack, Has(buttons, GamepadButtons::View));
        io.AddKeyEvent(ImGuiKey_GamepadFaceDown, Has(buttons, GamepadButtons::A));
        io.AddKeyEvent(ImGuiKey_GamepadFaceRight, Has(buttons, GamepadButtons::B));
        io.AddKeyEvent(ImGuiKey_GamepadFaceLeft, Has(buttons, GamepadButtons::X));
        io.AddKeyEvent(ImGuiKey_GamepadFaceUp, Has(buttons, GamepadButtons::Y));
        io.AddKeyEvent(ImGuiKey_GamepadDpadUp, Has(buttons, GamepadButtons::DPadUp));
        io.AddKeyEvent(ImGuiKey_GamepadDpadDown, Has(buttons, GamepadButtons::DPadDown));
        io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, Has(buttons, GamepadButtons::DPadLeft));
        io.AddKeyEvent(ImGuiKey_GamepadDpadRight, Has(buttons, GamepadButtons::DPadRight));
        io.AddKeyEvent(ImGuiKey_GamepadL1, Has(buttons, GamepadButtons::LeftShoulder));
        io.AddKeyEvent(ImGuiKey_GamepadR1, Has(buttons, GamepadButtons::RightShoulder));
        io.AddKeyEvent(ImGuiKey_GamepadL3, Has(buttons, GamepadButtons::LeftThumbstick));
        io.AddKeyEvent(ImGuiKey_GamepadR3, Has(buttons, GamepadButtons::RightThumbstick));
        io.AddKeyAnalogEvent(ImGuiKey_GamepadL2, lt > 0.1, static_cast<float>(lt));
        io.AddKeyAnalogEvent(ImGuiKey_GamepadR2, rt > 0.1, static_cast<float>(rt));

        const float l = Deadzone(lx < 0 ? lx : 0), r = Deadzone(lx > 0 ? lx : 0);
        const float u = Deadzone(ly > 0 ? ly : 0), d = Deadzone(ly < 0 ? ly : 0);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft, l > 0, l);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, r > 0, r);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp, u > 0, u);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, d > 0, d);
        const float rl = Deadzone(rx < 0 ? rx : 0), rr = Deadzone(rx > 0 ? rx : 0);
        const float ru = Deadzone(ry > 0 ? ry : 0), rd = Deadzone(ry < 0 ? ry : 0);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadRStickLeft, rl > 0, rl);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadRStickRight, rr > 0, rr);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadRStickUp, ru > 0, ru);
        io.AddKeyAnalogEvent(ImGuiKey_GamepadRStickDown, rd > 0, rd);
    }
    return out;
}

}  // namespace xbv::input

// Windows.Gaming.Input poller -> semantic UI actions (+ ImGui gamepad keys).
//
// The blade shell is custom-drawn, so it consumes `Actions` (edge-triggered with
// d-pad style auto-repeat). ImGui's own gamepad navigation is fed too, for
// stock widgets in dialogs and Settings. See docs/ui-design.md#input.
//
// Timings come from x-files-uwp GamepadInputService.cs:529-533 (350 ms initial
// delay, 90 ms repeat, 0.18 stick deadzone), which is field-tested on TV.
#pragma once

#include <winrt/Windows.Gaming.Input.h>
#include <mutex>
#include <vector>

namespace xbv::input {

enum class Action : int {
    Up, Down, Left, Right,
    Accept,     // A
    Back,       // B
    Secondary,  // X  (open GitHub page / details)
    Search,     // Y
    PrevBlade,  // LB
    NextBlade,  // RB
    PrevTab,    // LT
    NextTab,    // RT
    Menu,       // Menu (Start)
    View,       // View (Back/Select)
    Count
};

struct Actions {
    bool pressed[static_cast<int>(Action::Count)]{};
    bool Has(Action a) const { return pressed[static_cast<int>(a)]; }
};

class GamepadInput {
public:
    void Init();
    void Shutdown();

    // Polls every connected pad, merges them, returns this frame's actions and
    // feeds ImGui (io.AddKeyEvent / AddKeyAnalogEvent). Call once per frame on the UI thread.
    Actions Poll(double nowSeconds, bool feedImGui);

    bool AnyConnected() const;

private:
    struct RepeatState {
        bool down = false;
        double nextFire = 0.0;
    };

    void Refresh();
    bool Repeat(RepeatState& s, bool isDown, double now, bool repeats);

    mutable std::mutex m_mutex;
    std::vector<winrt::Windows::Gaming::Input::Gamepad> m_pads;
    winrt::event_token m_added{};
    winrt::event_token m_removed{};
    RepeatState m_state[static_cast<int>(Action::Count)]{};
};

}  // namespace xbv::input

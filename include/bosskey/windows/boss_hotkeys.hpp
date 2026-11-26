#pragma once
#include <windows.h>

namespace bosskey::win {

class BossHotkeys {
public:
    struct Decision {
        bool swallow = false;
        bool trigger = false;
    };

    Decision handle(UINT vk, bool down, bool up,
                    bool lctrl_held, bool lalt_held,
                    bool rctrl_held, bool ralt_held) noexcept {
        if (vk == VK_PAUSE) {
            const bool trigger = down && !pause_held_;
            if (down || up) pause_held_ = down;
            return {true, trigger};
        }
        if (vk == VK_LCONTROL || vk == VK_LMENU) {
            return handle_chord(vk, VK_LCONTROL, down, up, lctrl_held, lalt_held, left_latched_);
        }
        if (vk == VK_RCONTROL || vk == VK_RMENU) {
            return handle_chord(vk, VK_RCONTROL, down, up, rctrl_held, ralt_held, right_latched_);
        }
        return {};
    }

    Decision handle_hook_event(WPARAM message, const KBDLLHOOKSTRUCT& event) noexcept {
        if ((event.flags & LLKHF_INJECTED) != 0) return {};
        const bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
        const bool up = message == WM_KEYUP || message == WM_SYSKEYUP;
        if (!down && !up) return {};
        switch (event.vkCode) {
        case VK_PAUSE:
            return handle(VK_PAUSE, down, up, false, false, false, false);
        case VK_LCONTROL:
        case VK_LMENU:
            return handle(event.vkCode, down, up, key_held(VK_LCONTROL), key_held(VK_LMENU), false, false);
        case VK_RCONTROL:
        case VK_RMENU:
            return handle(event.vkCode, down, up, false, false, key_held(VK_RCONTROL), key_held(VK_RMENU));
        default:
            return {};
        }
    }

private:
    static bool key_held(int key) noexcept { return (GetAsyncKeyState(key) & 0x8000) != 0; }

    static Decision handle_chord(UINT vk, UINT ctrl, bool down, bool up,
                                 bool ctrl_held, bool alt_held, bool& latched) noexcept {
        const bool ctrl_now = vk == ctrl ? down : ctrl_held;
        const bool alt_now = vk == ctrl ? alt_held : down;
        if (up) latched = false;
        if (!down || !ctrl_now || !alt_now || latched) return {};
        latched = true;
        return {false, true};
    }

    bool pause_held_ = false;
    bool left_latched_ = false;
    bool right_latched_ = false;
};

} // namespace bosskey::win

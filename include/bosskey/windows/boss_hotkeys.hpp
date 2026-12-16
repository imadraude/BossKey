#pragma once
#include <windows.h>
#include <bitset>
#include <array>

namespace bosskey::win {

class BossHotkeys {
public:
    struct Decision {
        bool swallow = false;
        bool trigger = false;
    };

    void set_require_clean_chord_release(bool require) noexcept {
        if (require_clean_chord_release_ != require) {
            require_clean_chord_release_ = require;
            left_armed_ = false;
            right_armed_ = false;
        }
    }

    [[nodiscard]] bool require_clean_chord_release() const noexcept {
        return require_clean_chord_release_;
    }

    struct RawDecision {
        Decision decision{};
        UINT vk = 0;
        bool down = false;
        bool is_shell_nav = false;
    };

    void reset() noexcept {
        devices_ = {};
        held_keys_.reset();
        last_extra_down_ = 0;
        left_latched_ = false;
        right_latched_ = false;
        left_armed_ = false;
        right_armed_ = false;
        lctrl_phys_ = false;
        lalt_phys_ = false;
        rctrl_phys_ = false;
        ralt_phys_ = false;
        lshift_phys_ = false;
        rshift_phys_ = false;
        lwin_phys_ = false;
        rwin_phys_ = false;
        lctrl_tick_ = 0;
        lalt_tick_ = 0;
        rctrl_tick_ = 0;
        ralt_tick_ = 0;
        shift_tick_ = 0;
        win_tick_ = 0;
    }

    [[nodiscard]] static bool is_altgr_synthetic_lctrl(const KBDLLHOOKSTRUCT& event) noexcept {
        // On Windows layouts with AltGr (e.g. Ukrainian, Polish, German), pressing RAlt
        // generates a non-injected VK_LCONTROL with scanCode 0x21D (bit 0x200 set),
        // whereas physical Left Ctrl has scanCode 0x1D without LLKHF_EXTENDED.
        return event.vkCode == VK_LCONTROL &&
               ((event.scanCode & 0x200u) != 0 || (event.flags & LLKHF_EXTENDED) != 0);
    }

    [[nodiscard]] static UINT resolve_raw_vkey(const RAWKEYBOARD& kb) noexcept {
        if (kb.VKey == 0 || kb.VKey == 255) return 0;
        const bool e0 = (kb.Flags & RI_KEY_E0) != 0;
        const bool e1 = (kb.Flags & RI_KEY_E1) != 0;
        if (e1) return 0;
        switch (kb.VKey) {
        case VK_CONTROL:
            if ((kb.MakeCode & 0x200u) != 0) return 0;
            return e0 ? VK_RCONTROL : VK_LCONTROL;
        case VK_LCONTROL:
            if ((kb.MakeCode & 0x200u) != 0 || e0) return 0;
            return VK_LCONTROL;
        case VK_RCONTROL:
            return VK_RCONTROL;
        case VK_MENU:
            return e0 ? VK_RMENU : VK_LMENU;
        case VK_LMENU:
            return VK_LMENU;
        case VK_RMENU:
            return VK_RMENU;
        case VK_SHIFT:
            return (kb.MakeCode == 0x36) ? VK_RSHIFT : VK_LSHIFT;
        default:
            return kb.VKey;
        }
    }

    RawDecision handle_raw_keyboard_with_os(const RAWKEYBOARD& kb, bool is_physical_device,
                                            bool os_lctrl, bool os_lalt,
                                            bool os_rctrl, bool os_ralt,
                                            bool os_shift, bool os_win,
                                            ULONGLONG now_ms = 0) noexcept {
        if (!is_physical_device) return {};
        const UINT vk = resolve_raw_vkey(kb);
        if (vk == 0) return {};

        const bool up = (kb.Flags & RI_KEY_BREAK) != 0;
        const bool down = !up;
        const ULONGLONG now = (now_ms != 0) ? now_ms : GetTickCount64();

        // Raw Input is asynchronous: a fast Ctrl+Alt tap can be queued and released before
        // WM_INPUT is dequeued, so os_* may already read false for a key still in the queue.
        // Only self-heal stale physical flags (e.g. missed KEYUP across UAC / Lock screen)
        // when the key has been held for > 1500 ms without a matching OS key-down state.
        auto is_stale = [&](ULONGLONG down_tick) noexcept {
            return down_tick == 0 || (now >= down_tick && (now - down_tick) >= kStaleHealMs);
        };

        if (vk != VK_LCONTROL && !os_lctrl && is_stale(lctrl_tick_)) lctrl_phys_ = false;
        if (vk != VK_LMENU && !os_lalt && is_stale(lalt_tick_)) lalt_phys_ = false;
        if (vk != VK_RCONTROL && !os_rctrl && is_stale(rctrl_tick_)) rctrl_phys_ = false;
        if (vk != VK_RMENU && !os_ralt && is_stale(ralt_tick_)) ralt_phys_ = false;
        if (vk != VK_LSHIFT && vk != VK_RSHIFT && !os_shift && is_stale(shift_tick_)) {
            lshift_phys_ = false;
            rshift_phys_ = false;
        }
        if (vk != VK_LWIN && vk != VK_RWIN && !os_win && is_stale(win_tick_)) {
            lwin_phys_ = false;
            rwin_phys_ = false;
        }

        const bool prev_lctrl = lctrl_phys_;
        const bool prev_lalt = lalt_phys_;
        const bool prev_rctrl = rctrl_phys_;
        const bool prev_ralt = ralt_phys_;

        RawDecision out{};
        out.vk = vk;
        out.down = down;

        switch (vk) {
        case VK_LCONTROL: lctrl_phys_ = down; if (down) lctrl_tick_ = now; break;
        case VK_LMENU:    lalt_phys_ = down;  if (down) lalt_tick_ = now;  break;
        case VK_RCONTROL: rctrl_phys_ = down; if (down) rctrl_tick_ = now; break;
        case VK_RMENU:    ralt_phys_ = down;  if (down) ralt_tick_ = now;  break;
        case VK_LSHIFT:   lshift_phys_ = down; if (down) shift_tick_ = now; break;
        case VK_RSHIFT:   rshift_phys_ = down; if (down) shift_tick_ = now; break;
        case VK_LWIN:     lwin_phys_ = down;   if (down) win_tick_ = now;   break;
        case VK_RWIN:     rwin_phys_ = down;   if (down) win_tick_ = now;   break;
        default: break;
        }

        const bool any_alt = lalt_phys_ || ralt_phys_;
        const bool any_ctrl = lctrl_phys_ || rctrl_phys_;
        const bool any_shift = lshift_phys_ || rshift_phys_;
        const bool any_win = lwin_phys_ || rwin_phys_;

        if (down) {
            out.is_shell_nav =
                (vk == VK_LWIN || vk == VK_RWIN) ||
                (any_alt && (vk == VK_TAB || vk == VK_ESCAPE)) ||
                (any_ctrl && any_shift && vk == VK_ESCAPE);
        }

        if (vk == VK_LCONTROL || vk == VK_LMENU || vk == VK_RCONTROL || vk == VK_RMENU) {
            const bool extra_mod = any_shift || any_win;
            if (down && extra_mod) {
                if (vk == VK_LCONTROL || vk == VK_LMENU) {
                    left_latched_ = false;
                    left_armed_ = false;
                } else {
                    right_latched_ = false;
                    right_armed_ = false;
                }
                return out;
            }
            out.decision = handle(vk, down, up,
                                  vk == VK_LCONTROL ? prev_lctrl : lctrl_phys_,
                                  vk == VK_LMENU ? prev_lalt : lalt_phys_,
                                  vk == VK_RCONTROL ? prev_rctrl : rctrl_phys_,
                                  vk == VK_RMENU ? prev_ralt : ralt_phys_);
            return out;
        }

        out.decision = handle(vk, down, up, false, false, false, false, now);
        return out;
    }

    void remove_device(HANDLE device) noexcept {
        for (auto& d : devices_) {
            if (d.id != device) continue;
            d = {};
            std::bitset<256> remaining;
            for (const auto& other : devices_) remaining |= other.keys;
            held_keys_ &= remaining;
            lctrl_phys_ = remaining[VK_LCONTROL];
            rctrl_phys_ = remaining[VK_RCONTROL];
            lalt_phys_ = remaining[VK_LMENU];
            ralt_phys_ = remaining[VK_RMENU];
            lshift_phys_ = remaining[VK_LSHIFT];
            rshift_phys_ = remaining[VK_RSHIFT];
            lwin_phys_ = remaining[VK_LWIN];
            rwin_phys_ = remaining[VK_RWIN];
            left_armed_ = right_armed_ = false;
            left_latched_ = right_latched_ = false;
            return;
        }
    }

    RawDecision handle_raw_input(const RAWINPUT& raw) noexcept {
        if (raw.header.dwType != RIM_TYPEKEYBOARD || !raw.header.hDevice) return {};
        const UINT vk = resolve_raw_vkey(raw.data.keyboard);
        if (!vk || vk >= 256) return {};
        const bool down = !(raw.data.keyboard.Flags & RI_KEY_BREAK);
        if (down && held_keys_.any()) reconcile_held_keys(vk, GetTickCount64(), key_held);
        // A release on one keyboard must not release the same key on another.
        Device* current = nullptr;
        bool other_held = false;
        for (auto& d : devices_) {
            if (d.id == raw.header.hDevice) current = &d;
            else {
                if (!current && !d.id) current = &d;
                other_held |= d.keys[vk];
            }
        }
        if (!current) {
            left_armed_ = right_armed_ = false;
            return {};
        }
        if (!down && !current->keys[vk]) return {};
        current->id = raw.header.hDevice;
        current->keys[vk] = down;
        if (current->keys.none()) current->id = nullptr;
        if (!down && other_held) return {};
        // OS state can only clear a previously pressed modifier. Avoid querying
        // Windows for every modifier on ordinary key events and auto-repeat.
        auto result = handle_raw_keyboard_with_os(
            raw.data.keyboard, true,
            lctrl_phys_ && key_held(VK_LCONTROL), lalt_phys_ && key_held(VK_LMENU),
            rctrl_phys_ && key_held(VK_RCONTROL), ralt_phys_ && key_held(VK_RMENU),
            (lshift_phys_ || rshift_phys_) && key_held(VK_SHIFT),
            (lwin_phys_ || rwin_phys_) && (key_held(VK_LWIN) || key_held(VK_RWIN)));
        // Also clear stale per-device modifiers when the OS reconciliation above
        // dropped the aggregate flag after a lost release.
        if (down && (vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_LMENU || vk == VK_RMENU)) {
            for (auto& d : devices_) {
                if (!lctrl_phys_) d.keys.reset(VK_LCONTROL);
                if (!rctrl_phys_) d.keys.reset(VK_RCONTROL);
                if (!lalt_phys_) d.keys.reset(VK_LMENU);
                if (!ralt_phys_) d.keys.reset(VK_RMENU);
                if (d.keys.none()) d.id = nullptr;
            }
        }
        if (require_clean_chord_release_ && down) {
            if (!current->keys[VK_LCONTROL] || !current->keys[VK_LMENU]) left_armed_ = false;
            if (!current->keys[VK_RCONTROL] || !current->keys[VK_RMENU]) right_armed_ = false;
        }
        return result;
    }

    Decision handle(UINT vk, bool down, bool up,
                    bool lctrl_held, bool lalt_held,
                    bool rctrl_held, bool ralt_held, ULONGLONG now_ms = 0) noexcept {
        if (vk == VK_LCONTROL || vk == VK_LMENU) {
            if (down) {
                right_armed_ = false;
                if (rctrl_held || ralt_held) {
                    left_latched_ = false;
                    left_armed_ = false;
                    return {};
                }
            }
            return handle_chord(vk, VK_LCONTROL, down, up, lctrl_held, lalt_held,
                                left_latched_, left_armed_);
        }
        if (vk == VK_RCONTROL || vk == VK_RMENU) {
            if (down) {
                left_armed_ = false;
                if (lctrl_held || lalt_held) {
                    right_latched_ = false;
                    right_armed_ = false;
                    return {};
                }
            }
            return handle_chord(vk, VK_RCONTROL, down, up, rctrl_held, ralt_held,
                                right_latched_, right_armed_);
        }
        if (vk < held_keys_.size() && vk != VK_PAUSE) {
            held_keys_.set(vk, down);
            if (down) last_extra_down_ = now_ms ? now_ms : GetTickCount64();
        }
        if (down) {
            // Any intervening third key (e.g. Ctrl+Alt+Del, Ctrl+Alt+Tab, Ctrl+Alt+L) cancels armed reveal.
            left_armed_ = false;
            right_armed_ = false;
        }
        return {};
    }

    Decision handle_hook_event_with_os(WPARAM message, const KBDLLHOOKSTRUCT& event,
                                       bool os_lctrl, bool os_lalt,
                                       bool os_rctrl, bool os_ralt,
                                       bool extra_mod_held) noexcept {
        if ((event.flags & LLKHF_INJECTED) != 0) return {};
        const bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
        const bool up = message == WM_KEYUP || message == WM_SYSKEYUP;
        if (!down && !up) return {};
        if (is_altgr_synthetic_lctrl(event)) return {};

        // Self-heal physical key flags if a KEYUP was lost during UAC / Lock / Secure Desktop,
        // without ever promoting AltGr's synthetic OS VK_LCONTROL state into a physical LCtrl press.
        if (event.vkCode != VK_LCONTROL && !os_lctrl) lctrl_phys_ = false;
        if (event.vkCode != VK_LMENU && !os_lalt) lalt_phys_ = false;
        if (event.vkCode != VK_RCONTROL && !os_rctrl) rctrl_phys_ = false;
        if (event.vkCode != VK_RMENU && !os_ralt) ralt_phys_ = false;

        const bool prev_lctrl = lctrl_phys_;
        const bool prev_lalt = lalt_phys_;
        const bool prev_rctrl = rctrl_phys_;
        const bool prev_ralt = ralt_phys_;

        switch (event.vkCode) {
        case VK_LCONTROL:
            lctrl_phys_ = down;
            break;
        case VK_LMENU:
            lalt_phys_ = down;
            break;
        case VK_RCONTROL:
            rctrl_phys_ = down;
            break;
        case VK_RMENU:
            ralt_phys_ = down;
            break;
        default:
            return handle(event.vkCode, down, up, false, false, false, false);
        }

        if (down && extra_mod_held) {
            if (event.vkCode == VK_LCONTROL || event.vkCode == VK_LMENU) {
                left_latched_ = false;
                left_armed_ = false;
            } else {
                right_latched_ = false;
                right_armed_ = false;
            }
            return {};
        }

        return handle(event.vkCode, down, up,
                      event.vkCode == VK_LCONTROL ? prev_lctrl : lctrl_phys_,
                      event.vkCode == VK_LMENU ? prev_lalt : lalt_phys_,
                      event.vkCode == VK_RCONTROL ? prev_rctrl : rctrl_phys_,
                      event.vkCode == VK_RMENU ? prev_ralt : ralt_phys_);
    }

    Decision handle_hook_event(WPARAM message, const KBDLLHOOKSTRUCT& event) noexcept {
        if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) &&
            !(event.flags & LLKHF_INJECTED) && held_keys_.any())
            reconcile_held_keys(event.vkCode, GetTickCount64(), key_held);
        return handle_hook_event_with_os(
            message, event,
            key_held(VK_LCONTROL), key_held(VK_LMENU),
            key_held(VK_RCONTROL), key_held(VK_RMENU),
            extra_modifier_held());
    }

    // Allow queued input to catch up before polling for a lost key release.
    template<class IsHeld>
    void reconcile_held_keys(UINT vk, ULONGLONG now, IsHeld is_held) noexcept {
        if (!require_clean_chord_release_ || now < last_extra_down_ ||
            now - last_extra_down_ < kStaleHealMs) return;
        if (vk != VK_LCONTROL && vk != VK_RCONTROL && vk != VK_LMENU && vk != VK_RMENU) return;
        for (UINT key = 0; key < held_keys_.size(); ++key)
            if (held_keys_[key] && !is_held(static_cast<int>(key))) {
                held_keys_.reset(key);
                for (auto& d : devices_) d.keys.reset(key);
            }
    }

private:
    static constexpr ULONGLONG kStaleHealMs = 1500u;
    static bool key_held(int key) noexcept { return (GetAsyncKeyState(key) & 0x8000) != 0; }

    static bool extra_modifier_held() noexcept {
        return key_held(VK_SHIFT) || key_held(VK_LWIN) || key_held(VK_RWIN);
    }

    Decision handle_chord(UINT vk, UINT ctrl, bool down, bool up,
                          bool ctrl_held, bool alt_held, bool& latched, bool& armed) const noexcept {
        const bool ctrl_now = vk == ctrl ? down : ctrl_held;
        const bool alt_now = vk == ctrl ? alt_held : down;
        if (up) {
            const bool should_trigger = require_clean_chord_release_ && armed;
            latched = false;
            armed = false;
            return {false, should_trigger};
        }
        if (!ctrl_now || !alt_now) {
            latched = false;
            armed = false;
            return {};
        }
        if (!down || latched) return {};
        latched = true;
        if (require_clean_chord_release_) {
            armed = held_keys_.none();
            return {};
        }
        return {false, true};
    }

    // Track only down/up state. Holding a movement key must not delay hiding.
    struct Device {
        HANDLE id = nullptr;
        std::bitset<256> keys;
    };
    std::array<Device, 16> devices_{};
    std::bitset<256> held_keys_;
    ULONGLONG last_extra_down_ = 0;
    bool require_clean_chord_release_ = false;
    bool left_latched_ = false;
    bool right_latched_ = false;
    bool left_armed_ = false;
    bool right_armed_ = false;
    bool lctrl_phys_ = false;
    bool lalt_phys_ = false;
    bool rctrl_phys_ = false;
    bool ralt_phys_ = false;
    bool lshift_phys_ = false;
    bool rshift_phys_ = false;
    bool lwin_phys_ = false;
    bool rwin_phys_ = false;
    ULONGLONG lctrl_tick_ = 0;
    ULONGLONG lalt_tick_ = 0;
    ULONGLONG rctrl_tick_ = 0;
    ULONGLONG ralt_tick_ = 0;
    ULONGLONG shift_tick_ = 0;
    ULONGLONG win_tick_ = 0;
};

} // namespace bosskey::win

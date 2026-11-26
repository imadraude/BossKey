#include "bosskey/windows/boss_windows.hpp"
#include "bosskey/windows/boss_key_form.hpp"
#include "bosskey/windows/boss_hotkeys.hpp"
#include "bosskey/windows/tray_menu.hpp"
#include "bosskey/windows/win_utils.hpp"
#undef NDEBUG
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

// The visible fixture stays on an undisplayed desktop. No focus change is
// needed on the user's desktop to exercise ShowWindow and window ordering.
int check_cover_on_isolated_desktop() {
    const HDESK original = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"BossKeyTest_" + std::to_wstring(GetCurrentProcessId());
    const HDESK desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop) {
        std::cerr << "CreateDesktopW failed: " << GetLastError() << '\n';
        return 1;
    }
    if (!SetThreadDesktop(desktop)) {
        std::cerr << "SetThreadDesktop failed: " << GetLastError() << '\n';
        CloseDesktop(desktop);
        return 1;
    }

    const bool passed = [] {
        using Clock = std::chrono::steady_clock;
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        wchar_t path[32768]{};
        const DWORD size = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        if (!size || size >= std::size(path)) return false;
        const std::filesystem::path exe(path);

        if (bosskey::win::resolve_bundled_boss_cover(exe).filename() != "cover_01.png") {
            return false;
        }

        bosskey::win::BossCoverOverlay overlay;
        if (!overlay.prepare(instance, {}, exe, true, 10)) return false;
        const auto before_refresh = Clock::now();
        if (!overlay.prepare(instance, {}, exe, true, 15)) return false;
        const auto after_refresh = Clock::now();
        HWND prepared = FindWindowW(L"StandaloneBossCover", nullptr);
        const auto before_show = Clock::now();
        if (!overlay.show(instance, {}, exe, true, 20)) return false;
        const auto warmed_show = Clock::now() - before_show;
        if (!overlay.owns(prepared) || !IsWindowVisible(prepared)) return false;

        const HWND ordinary = CreateWindowExW(0, L"STATIC", L"Ordinary window", WS_POPUP,
            10, 10, 120, 120, nullptr, nullptr, instance, nullptr);
        if (!ordinary) return false;
        const bool shown = SetWindowPos(ordinary, HWND_TOP, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW) != FALSE;
        // Process the deferred rotation and check that it preserves Z order.
        MSG timer{};
        const auto deadline = Clock::now() + std::chrono::seconds(1);
        while (!PeekMessageW(&timer, nullptr, WM_TIMER, WM_TIMER, PM_REMOVE) && Clock::now() < deadline) {
            Sleep(USER_TIMER_MINIMUM);
        }
        const bool refreshed = timer.message == WM_TIMER && overlay.owns(timer.hwnd);
        if (refreshed) DispatchMessageW(&timer);
        bool above_cover = false;
        for (HWND window = GetWindow(ordinary, GW_HWNDNEXT); window; window = GetWindow(window, GW_HWNDNEXT)) {
            if (window == prepared) {
                above_cover = true;
                break;
            }
        }
        DestroyWindow(ordinary);
        overlay.hide();
        if (!shown || !refreshed || !above_cover || IsWindowVisible(prepared)) return false;

        // Fast show -> hide across a rotation boundary must cancel the pending refresh timer.
        if (!overlay.show(instance, {}, exe, true, 25)) return false;
        overlay.hide();
        MSG canceled_timer{};
        if (PeekMessageW(&canceled_timer, prepared, WM_TIMER, WM_TIMER, PM_NOREMOVE) ||
            IsWindowVisible(prepared)) {
            return false;
        }

        using Ms = std::chrono::duration<double, std::milli>;
        std::cout << "Synchronous rotation preparation: " << Ms(after_refresh - before_refresh).count()
                  << " ms, warmed show across a rotation boundary: " << Ms(warmed_show).count() << " ms\n";
        return true;
    }();

    if (!SetThreadDesktop(original)) return 1;
    CloseDesktop(desktop);
    if (!passed) std::cerr << "Boss Key cover failed the isolated desktop check.\n";
    return passed ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--isolated-cover") {
        return check_cover_on_isolated_desktop();
    }
    // 1. Boss Key hotkey decisions (Pause, LControl+LAlt, RControl+RAlt, AltGr rejection)
    {
        bosskey::win::BossHotkeys hotkeys;

        // Pause: triggers once on press, ignores repeats, swallows up & down
        auto d = hotkeys.handle(VK_PAUSE, true, false, false, false, false, false);
        assert(d.swallow && d.trigger);
        d = hotkeys.handle(VK_PAUSE, true, false, false, false, false, false);
        assert(d.swallow && !d.trigger);
        d = hotkeys.handle(VK_PAUSE, false, true, false, false, false, false);
        assert(d.swallow && !d.trigger);
        d = hotkeys.handle(VK_PAUSE, true, false, false, false, false, false);
        assert(d.swallow && d.trigger);
        (void)hotkeys.handle(VK_PAUSE, false, true, false, false, false, false);

        // Left Ctrl + Left Alt chord
        d = hotkeys.handle(VK_LCONTROL, true, false, false, false, false, false);
        assert(!d.swallow && !d.trigger);
        d = hotkeys.handle(VK_LMENU, true, false, true, false, false, false);
        assert(!d.swallow && d.trigger);
        // Repeat does not re-trigger
        d = hotkeys.handle(VK_LMENU, true, false, true, true, false, false);
        assert(!d.swallow && !d.trigger);
        // Release resets latch
        d = hotkeys.handle(VK_LMENU, false, true, true, true, false, false);
        assert(!d.swallow && !d.trigger);
        d = hotkeys.handle(VK_LMENU, true, false, true, false, false, false);
        assert(!d.swallow && d.trigger);
        (void)hotkeys.handle(VK_LMENU, false, true, true, true, false, false);

        // AltGr (LControl + RAlt) MUST NOT trigger BossKey
        d = hotkeys.handle(VK_RMENU, true, false, true, false, false, false);
        assert(!d.swallow && !d.trigger);

        // Right Ctrl + Right Alt chord MUST trigger
        d = hotkeys.handle(VK_RMENU, true, false, false, false, true, false);
        assert(!d.swallow && d.trigger);
        (void)hotkeys.handle(VK_RMENU, false, true, false, false, true, true);

        // Either press order works, with a fresh trigger after release.
        d = hotkeys.handle(VK_RCONTROL, true, false, false, false, false, true);
        assert(!d.swallow && d.trigger);
        (void)hotkeys.handle(VK_RCONTROL, false, true, false, false, true, true);
        d = hotkeys.handle(VK_LCONTROL, true, false, false, true, false, false);
        assert(!d.swallow && d.trigger);

        KBDLLHOOKSTRUCT injected{};
        injected.vkCode = VK_PAUSE;
        injected.flags = LLKHF_INJECTED;
        d = hotkeys.handle_hook_event(WM_KEYDOWN, injected);
        assert(!d.swallow && !d.trigger);
    }

    // 2. Bundled boss cover resolution from repo tree
    {
        wchar_t exe_buf[MAX_PATH * 4]{};
        const DWORD len = GetModuleFileNameW(nullptr, exe_buf, static_cast<DWORD>(std::size(exe_buf)));
        assert(len > 0);
        const std::filesystem::path exe_path(std::wstring_view(exe_buf, len));
        const auto bundled = bosskey::win::resolve_bundled_boss_cover(exe_path);
        assert(!bundled.empty() && bundled.filename() == "cover_01.png" && std::filesystem::is_regular_file(bundled));

        const auto slot_img = bosskey::win::resolve_cover_image_for_monitor(
            L"C:\\nonexistent\\images\\boss_cover.png", exe_path, 0, 15);
        assert(!slot_img.empty() && slot_img.filename() == "cover_04.png");
        assert(std::filesystem::is_regular_file(slot_img));
    }

    // 3. Internal helper window classification & cover overlay prepare/hide
    {
        const HINSTANCE inst = GetModuleHandleW(nullptr);
        HWND self_wnd = CreateWindowExW(0, L"STATIC", L"BossTestSelf", WS_POPUP,
                                        10, 10, 120, 120, nullptr, nullptr, inst, nullptr);
        assert(self_wnd != nullptr);
        // Own-process windows are always treated as internal/protected from hiding.
        assert(bosskey::win::is_internal_helper_window(self_wnd));
        DestroyWindow(self_wnd);

        bosskey::win::BossCoverOverlay overlay;
        wchar_t exe_buf[MAX_PATH * 4]{};
        const DWORD len = GetModuleFileNameW(nullptr, exe_buf, static_cast<DWORD>(std::size(exe_buf)));
        const std::filesystem::path exe_path(std::wstring_view(exe_buf, len));
        if (!overlay.prepare(inst, L"", exe_path, true, 10) ||
            overlay.monitor_count() == 0 || overlay.is_active()) {
            std::cerr << "Could not prepare the hidden Boss Key cover.\n";
            return 1;
        }
        struct CoverWindows {
            const bosskey::win::BossCoverOverlay& overlay;
            std::size_t normal_noactivate = 0;
        } windows{overlay};
        EnumThreadWindows(GetCurrentThreadId(), [](HWND hwnd, LPARAM param) -> BOOL {
            auto& windows = *reinterpret_cast<CoverWindows*>(param);
            if (windows.overlay.owns(hwnd)) {
                const auto style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                if ((style & (WS_EX_TOPMOST | WS_EX_NOACTIVATE)) == WS_EX_NOACTIVATE) {
                    ++windows.normal_noactivate;
                }
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&windows));
        if (windows.normal_noactivate != overlay.monitor_count()) {
            std::cerr << "Boss Key covers must allow normal windows above them without taking focus.\n";
            return 1;
        }
        overlay.destroy();
    }

    // 4. Safe controller lifecycle without muting system audio
    {
        bosskey::win::BossAudioController audio;
        assert(!audio.has_saved());
        assert(audio.restore() == 0);

        bosskey::win::BossMediaController media;
        assert(media.paused_count() == 0);
        assert(media.restore_media() == 0);
        media.drain_and_stop();
        media.reset();
    }

    // 5. Unicode case-insensitive search (Ukrainian Cyrillic)
    {
        assert(bosskey::win::icontains_utf8("Блокнот (Notepad)", "блокнот"));
        assert(bosskey::win::icontains_utf8("Провідник Windows", "ПРОВІДНИК"));
        assert(!bosskey::win::icontains_utf8("Провідник Windows", "калькулятор"));
        assert(bosskey::win::icontains_unicode(L"Калькулятор Windows", L"КАЛЬКУЛЯТОР"));
    }

    // 6. TrayMenuLayout & tray_menu_placement
    {
        using Item = bosskey::ui::win::TrayMenuItem;
        const std::vector<Item> items = {
            Item::action(1, L"Налаштування", true),
            Item::separator(),
            Item::action(2, L"Вимкнено", false),
            Item::check(3, L"Прапорець", true, true),
        };
        const auto layout = bosskey::ui::win::TrayMenuLayout::compute(items, 180.0f);
        assert(layout.slots.size() == 4);
        assert(layout.first_selectable() == 0);
        assert(layout.last_selectable() == 3);
        assert(layout.step_selection(0, 1) == 3);  // skips separator and disabled
        assert(layout.step_selection(3, 1) == 0);  // wraps around
        assert(layout.step_selection(0, -1) == 3); // reverse wrap

        const float mid_row0 = (layout.slots[0].top + layout.slots[0].bottom) * 0.5f;
        const float mid_sep = (layout.slots[1].top + layout.slots[1].bottom) * 0.5f;
        const float mid_dis = (layout.slots[2].top + layout.slots[2].bottom) * 0.5f;
        assert(layout.hit_test(layout.card_x + 20.0f, mid_row0) == 0);
        assert(layout.hit_test(layout.card_x + 20.0f, mid_sep) == -1);
        assert(layout.hit_test(layout.card_x + 20.0f, mid_dis) == -1);

        const RECT work{0, 0, 1920, 1040};
        const auto tl = bosskey::ui::win::tray_menu_placement(POINT{0, 0}, work, 300, 150);
        assert(tl.x >= 4 && tl.y >= 4);
        const auto br = bosskey::ui::win::tray_menu_placement(POINT{1919, 1039}, work, 300, 150);
        assert(br.x + 300 <= 1916 && br.y + 150 <= 1036);
        const auto tr = bosskey::ui::win::tray_menu_placement(POINT{1919, 10}, work, 300, 150);
        assert(tr.x + 300 <= 1916 && tr.y >= 4);
        const auto bl = bosskey::ui::win::tray_menu_placement(POINT{10, 1039}, work, 300, 150);
        assert(bl.x >= 4 && bl.y + 150 <= 1036);
    }

    std::cout << "ALL BOSS KEY WINDOWS TESTS PASSED.\n";
    return 0;
}

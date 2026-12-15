#pragma once
#ifndef _WIN32
#error "bosskey/windows/win_utils.hpp is Windows-only"
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <bit>
#include <string>
#include <string_view>

namespace bosskey::win {

[[nodiscard]] inline std::wstring to_wide(std::string_view text) {
    if (text.empty()) return {};
    const int len = static_cast<int>(text.size());
    const int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), len, nullptr, 0);
    if (count <= 0) return {};
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), len, result.data(), count);
    return result;
}

[[nodiscard]] inline std::string to_utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
    if (count <= 0) return {};
    std::string result(static_cast<std::size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), count, nullptr, nullptr);
    return result;
}

[[nodiscard]] inline bool icontains_unicode(std::wstring_view haystack, std::wstring_view needle) noexcept {
    if (needle.empty()) return true;
    if (haystack.empty()) return false;
    return FindNLSStringEx(
        LOCALE_NAME_USER_DEFAULT,
        FIND_FROMSTART | NORM_IGNORECASE,
        haystack.data(), static_cast<int>(haystack.size()),
        needle.data(), static_cast<int>(needle.size()),
        nullptr, nullptr, nullptr, 0) >= 0;
}

[[nodiscard]] inline bool icontains_utf8(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    if (haystack.empty()) return false;
    return icontains_unicode(to_wide(haystack), to_wide(needle));
}

[[nodiscard]] inline UINT query_monitor_dpi(HMONITOR monitor, HWND anchor = nullptr) noexcept {
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static const GetDpiForMonitorFn get_dpi_for_monitor = []() -> GetDpiForMonitorFn {
        if (const HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
            return std::bit_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor"));
        }
        return nullptr;
    }();

    if (monitor && get_dpi_for_monitor) {
        UINT dx = 0;
        UINT dy = 0;
        if (SUCCEEDED(get_dpi_for_monitor(monitor, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dx > 0) {
            return dx;
        }
    }
    if (anchor && IsWindow(anchor)) {
        const UINT dpi = GetDpiForWindow(anchor);
        if (dpi > 0) return dpi;
    }
    return 96;
}

inline bool activate_window_foreground(HWND window, HWND anchor = nullptr,
                                       bool raise_to_top = false) noexcept {
    if (!window || !IsWindow(window)) return false;
    if (raise_to_top) {
        SetWindowPos(window, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (GetForegroundWindow() == window) return true;

    const HWND current_fg = GetForegroundWindow();
    if (SetForegroundWindow(window) && GetForegroundWindow() == window) {
        SetActiveWindow(window);
        SetFocus(window);
        return true;
    }

    auto try_attach_activate = [&](HWND attach_target) noexcept -> bool {
        if (!attach_target || !IsWindow(attach_target) || IsHungAppWindow(attach_target)) {
            return false;
        }
        const DWORD current_tid = GetCurrentThreadId();
        const DWORD fg_tid = GetWindowThreadProcessId(attach_target, nullptr);
        if (!fg_tid || fg_tid == current_tid) {
            return false;
        }
        // Probe target responsiveness briefly before AttachThreadInput so a stalling/fullscreen
        // game thread can never freeze BossKey's UI thread during panic activation.
        DWORD_PTR probe = 0;
        if (SendMessageTimeoutW(attach_target, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 40, &probe) == 0) {
            return false;
        }
        if (AttachThreadInput(current_tid, fg_tid, TRUE)) {
            (void)AllowSetForegroundWindow(ASFW_ANY);
            BringWindowToTop(window);
            (void)SetForegroundWindow(window);
            SetActiveWindow(window);
            SetFocus(window);
            AttachThreadInput(current_tid, fg_tid, FALSE);
        }
        return GetForegroundWindow() == window;
    };

    if (try_attach_activate(current_fg)) {
        return true;
    }
    if (anchor && anchor != current_fg) {
        (void)try_attach_activate(anchor);
    }
    return GetForegroundWindow() == window;
}

inline void restore_window_foreground(HWND target) noexcept {
    if (!target || !IsWindow(target) || !IsWindowVisible(target) || IsHungAppWindow(target)) return;
    if (GetForegroundWindow() == target) return;
    const HWND current_fg = GetForegroundWindow();
    if (current_fg && IsHungAppWindow(current_fg)) {
        (void)SetForegroundWindow(target);
        return;
    }
    const DWORD current_tid = GetCurrentThreadId();
    const DWORD target_tid = GetWindowThreadProcessId(target, nullptr);
    const bool attached = (target_tid && target_tid != current_tid)
        ? (AttachThreadInput(current_tid, target_tid, TRUE) != FALSE)
        : false;
    BringWindowToTop(target);
    (void)SetForegroundWindow(target);
    SetFocus(target);
    if (attached) {
        AttachThreadInput(current_tid, target_tid, FALSE);
    }
}

} // namespace bosskey::win

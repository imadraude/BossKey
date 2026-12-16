#pragma once
#ifndef _WIN32
#error "bosskey/windows/boss_windows.hpp is Windows-only"
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "bosskey/boss_key.hpp"
#include "bosskey/windows/boss_audio.hpp"
#include "bosskey/windows/boss_cover.hpp"
#include "bosskey/windows/boss_freeze.hpp"
#include "bosskey/windows/boss_media.hpp"
#include "bosskey/windows/boss_perf.hpp"
#include "bosskey/windows/win_utils.hpp"
#include <windows.h>
#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bosskey::win {

namespace win_detail {

[[nodiscard]] inline std::wstring get_window_class(HWND hwnd) {
    wchar_t buf[256]{};
    const int n = GetClassNameW(hwnd, buf, static_cast<int>(std::size(buf)));
    return n > 0 ? std::wstring(buf, static_cast<std::size_t>(n)) : std::wstring{};
}

[[nodiscard]] inline std::wstring get_window_title(HWND hwnd) {
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return {};
    std::wstring buf(static_cast<std::size_t>(len) + 1, L'\0');
    const int actual = GetWindowTextW(hwnd, buf.data(), len + 1);
    if (actual <= 0) return {};
    buf.resize(static_cast<std::size_t>(actual));
    return buf;
}

[[nodiscard]] inline std::string get_process_filename(DWORD pid) {
    if (!pid) return {};
    const HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return {};
    wchar_t path[MAX_PATH * 4]{};
    DWORD size = static_cast<DWORD>(std::size(path));
    std::string name;
    if (QueryFullProcessImageNameW(proc, 0, path, &size) && size > 0) {
        name = bosskey::win::to_utf8(
            std::filesystem::path(std::wstring_view(path, size)).filename().wstring());
    }
    CloseHandle(proc);
    return name;
}

[[nodiscard]] inline std::uint64_t current_system_filetime() noexcept {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) |
           static_cast<std::uint64_t>(ft.dwLowDateTime);
}

[[nodiscard]] inline std::uint64_t get_process_creation_time(DWORD pid) noexcept {
    if (!pid) return 0;
    const HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return 0;
    FILETIME create{}, exit_ft{}, kernel{}, user{};
    std::uint64_t result = 0;
    if (GetProcessTimes(proc, &create, &exit_ft, &kernel, &user)) {
        result = (static_cast<std::uint64_t>(create.dwHighDateTime) << 32) |
                 static_cast<std::uint64_t>(create.dwLowDateTime);
    }
    CloseHandle(proc);
    return result;
}

[[nodiscard]] inline bool is_shell_class(std::wstring_view cls) noexcept {
    return cls == L"Shell_TrayWnd" ||
           cls == L"Shell_SecondaryTrayWnd" ||
           cls == L"Progman" ||
           cls == L"WorkerW";
}

using cover_detail::is_dwm_cloaked;

[[nodiscard]] inline bool client_fills_monitor(HWND hwnd) noexcept {
    RECT client{};
    if (!GetClientRect(hwnd, &client)) return false;
    POINT origin{client.left, client.top};
    if (!ClientToScreen(hwnd, &origin)) return false;

    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL), &monitor)) return false;
    const RECT& bounds = monitor.rcMonitor;
    return origin.x <= bounds.left && origin.y <= bounds.top &&
        origin.x + client.right - client.left >= bounds.right &&
        origin.y + client.bottom - client.top >= bounds.bottom;
}

} // namespace win_detail

[[nodiscard]] inline bool is_shell_window(HWND hwnd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return false;
    return win_detail::is_shell_class(win_detail::get_window_class(hwnd));
}

[[nodiscard]] inline bool is_internal_helper_window(HWND hwnd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return true;

    DWORD pid = 0;
    (void)GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) return true;

    const std::wstring cls = win_detail::get_window_class(hwnd);
    const std::wstring title = win_detail::get_window_title(hwnd);

    if (win_detail::is_shell_class(cls)) return true;
    if (cls == L"Chrome_RenderWidgetHostHWND" ||
        cls.find(L"Intermediate D3D Window") != std::wstring::npos) {
        return true;
    }

    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (title.empty() || (style & WS_CHILD) != 0) {
        return true;
    }

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc) || (rc.right - rc.left) <= 10 || (rc.bottom - rc.top) <= 10) {
        return true;
    }
    return false;
}

struct RunningCoverCandidate {
    HWND hwnd = nullptr;
    std::string process;
    std::string title;
    std::string window_class;
    std::string selector;
};

[[nodiscard]] inline std::vector<RunningCoverCandidate> enumerate_cover_candidates(bool include_self = false) {
    struct EnumCtx {
        DWORD self_pid = GetCurrentProcessId();
        bool include_self = false;
        std::unordered_set<std::string> seen;
        std::vector<RunningCoverCandidate> out;
    } ctx;
    ctx.include_self = include_self;

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<EnumCtx*>(lp);
        if (!IsWindowVisible(hwnd)) return TRUE;

        const std::wstring title_w = win_detail::get_window_title(hwnd);
        if (title_w.empty()) return TRUE;

        const std::wstring cls_w = win_detail::get_window_class(hwnd);
        if (win_detail::is_shell_class(cls_w)) return TRUE;

        DWORD pid = 0;
        (void)GetWindowThreadProcessId(hwnd, &pid);
        if (!pid || (!c->include_self && pid == c->self_pid)) return TRUE;

        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if ((ex & WS_EX_TOOLWINDOW) != 0 && (ex & WS_EX_APPWINDOW) == 0) return TRUE;
        if (GetWindow(hwnd, GW_OWNER) != nullptr && (ex & WS_EX_APPWINDOW) == 0) return TRUE;
        if (win_detail::is_dwm_cloaked(hwnd)) return TRUE;

        const std::string proc = win_detail::get_process_filename(pid);
        if (proc.empty()) return TRUE;
        const std::string proc_lower = bosskey::boss_key::ascii_lower(proc);
        if (proc_lower == "textinputhost.exe" || proc_lower == "shellexperiencehost.exe") {
            return TRUE;
        }

        const std::string title = bosskey::win::to_utf8(title_w);
        const std::string dedup = proc_lower + "|" + bosskey::boss_key::ascii_lower(title);
        if (!c->seen.insert(dedup).second) return TRUE;

        c->out.push_back(RunningCoverCandidate{
            hwnd,
            proc,
            title,
            bosskey::win::to_utf8(cls_w),
            "ahk_exe " + proc
        });
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    return ctx.out;
}

class BossWindowManager {
public:
    struct HiddenEntry {
        HWND hwnd = nullptr;
        DWORD pid = 0;
        std::uint64_t process_creation_time = 0;
        int min_max = 0; // -1 minimized, 0 normal, 1 maximized
        bool restore_requested = false;
        int mismatch_checks = 0;
    };

    void begin(HWND active_hwnd) noexcept {
        entries_.clear();
        captured_.clear();
        uipi_blocked_count_ = 0;
        had_fullscreen_target_ = false;
        target_hwnd_ = nullptr;
        target_pid_ = 0;
        target_created_ = 0;
        if (!active_hwnd || !IsWindow(active_hwnd) || is_shell_window(active_hwnd) ||
            cover_detail::is_shell_desktop_or_tray(active_hwnd)) return;
        target_hwnd_ = active_hwnd;
        (void)GetWindowThreadProcessId(active_hwnd, &target_pid_);
        target_created_ = win_detail::get_process_creation_time(target_pid_);
    }

    [[nodiscard]] bool target_matches() const noexcept {
        return target_pid_ && target_created_ &&
               win_detail::get_process_creation_time(target_pid_) == target_created_;
    }

    [[nodiscard]] std::uint64_t target_created() const noexcept { return target_created_; }

    void hide_active_process(HWND active_hwnd) {
        if (!active_hwnd || active_hwnd != target_hwnd_ || !IsWindow(active_hwnd) || is_shell_window(active_hwnd)) {
            return;
        }

        DWORD pid = 0;
        (void)GetWindowThreadProcessId(active_hwnd, &pid);
        if (pid != target_pid_ || pid == GetCurrentProcessId() || !target_matches()) {
            if (pid == target_pid_ && pid != GetCurrentProcessId()) ++uipi_blocked_count_;
            return;
        }

        hide_window(active_hwnd, true);
        if (const HWND root_owner = GetAncestor(active_hwnd, GA_ROOTOWNER);
            root_owner && root_owner != active_hwnd && !is_shell_window(root_owner)) {
            hide_window(root_owner, false);
        }

        struct PidCtx {
            BossWindowManager* self = nullptr;
            DWORD pid = 0;
            HWND primary_hwnd = nullptr;
        } ctx{this, pid, active_hwnd};

        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<PidCtx*>(lp);
            DWORD wpid = 0;
            (void)GetWindowThreadProcessId(hwnd, &wpid);
            if (wpid == c->pid) {
                c->self->hide_window(hwnd, hwnd == c->primary_hwnd);
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));
    }

    bool hide_window(HWND hwnd, bool is_primary_target = false) {
        if (!hwnd || captured_.contains(hwnd) || !IsWindow(hwnd) || is_shell_window(hwnd)) {
            return false;
        }
        if (!IsWindowVisible(hwnd) || !is_hideable_target_window(hwnd, is_primary_target)) {
            return false;
        }

        DWORD pid = 0;
        (void)GetWindowThreadProcessId(hwnd, &pid);
        if (pid == GetCurrentProcessId()) {
            return false;
        }

        const auto creation = win_detail::get_process_creation_time(pid);
        if (!creation || (pid == target_pid_ && creation != target_created_)) {
            ++uipi_blocked_count_;
            return false;
        }
        const int min_max = IsIconic(hwnd) ? -1 : (IsZoomed(hwnd) ? 1 : 0);
        // A fullscreen game can retain the display while a desktop cover is raised.
        // Request a minimize before hiding it and retain its original restore state.
        const bool is_fullscreen = is_primary_target && min_max != -1 &&
            win_detail::client_fills_monitor(hwnd);
        if (is_fullscreen) {
            had_fullscreen_target_ = true;
        }
        const bool minimize_requested = is_fullscreen && ShowWindowAsync(hwnd, SW_MINIMIZE);
        SetLastError(ERROR_SUCCESS);
        const bool hide_requested = ShowWindowAsync(hwnd, SW_HIDE) != FALSE;
        if (!hide_requested && GetLastError() == ERROR_ACCESS_DENIED) {
            ++uipi_blocked_count_;
        }
        if (hide_requested || minimize_requested) {
            captured_.insert(hwnd);
            entries_.push_back(HiddenEntry{
                hwnd, pid, creation, min_max, false, 0
            });
            return true;
        }
        return false;
    }

    bool hide_if_target(HWND hwnd) {
        if (!hwnd || !target_pid_ || target_pid_ == GetCurrentProcessId()) return false;
        if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) return false;
        DWORD wpid = 0;
        (void)GetWindowThreadProcessId(hwnd, &wpid);
        if (wpid != target_pid_ || !target_matches()) return false;
        if (captured_.contains(hwnd)) {
            (void)ShowWindowAsync(hwnd, SW_HIDE);
            return false;
        }
        return hide_window(hwnd, hwnd == target_hwnd_);
    }

    bool enforce_hidden() {
        const std::size_t before = entries_.size();
        for (const auto& entry : entries_) {
            if (is_original_window(entry) && IsWindowVisible(entry.hwnd)) {
                (void)ShowWindowAsync(entry.hwnd, SW_HIDE);
            }
        }
        if (target_pid_ != GetCurrentProcessId() && target_matches()) {
            struct PidCtx {
                BossWindowManager* self = nullptr;
                DWORD pid = 0;
                HWND primary_hwnd = nullptr;
            } ctx{this, target_pid_, target_hwnd_};

            EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
                auto* c = reinterpret_cast<PidCtx*>(lp);
                DWORD wpid = 0;
                (void)GetWindowThreadProcessId(hwnd, &wpid);
                if (wpid == c->pid && !c->self->captured_.contains(hwnd)) {
                    c->self->hide_window(hwnd, hwnd == c->primary_hwnd);
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&ctx));
        }
        return entries_.size() != before;
    }

    HWND activate_cover_app(std::string_view cover_apps_raw, HWND anchor = nullptr,
                            bool same_monitor = false) {
        const auto selectors = bosskey::boss_key::parse_cover_apps(
            bosskey::boss_key::trim_ascii(cover_apps_raw).empty()
                ? bosskey::boss_key::kDefaultCoverApps
                : cover_apps_raw);

        struct Candidate {
            HWND hwnd = nullptr;
            std::string process;
            std::string cls;
            std::string title;
        };
        std::vector<Candidate> visible;

        struct EnumCtx {
            const BossWindowManager* self = nullptr;
            std::vector<Candidate>* visible = nullptr;
        } ctx{this, &visible};

        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<EnumCtx*>(lp);
            if (!IsWindowVisible(hwnd)) return TRUE;
            if (c->self->captured_.contains(hwnd) || is_internal_helper_window(hwnd)) return TRUE;
            DWORD pid = 0;
            (void)GetWindowThreadProcessId(hwnd, &pid);
            if (!pid || pid == GetCurrentProcessId() ||
                (c->self->target_pid_ != 0 && pid == c->self->target_pid_)) {
                return TRUE;
            }
            const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if ((ex & WS_EX_TOOLWINDOW) != 0 && (ex & WS_EX_APPWINDOW) == 0) return TRUE;
            if (GetWindow(hwnd, GW_OWNER) != nullptr && (ex & WS_EX_APPWINDOW) == 0) return TRUE;
            if (win_detail::is_dwm_cloaked(hwnd)) return TRUE;

            const std::string proc = win_detail::get_process_filename(pid);
            const std::string cls = bosskey::win::to_utf8(win_detail::get_window_class(hwnd));
            const std::string title = bosskey::win::to_utf8(win_detail::get_window_title(hwnd));
            c->visible->push_back(Candidate{hwnd, proc, cls, title});
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));

        for (const auto& selector : selectors) {
            for (const auto& cand : visible) {
                if (bosskey::boss_key::selector_matches_window(selector, cand.process, cand.cls, cand.title)) {
                    if (same_monitor && anchor &&
                        MonitorFromWindow(anchor, MONITOR_DEFAULTTONEAREST) !=
                        MonitorFromWindow(cand.hwnd, MONITOR_DEFAULTTONEAREST)) continue;
                    DWORD pid = 0;
                    GetWindowThreadProcessId(cand.hwnd, &pid);
                    const auto creation = win_detail::get_process_creation_time(pid);
                    if (!creation || is_shell_window(cand.hwnd)) continue;
                    const int prior = IsIconic(cand.hwnd) ? -1 : (IsZoomed(cand.hwnd) ? 1 : 0);
                    if (bosskey::win::activate_window_foreground(cand.hwnd, anchor, true) &&
                        ShowWindowAsync(cand.hwnd, SW_SHOWMAXIMIZED)) {
                        cover_app_ = {cand.hwnd, pid, creation, prior};
                        return cand.hwnd;
                    }
                }
            }
        }
        return nullptr;
    }

    int confirm_restore(bool accept_any_visible = false) noexcept {
        HWND focus = nullptr;
        int count = 0;
        std::erase_if(entries_, [&](HiddenEntry& entry) {
            const auto identity = identify(entry);
            if (identity == Identity::unknown) return false;
            if (identity == Identity::replaced) {
                captured_.erase(entry.hwnd);
                return true;
            }
            if (!entry.restore_requested || !IsWindowVisible(entry.hwnd)) return false;
            const int current = IsIconic(entry.hwnd) ? -1 : (IsZoomed(entry.hwnd) ? 1 : 0);
            if (current != entry.min_max) {
                if (!accept_any_visible && entry.mismatch_checks < 2) {
                    ++entry.mismatch_checks;
                    (void)ShowWindowAsync(entry.hwnd, restore_command_for(entry));
                    return false;
                }
            }
            if (entry.hwnd == target_hwnd_) {
                if (current != -1) focus = entry.hwnd;
                target_hwnd_ = nullptr;
            }
            captured_.erase(entry.hwnd);
            ++count;
            return true;
        });
        if (entries_.empty()) clear();
        if (focus) (void)bosskey::win::activate_window_foreground(focus, nullptr, true);
        return count;
    }

    int force_restore() noexcept {
        // Leave a user's manual resize or minimize alone.
        const auto work = std::exchange(cover_app_, {});
        if (work.hwnd && work.min_max != 1 && is_original_window(work) &&
            IsWindowVisible(work.hwnd) && IsZoomed(work.hwnd) && !IsIconic(work.hwnd)) {
            (void)ShowWindowAsync(work.hwnd, work.min_max == -1 ? SW_SHOWMINNOACTIVE : SW_SHOWNOACTIVATE);
        }
        const int confirmed = confirm_restore(true);
        for (auto& entry : entries_) {
            if (!is_original_window(entry)) continue;
            if (ShowWindowAsync(entry.hwnd, restore_command_for(entry))) {
                entry.restore_requested = true;
            }
        }
        return confirmed;
    }

    // Recovered windows need the same asynchronous confirmation as live ones.
    void adopt_for_restore(const HiddenEntry& entry) {
        if (pending_window(entry) &&
            captured_.insert(entry.hwnd).second) {
            entries_.push_back(entry);
        }
    }

    void clear() noexcept {
        entries_.clear();
        captured_.clear();
        uipi_blocked_count_ = 0;
        had_fullscreen_target_ = false;
        target_hwnd_ = nullptr;
        target_pid_ = 0;
    }

    [[nodiscard]] const std::vector<HiddenEntry>& entries() const noexcept { return entries_; }
    [[nodiscard]] HWND target_hwnd() const noexcept { return target_hwnd_; }
    [[nodiscard]] DWORD target_pid() const noexcept { return target_pid_; }
    [[nodiscard]] std::size_t captured_count() const noexcept { return entries_.size(); }
    [[nodiscard]] int uipi_blocked_count() const noexcept { return uipi_blocked_count_; }
    [[nodiscard]] bool had_fullscreen_target() const noexcept { return had_fullscreen_target_; }

    [[nodiscard]] bool all_captured_hidden() const noexcept {
        bool any_original = false;
        for (const auto& entry : entries_) {
            const auto identity = identify(entry);
            if (identity == Identity::unknown) return false;
            if (identity == Identity::replaced) continue;
            any_original = true;
            if (IsWindowVisible(entry.hwnd)) return false;
        }
        return any_original;
    }

    enum class Identity { original, unknown, replaced };

    [[nodiscard]] static Identity identify(const HiddenEntry& entry) noexcept {
        DWORD pid = 0;
        if (!GetWindowThreadProcessId(entry.hwnd, &pid) || pid != entry.pid) return Identity::replaced;
        const auto ct = win_detail::get_process_creation_time(pid);
        if (!ct || !entry.process_creation_time) return Identity::unknown;
        return ct == entry.process_creation_time ? Identity::original : Identity::replaced;
    }

    [[nodiscard]] static bool is_original_window(const HiddenEntry& entry) noexcept {
        return identify(entry) == Identity::original;
    }

    [[nodiscard]] static bool pending_window(const HiddenEntry& entry) noexcept {
        return identify(entry) != Identity::replaced && !IsWindowVisible(entry.hwnd);
    }

private:
    [[nodiscard]] static int restore_command_for(const HiddenEntry& entry) noexcept {
        if (entry.min_max == -1) return SW_SHOWMINNOACTIVE;
        if (entry.min_max == 1) return SW_SHOWMAXIMIZED;
        if (IsIconic(entry.hwnd) || IsZoomed(entry.hwnd)) return SW_RESTORE;
        return SW_SHOWNOACTIVATE;
    }
    [[nodiscard]] static bool is_hideable_target_window(HWND hwnd, bool is_primary_target) noexcept {
        if (!hwnd || !IsWindow(hwnd)) return false;

        DWORD pid = 0;
        (void)GetWindowThreadProcessId(hwnd, &pid);
        if (pid == GetCurrentProcessId()) return false;

        const std::wstring cls = win_detail::get_window_class(hwnd);
        if (win_detail::is_shell_class(cls)) return false;
        if (cls == L"Chrome_RenderWidgetHostHWND" ||
            cls.find(L"Intermediate D3D Window") != std::wstring::npos) {
            return false;
        }

        const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        if ((style & WS_CHILD) != 0) return false;

        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (!is_primary_target && (ex & WS_EX_APPWINDOW) == 0) {
            if ((ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT)) != 0 &&
                win_detail::get_window_title(hwnd).empty()) {
                return false;
            }
        }

        RECT rc{};
        if (!GetWindowRect(hwnd, &rc) || (rc.right - rc.left) <= 10 || (rc.bottom - rc.top) <= 10) {
            return false;
        }
        return true;
    }

    std::vector<HiddenEntry> entries_;
    std::unordered_set<HWND> captured_;
    int uipi_blocked_count_ = 0;
    bool had_fullscreen_target_ = false;
    HWND target_hwnd_ = nullptr;
    DWORD target_pid_ = 0;
    std::uint64_t target_created_ = 0;
    HiddenEntry cover_app_{};
};

class BossKeyController {
public:
    struct TransitionResult {
        bool toggled = false;
        bool now_active = false;
        bool session_busy = false;
        bool cover_failed = false;
        bool pause_failed = false;
        bool window_restore_pending = false;
        int audio_failures = 0;
        int freeze_failures = 0;
        int restored_count = 0;
        int uipi_blocked = 0;
    };

    struct RecoveryResult {
        bool had_state = false;
        bool session_busy = false;
        int restored_windows = 0;
        int audio_restored_attempted = 0;
        int audio_failures = 0;
        int frozen_restored_attempted = 0;
        int freeze_failures = 0;
    };

    void set_config(bosskey::boss_key::BossKeyConfig cfg) { config_ = std::move(cfg); }
    [[nodiscard]] const bosskey::boss_key::BossKeyConfig& config() const noexcept { return config_; }

    void set_recovery_path(std::filesystem::path path) {
        recovery_path_ = std::move(path);
        recovery_loaded_ = false;
        preserve_original_ = false;
    }

    [[nodiscard]] bool recovery_error() const noexcept { return recovery_error_; }

    void set_audio_notify_window(HWND hwnd, UINT msg) noexcept {
        audio_.set_notify_window(hwnd, msg);
    }

    void on_device_change() {
        if (active() && config_.mute_audio) audio_.mute_async();
    }

    void on_audio_operation_done() noexcept {
        sync_recovery_file();
        release_session();
    }

    [[nodiscard]] bool active() const noexcept { return guard_.active(); }
    [[nodiscard]] bool capture_error() const noexcept {
        return (cover_.is_active() && cover_.affinity_error()) || indicator_.affinity_error();
    }
    [[nodiscard]] bool display_error() const noexcept {
        return active() && (cover_retry_ || (cover_.is_active() && cover_.display_error()));
    }
    [[nodiscard]] bool cover_active() const noexcept { return cover_.is_active(); }
    [[nodiscard]] HWND primary_cover_hwnd() const noexcept { return cover_.primary_hwnd(); }
    [[nodiscard]] DWORD target_pid() const noexcept { return windows_.target_pid(); }
    [[nodiscard]] bool has_frozen_process() const noexcept { return freezer_.has_frozen(); }
    [[nodiscard]] BossProcessFreezer::FreezeMethod last_freeze_method() const noexcept {
        return freezer_.last_freeze_method();
    }
    [[nodiscard]] bool has_pending_recovery() const noexcept {
        return !recovered_windows_.empty() || !recovered_audio_ids_.empty() || !recovered_frozen_.empty() ||
               (!active() && (windows_.captured_count() != 0 || freezer_.has_frozen() || audio_.has_saved()));
    }

    [[nodiscard]] bool owns_window(HWND hwnd) const noexcept {
        return cover_.owns(hwnd) || indicator_.hwnd() == hwnd;
    }

    void set_rotation_path(const std::filesystem::path& path) { cover_.set_rotation_path(path); }

    void prepare_cover(HINSTANCE instance, bool allow_capture) {
        if (config_.cover_mode == bosskey::boss_key::CoverMode::image_only ||
            config_.cover_mode == bosskey::boss_key::CoverMode::hybrid) {
            (void)cover_.prepare(instance, config_.image_path(),
                                 allow_capture, config_.cover_style, config_.live_scene);
        }
    }

    void invalidate_cover() noexcept {
        cover_.destroy();
    }

    void set_capture_allowed(bool allow_capture) noexcept {
        cover_.set_capture_allowed(allow_capture);
        indicator_.set_capture_allowed(allow_capture);
    }

    void on_display_change(HINSTANCE instance, bool allow_capture = false) {
        cover_.on_display_change(instance);
        if (indicator_.visible()) {
            indicator_.show(instance, allow_capture);
        }
    }

    void note_shell_interaction(ULONGLONG tick = 0) noexcept {
        if (!guard_.active()) return;
        const ULONGLONG now = tick != 0 ? tick : GetTickCount64();
        if (now > last_shell_interaction_tick_) {
            last_shell_interaction_tick_ = now;
        }
    }

    [[nodiscard]] bool is_past_activation_settle() const noexcept {
        if (!guard_.active() || activation_tick_ == 0) return false;
        const ULONGLONG now = GetTickCount64();
        return now >= activation_tick_ && (now - activation_tick_) >= 350u;
    }

    void settle_active(HINSTANCE instance, bool allow_capture,
                       bool suppress_cover_raise = false, bool force_raise = true) {
        if (!guard_.active()) return;
        if (hybrid_window_ && !cover_.is_active()) {
            DWORD pid = 0;
            if (!GetWindowThreadProcessId(hybrid_window_, &pid) || pid != hybrid_pid_ ||
                !IsWindowVisible(hybrid_window_) || win_detail::is_dwm_cloaked(hybrid_window_) ||
                (is_past_activation_settle() && (IsIconic(hybrid_window_) ||
                    MonitorFromWindow(hybrid_window_, MONITOR_DEFAULTTONULL) != hybrid_monitor_))) {
                hybrid_window_ = nullptr;
                cover_retry_ = true;
            }
        }
        if (cover_retry_) {
            cover_retry_ = !cover_.show(instance, config_.image_path(), allow_capture,
                                       config_.cover_style, config_.live_scene);
        }
        bool recovery_dirty = windows_.enforce_hidden();
        if (recovery_error_ && recovery_loaded_ && !preserve_original_ &&
            GetTickCount64() - last_retry_ms_ >= 2000) {
            last_retry_ms_ = GetTickCount64();
            recovery_dirty = true;
        }
        if (try_freeze_target(true)) {
            recovery_dirty = true;
        }
        if (recovery_dirty) {
            sync_recovery_file();
        }
        if (const HWND fg = GetForegroundWindow()) {
            if (windows_.hide_if_target(fg)) {
                sync_recovery_file();
            } else if (!cover_detail::is_shell_ui_window(fg)) {
                (void)try_authorize_foreground(fg, false);
            }
        }
        if (cover_.is_active()) {
            cover_.ensure_monitor_geometry(instance);
            if (!suppress_cover_raise) {
                cover_.sync_zorder_for_allowed(allowed_pids_, GetForegroundWindow());
                ensure_live_cover_keyboard_focus(force_raise && !is_past_activation_settle());
                if (indicator_.visible()) {
                    indicator_.show(instance, allow_capture);
                }
                // DXGI and Explorer may settle after the first focus change. Bound retries
                // to the transition and stop touching the shell once another app takes focus.
                const HWND primary = cover_.primary_hwnd();
                if (fullscreen_transition_ && primary && GetForegroundWindow() == primary &&
                    GetTickCount64() - activation_tick_ < 3000u) {
                    if (primary != notified_cover_) {
                        cover_detail::mark_window_fullscreen(primary, false);
                        notified_cover_ = primary;
                    }
                    if (const HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr)) {
                        (void)cover_detail::reveal_taskbar(bar, primary, cover_detail::taskbar_auto_hidden());
                    }
                }
            }
        }
    }

    void on_target_window_shown(HWND hwnd, HINSTANCE instance,
                                bool allow_capture, bool suppress_cover_raise = false) {
        if (!guard_.active()) return;
        if (windows_.hide_if_target(hwnd)) {
            sync_recovery_file();
        }
        if (cover_.is_active() && !suppress_cover_raise) {
            cover_.sync_zorder_for_allowed(allowed_pids_, GetForegroundWindow());
            if (indicator_.visible()) {
                indicator_.show(instance, allow_capture);
            }
        }
    }

    void on_foreground_changed(HWND hwnd, HINSTANCE instance,
                               bool allow_capture, bool suppress_cover_raise = false) {
        if (!guard_.active()) return;
        if (hwnd && windows_.hide_if_target(hwnd)) {
            sync_recovery_file();
            if (cover_.is_active() && !suppress_cover_raise) {
                cover_.sync_zorder_for_allowed(allowed_pids_, GetForegroundWindow());
                if (indicator_.visible()) {
                    indicator_.show(instance, allow_capture);
                }
            }
            return;
        }
        if (hwnd && cover_detail::is_shell_ui_window(hwnd)) {
            note_shell_interaction();
            if (cover_.is_active() && !suppress_cover_raise) {
                cover_.sync_zorder_for_allowed(allowed_pids_, GetForegroundWindow());
            }
            return;
        }
        if (hwnd) {
            (void)try_authorize_foreground(hwnd);
        }
        if (cover_.is_active() && !suppress_cover_raise) {
            cover_.sync_zorder_for_allowed(allowed_pids_, hwnd);
            ensure_live_cover_keyboard_focus(!is_past_activation_settle());
            if (indicator_.visible()) {
                indicator_.show(instance, allow_capture);
            }
        }
    }

    void on_window_restored(HWND hwnd, HINSTANCE instance,
                            bool allow_capture, bool suppress_cover_raise = false) {
        if (!guard_.active() || !hwnd) return;
        if (windows_.hide_if_target(hwnd)) {
            sync_recovery_file();
            return;
        }
        if (try_authorize_foreground(hwnd) && cover_.is_active() && !suppress_cover_raise) {
            cover_.sync_zorder_for_allowed(allowed_pids_, hwnd);
            if (indicator_.visible()) {
                indicator_.show(instance, allow_capture);
            }
        }
    }

    bool settle_restore(bool accept_any_visible = false) noexcept {
        (void)windows_.confirm_restore(accept_any_visible);
        sync_recovery_file();
        release_session();
        return windows_.captured_count() != 0;
    }

    // Fail-closed crash recovery loader: inspects boss_recovery.ini on startup without
    // automatically revealing any hidden windows or unmuting audio until the user asks.
    RecoveryResult load_pending_recovery() {
        RecoveryResult result;
        if (recovery_path_.empty() || recovery_loaded_) {
            result.had_state = has_pending_recovery();
            return result;
        }
        const bool already_owned = static_cast<bool>(session_);
        if (!acquire_session()) {
            result.session_busy = true;
            return result;
        }

        std::error_code ec;
        const bool exists = std::filesystem::exists(recovery_path_, ec);
        if (ec || !exists) {
            recovery_error_ = static_cast<bool>(ec);
            recovery_loaded_ = !ec;
            if (!already_owned) release_session();
            return result;
        }

        bosskey::IniDocument doc;
        bool valid = doc.load(recovery_path_) && !doc.sections().empty();
        // Iterate actual keys, not a fixed-size prefix or an untrusted Count.
        auto inspect = [&](const char* name, char prefix, auto accept) {
            const auto section = doc.sections().find(name);
            if (section == doc.sections().end()) return;
            const int count = doc.get_int(name, "Count", -1);
            int found = 0;
            for (const auto& [key, value] : section->second) {
                if (key == "Count") continue;
                if (key.size() < 2 || key.front() != prefix) {
                    valid = false;
                    continue;
                }
                int index = -1;
                const auto end = key.data() + key.size();
                const auto parsed = std::from_chars(key.data() + 1, end, index);
                if (parsed.ec != std::errc{} || parsed.ptr != end || index < 0 ||
                    index >= count || !accept(value)) {
                    valid = false;
                    continue;
                }
                ++found;
            }
            if (found != count) valid = false;
        };
        inspect("Windows", 'W', [&](const std::string& raw) {
            BossWindowManager::HiddenEntry entry;
            if (!parse_recovery_window(raw, entry) || !entry.process_creation_time) return false;
            if (BossWindowManager::pending_window(entry))
                recovered_windows_.push_back(entry);
            return true;
        });
        inspect("Audio", 'A', [&](const std::string& raw) {
            auto id = bosskey::win::to_wide(raw);
            if (id.empty() || to_utf8(id) != raw) return false;
            if (std::ranges::find(recovered_audio_ids_, id) == recovered_audio_ids_.end())
                recovered_audio_ids_.push_back(std::move(id));
            return true;
        });
        inspect("Frozen", 'P', [&](const std::string& raw) {
            BossProcessFreezer::FrozenProcess entry;
            if (!parse_recovery_frozen(raw, entry) || !entry.process_creation_time) return false;
            if (BossProcessFreezer::may_still_exist(entry) &&
                std::ranges::none_of(recovered_frozen_, [&](const auto& f) { return f.pid == entry.pid; }))
                recovered_frozen_.push_back(entry);
            return true;
        });
        if (!doc.has_key("Windows", "Count") && !doc.has_key("Audio", "Count") &&
            !doc.has_key("Frozen", "Count")) valid = false;
        preserve_original_ = !valid;
        recovery_error_ = !valid;
        recovery_loaded_ = true;
        result.had_state = has_pending_recovery();
        result.restored_windows = static_cast<int>(recovered_windows_.size());
        result.audio_restored_attempted = static_cast<int>(recovered_audio_ids_.size());
        result.frozen_restored_attempted = static_cast<int>(recovered_frozen_.size());
        if (!result.had_state && valid) clear_recovery_file();
        if (!already_owned) release_session();
        return result;
    }

    TransitionResult toggle(HINSTANCE instance, bool allow_capture, bool force = false,
                            HWND target_override = nullptr, bool allow_pause = true) {
        TransitionResult result;
        if (!guard_.try_begin_toggle(GetTickCount64(), force)) {
            result.now_active = guard_.active();
            return result;
        }
        if (!guard_.active() && windows_.captured_count() != 0 && settle_restore(true)) {
            guard_.end_toggle(false, GetTickCount64());
            result.window_restore_pending = true;
            return result;
        }
        if (!guard_.active() && !acquire_session()) {
            guard_.end_toggle(false, GetTickCount64());
            result.session_busy = true;
            return result;
        }
        if (!guard_.active() && !recovery_loaded_) (void)load_pending_recovery();
        result.toggled = true;
        if (guard_.active()) {
            const auto deact = deactivate_unlocked(false);
            result.now_active = false;
            result.audio_failures = deact.audio_failures;
            result.freeze_failures = deact.freeze_failures;
            result.window_restore_pending = deact.window_restore_pending;
        } else {
            const auto act = activate_unlocked(instance, allow_capture, target_override, allow_pause);
            result.now_active = true;
            result.audio_failures = act.audio_failures;
            result.uipi_blocked = act.uipi_blocked;
            result.cover_failed = act.cover_failed;
            result.pause_failed = act.pause_failed;
        }
        return result;
    }

    TransitionResult deactivate(bool is_exiting) {
        TransitionResult result;
        if (!guard_.active()) return result;
        if (!guard_.try_begin_toggle(GetTickCount64(), true)) return result;
        result = deactivate_unlocked(is_exiting);
        result.toggled = true;
        return result;
    }

    TransitionResult force_restore() {
        TransitionResult result;
        if (!acquire_session()) {
            result.session_busy = true;
            return result;
        }
        pending_freeze_ = false;
        freezer_.cancel_drain_probe();
        indicator_.hide();
        cover_.destroy();
        if (!recovery_loaded_) (void)load_pending_recovery();
        result.freeze_failures = freezer_.resume_all();
        result.freeze_failures += BossProcessFreezer::resume_recovered(recovered_frozen_);
        for (const auto& entry : recovered_windows_) windows_.adopt_for_restore(entry);
        recovered_windows_.clear();
        result.restored_count = windows_.force_restore();
        result.window_restore_pending = windows_.captured_count() != 0;
        audio_.restore_async(std::exchange(recovered_audio_ids_, {}));
        (void)media_.restore_media();
        reset_allowed_apps();
        guard_.reset_state(false);
        sync_recovery_file();
        release_session();
        result.toggled = true;
        result.now_active = false;
        return result;
    }

    // Fail-closed shutdown for Windows logoff/restart/shutdown: never exposes hidden
    // windows, never drops covers, never resumes paused media or unmutes active games.
    void shutdown_for_endsession() noexcept {
        pending_freeze_ = false;
        // Cancel queued restores before snapshotting. Keep window identities too,
        // in case Windows aborts sign-out after other applications have started exiting.
        audio_.stop_without_restore();
        media_.reset();
        if (session_ || has_pending_recovery()) sync_recovery_file();
        freezer_.thaw_job_entries();
        freezer_.reset();
        session_.reset();
    }

    void shutdown() noexcept {
        if (guard_.active()) {
            (void)deactivate_unlocked(true);
        } else {
            pending_freeze_ = false;
            indicator_.hide();
            cover_.hide();
            (void)freezer_.resume_all();
            (void)windows_.force_restore();
            if (audio_.has_saved() && acquire_session()) {
                audio_.restore_async();
            }
        }
        // A queued show is not confirmation. Keep unconfirmed entries across exit.
        const auto start = GetTickCount64();
        while (windows_.captured_count() != 0) {
            (void)windows_.confirm_restore(true);
            if (!windows_.captured_count() || GetTickCount64() - start >= 350) break;
            Sleep(10);
        }
        indicator_.destroy();
        cover_.destroy();
        media_.drain_and_stop();
        audio_.finish_pending();
        if (session_) sync_recovery_file();
        freezer_.thaw_job_entries();
        freezer_.reset();
        audio_.stop_without_restore();
        session_.reset();
    }

private:
    bool acquire_session() noexcept {
        if (session_) return true;
        const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, L"Local\\BossKeyActiveSession");
        if (!event) return false;
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(event);
            return false;
        }
        session_.reset(event);
        return true;
    }

    void release_session() noexcept {
        if (!active() && !audio_.has_saved() && !freezer_.has_frozen() &&
            windows_.captured_count() == 0) session_.reset();
    }

    void ensure_live_cover_keyboard_focus(bool initial_activation) noexcept {
        if (!guard_.active() || !cover_.is_active() || !cover_.is_live()) return;
        const HWND fg = GetForegroundWindow();
        if (cover_.owns(fg)) {
            if (GetFocus() != fg) SetFocus(fg);
            return;
        }
        if (cover_.has_yielded_window()) return;
        const HWND primary = cover_.primary_hwnd();
        if (!primary || !IsWindowVisible(primary)) return;

        // Remembered process permissions outlive the actual foreground window.
        // Only recover focus from an empty desktop, a minimized window or the
        // taskbar. Do not interrupt a work app, Start, Alt+Tab or a settings dialog.
        const bool returning = cover_.focus_return_pending();
        if (!initial_activation && !returning) return;
        if (fg && IsWindowVisible(fg) && !IsIconic(fg)) {
            if (cover_detail::is_shell_ui_window(fg)) {
                if (!returning || !cover_detail::is_taskbar_window(fg) ||
                    (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;
            } else if (!is_shell_window(fg) && (!initial_activation ||
                       !allowed_pids_.empty() || last_shell_interaction_tick_ != 0)) {
                return;
            }
        }
        if (GetForegroundWindow() != fg) return;
        (void)bosskey::win::activate_window_foreground(primary, fg, false);
        if (GetForegroundWindow() == primary) SetFocus(primary);
    }

    bool try_freeze_target(bool allow_freeze) {
        if (!pending_freeze_ || !config_.freeze_process()) {
            pending_freeze_ = false;
            return false;
        }
        const DWORD pid = windows_.target_pid();
        if (!pid || pid == GetCurrentProcessId() || windows_.captured_count() == 0) {
            pending_freeze_ = false;
            return false;
        }
        if (!allow_freeze) {
            return false;
        }
        if (!windows_.target_matches() || recovery_error_) {
            pending_freeze_ = false;
            freezer_.cancel_drain_probe();
            return false;
        }
        if (!windows_.all_captured_hidden()) {
            return false;
        }

        // Wait for the hidden app/game to finish processing focus-loss (WM_ACTIVATEAPP/WM_KILLFOCUS),
        // IME/TSF deactivation, and DXGI fullscreen teardown before suspending its threads.
        // The WM_NULL drain probe runs off the UI thread so BossKey's cover stays 100% responsive.
        const ULONGLONG now = GetTickCount64();
        const ULONGLONG elapsed = (activation_tick_ != 0 && now >= activation_tick_)
            ? (now - activation_tick_)
            : 0;
        const ULONGLONG min_grace_ms = windows_.had_fullscreen_target() ? 650u : 250u;
        constexpr ULONGLONG kMaxWaitMs = 1600u;
        if (elapsed < min_grace_ms) {
            return false;
        }
        if (windows_.had_fullscreen_target() && elapsed < 1200u) {
            if (const HWND target = windows_.target_hwnd(); target && IsWindow(target) && !IsIconic(target)) {
                return false;
            }
        }
        if (!freezer_.is_drain_ready() && elapsed < kMaxWaitMs) {
            return false;
        }

        if (const HWND fg = GetForegroundWindow()) {
            DWORD fg_pid = 0;
            (void)GetWindowThreadProcessId(fg, &fg_pid);
            if (fg_pid == pid && elapsed < kMaxWaitMs) {
                return false;
            }
        }

        pending_freeze_ = false;
        freezer_.cancel_drain_probe();
        const double t_susp0 = qpc_now_ms();
        bool recorded = false;
        const auto before_nt = [this, &recorded](BossProcessFreezer::FrozenProcess entry) {
            if (recovery_path_.empty() || !recovery_loaded_) return false;
            sync_recovery_file(&entry);
            recorded = !recovery_error_;
            return recorded;
        };
        const auto status = freezer_.suspend_process(pid, config_.cover_app, true,
                                                     windows_.target_created(), before_nt);
        const double susp_ms = qpc_now_ms() - t_susp0;
        const char* method_str =
            freezer_.last_freeze_method() == BossProcessFreezer::FreezeMethod::job_freeze
                ? "job"
                : (freezer_.last_freeze_method() == BossProcessFreezer::FreezeMethod::nt_suspend
                       ? "nt_suspend"
                       : "none");
        BossPerfLogger::instance().logf("FREEZE_DONE pid=%lu status=%d method=%s call=%.2fms",
                                        static_cast<unsigned long>(pid),
                                        static_cast<int>(status), method_str, susp_ms);
        // On failure discard a prepared journal record. On success the saved
        // process is already on disk, including if the application exits now.
        if (status != BossProcessFreezer::SuspendStatus::suspended) {
            if (recorded) sync_recovery_file();
            return false;
        }
        return !recorded;
    }

    [[nodiscard]] bool should_send_escape_pause(HWND active_hwnd) const {
        if (config_.game_pause_mode != bosskey::boss_key::GamePauseMode::send_escape) {
            return false;
        }
        if (!active_hwnd || !IsWindow(active_hwnd) || is_shell_window(active_hwnd) || IsIconic(active_hwnd)) {
            return false;
        }
        DWORD pid = 0;
        (void)GetWindowThreadProcessId(active_hwnd, &pid);
        if (!pid || pid == GetCurrentProcessId() || pid != windows_.target_pid() || !windows_.target_matches()) {
            return false;
        }
        const std::string proc_name = win_detail::get_process_filename(pid);
        GUITHREADINFO info{};
        info.cbSize = sizeof(info);
        if (GetForegroundWindow() != active_hwnd || !GetGUIThreadInfo(0, &info) ||
            info.hwndActive != active_hwnd || (info.flags & (GUI_INMENUMODE | GUI_INMOVESIZE))) return false;
        const auto focused = info.hwndFocus ? info.hwndFocus : active_hwnd;
        return bosskey::boss_key::can_send_game_escape(proc_name, config_.cover_app,
            to_utf8(win_detail::get_window_class(focused)));
    }

    TransitionResult activate_unlocked(HINSTANCE instance, bool allow_capture,
                                       HWND target_override, bool allow_pause) {
        TransitionResult res;
        auto& perf = BossPerfLogger::instance();
        perf.mark_activation_start();
        const double t_all0 = qpc_now_ms();

        // Priority 1: Transfer foreground to the cover before hiding the active game
        // so Windows never promotes an unrelated background window or the taskbar.
        const HWND active_hwnd = target_override ? target_override : GetForegroundWindow();
        reset_allowed_apps();
        activation_tick_ = GetTickCount64();
        activation_filetime_ = win_detail::current_system_filetime();
        windows_.begin(active_hwnd);
        // Check before transferring focus. Some games minimize on WM_ACTIVATEAPP.
        fullscreen_transition_ = active_hwnd && win_detail::client_fills_monitor(active_hwnd);
        notified_cover_ = nullptr;

        const std::string target_proc = perf.enabled()
            ? win_detail::get_process_filename(windows_.target_pid())
            : std::string{};

        // In soft-pause (Esc) mode, send clean Escape BEFORE showing the topmost cover or
        // moving focus so DirectInput / RawInput / exclusive fullscreen games receive it cleanly.
        double esc_ms = 0.0;
        if (allow_pause && should_send_escape_pause(active_hwnd)) {
            const double t0 = qpc_now_ms();
            res.pause_failed = !send_clean_escape_scancode(active_hwnd);
            esc_ms = qpc_now_ms() - t0;
        }

        const double t_cov0 = qpc_now_ms();
        bool covered = false;
        if (config_.cover_mode == bosskey::boss_key::CoverMode::app_only ||
            config_.cover_mode == bosskey::boss_key::CoverMode::hybrid) {
            const HWND app = windows_.activate_cover_app(config_.cover_app, active_hwnd,
                config_.cover_mode == bosskey::boss_key::CoverMode::hybrid);
            covered = app != nullptr;
            if (covered && config_.cover_mode == bosskey::boss_key::CoverMode::hybrid) {
                hybrid_window_ = app;
                hybrid_monitor_ = MonitorFromWindow(active_hwnd, MONITOR_DEFAULTTONEAREST);
                if (!hybrid_monitor_) hybrid_monitor_ = MonitorFromWindow(app, MONITOR_DEFAULTTONEAREST);
                (void)GetWindowThreadProcessId(app, &hybrid_pid_);
            }
        }

        double fg_ms = 0.0;
        if (!covered &&
            (config_.cover_mode == bosskey::boss_key::CoverMode::image_only ||
             config_.cover_mode == bosskey::boss_key::CoverMode::hybrid)) {
            covered = cover_.show(instance, config_.image_path(),
                                  allow_capture, config_.cover_style, config_.live_scene);
            const double t_fg0 = qpc_now_ms();
            if (const HWND primary_cover = cover_.primary_hwnd()) {
                (void)bosskey::win::activate_window_foreground(primary_cover, active_hwnd, false);
                SetFocus(primary_cover);
            }
            if (cover_.needs_topmost_raise()) {
                cover_.raise_topmost();
            }
            fg_ms = qpc_now_ms() - t_fg0;
        }
        const double cov_ms = qpc_now_ms() - t_cov0;
        cover_retry_ = !covered && (config_.cover_mode == bosskey::boss_key::CoverMode::image_only ||
                                    config_.cover_mode == bosskey::boss_key::CoverMode::hybrid);
        res.cover_failed = !covered && config_.cover_mode != bosskey::boss_key::CoverMode::disabled;

        // Release any game cursor confinement so mouse input on the cover is never trapped.
        (void)ClipCursor(nullptr);

        const double t_hide0 = qpc_now_ms();
        windows_.hide_active_process(active_hwnd);
        const double hide_ms = qpc_now_ms() - t_hide0;
        res.uipi_blocked = windows_.uipi_blocked_count();

        // Priority 2: Mute speakers & microphones asynchronously, then pause playing media.
        const double t_aud0 = qpc_now_ms();
        if (config_.mute_audio) {
            audio_.mute_async();
        }
        if (config_.pause_media) {
            (void)media_.pause_active_media();
        }
        const double aud_q_ms = qpc_now_ms() - t_aud0;

        // Priority 3: Stealth corner micro-indicator (raised above the topmost cover).
        const double t_ind0 = qpc_now_ms();
        if (config_.show_indicator) {
            indicator_.show(instance, allow_capture);
        }
        const double ind_ms = qpc_now_ms() - t_ind0;

        // Priority 4: Optional hard pause (start background WM_NULL drain probe, freeze after grace).
        pending_freeze_ = allow_pause && config_.freeze_process() &&
            windows_.captured_count() != 0 &&
            windows_.target_pid() != 0;
        if (pending_freeze_) {
            const ULONGLONG probe_delay = windows_.had_fullscreen_target() ? 450u : 150u;
            freezer_.begin_drain_probe(active_hwnd, probe_delay);
        }

        guard_.end_toggle(true, GetTickCount64());
        const double t_rec0 = qpc_now_ms();
        sync_recovery_file();
        const double rec_ms = qpc_now_ms() - t_rec0;

        perf.logf("ACTIVATE proc=%s pid=%lu fs=%d pause_mode=%d esc=%.1fms cov=%.1fms fg=%.1fms hide=%.1fms aud_q=%.2fms ind=%.1fms rec=%.1fms total=%.1fms",
                  target_proc.empty() ? "?" : target_proc.c_str(),
                  static_cast<unsigned long>(windows_.target_pid()),
                  windows_.had_fullscreen_target() ? 1 : 0,
                  static_cast<int>(config_.game_pause_mode),
                  esc_ms, cov_ms, fg_ms, hide_ms, aud_q_ms, ind_ms, rec_ms,
                  qpc_now_ms() - t_all0);

        res.now_active = true;
        return res;
    }

    TransitionResult deactivate_unlocked(bool /*is_exiting*/) {
        TransitionResult res;
        const double t0 = qpc_now_ms();
        pending_freeze_ = false;
        freezer_.cancel_drain_probe();
        indicator_.hide();
        cover_.hide();
        const double t_res0 = qpc_now_ms();
        res.freeze_failures = freezer_.resume_all();
        const double resume_ms = qpc_now_ms() - t_res0;
        (void)windows_.force_restore();
        res.window_restore_pending = windows_.captured_count() != 0;
        audio_.restore_async();
        (void)media_.restore_media();
        reset_allowed_apps();
        guard_.end_toggle(false, GetTickCount64());
        sync_recovery_file();
        release_session();
        BossPerfLogger::instance().logf("DEACTIVATE resume=%.2fms total=%.1fms",
                                        resume_ms, qpc_now_ms() - t0);
        res.now_active = false;
        return res;
    }

    [[nodiscard]] std::vector<BossProcessFreezer::FrozenProcess> collect_recovery_frozen() const {
        std::vector<BossProcessFreezer::FrozenProcess> frozen = freezer_.saved_processes();
        for (const auto& entry : recovered_frozen_) {
            if (!BossProcessFreezer::may_still_exist(entry)) continue;
            const bool exists = std::ranges::any_of(frozen, [&](const auto& existing) {
                return existing.pid == entry.pid;
            });
            if (!exists) {
                frozen.push_back(entry);
            }
        }
        return frozen;
    }

    void sync_recovery_file(const BossProcessFreezer::FrozenProcess* preparing = nullptr) noexcept {
        if (recovery_path_.empty()) return;
        try {
            std::vector<BossWindowManager::HiddenEntry> hidden = windows_.entries();
            for (const auto& entry : recovered_windows_) {
                if (BossWindowManager::pending_window(entry)) {
                    hidden.push_back(entry);
                }
            }
            std::vector<std::wstring> audio_ids = audio_.saved_device_ids();
            for (const auto& id : recovered_audio_ids_) {
                if (std::ranges::find(audio_ids, id) == audio_ids.end()) {
                    audio_ids.push_back(id);
                }
            }
            std::vector<BossProcessFreezer::FrozenProcess> frozen = collect_recovery_frozen();
            if (preparing) frozen.push_back(*preparing);
            if (hidden.empty() && audio_ids.empty() && frozen.empty()) {
                clear_recovery_file();
                return;
            }
            bosskey::IniDocument doc;
            doc.set_int("Windows", "Count", static_cast<int>(hidden.size()));
            for (std::size_t i = 0; i < hidden.size(); ++i) {
                const auto hwnd_val = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(hidden[i].hwnd));
                const std::string encoded =
                    std::to_string(hwnd_val) + "," +
                    std::to_string(hidden[i].pid) + "," +
                    std::to_string(hidden[i].min_max) + "," +
                    std::to_string(hidden[i].process_creation_time);
                doc.set_string("Windows", "W" + std::to_string(i), encoded);
            }
            doc.set_int("Audio", "Count", static_cast<int>(audio_ids.size()));
            for (std::size_t i = 0; i < audio_ids.size(); ++i) {
                doc.set_string("Audio", "A" + std::to_string(i), bosskey::win::to_utf8(audio_ids[i]));
            }
            doc.set_int("Frozen", "Count", static_cast<int>(frozen.size()));
            for (std::size_t i = 0; i < frozen.size(); ++i) {
                doc.set_string("Frozen", "P" + std::to_string(i),
                               std::to_string(frozen[i].pid) + "," +
                               std::to_string(frozen[i].process_creation_time));
            }
            save_recovery(doc);
        } catch (...) {
            recovery_error_ = true;
            // Recovery persistence is best-effort and must never interrupt panic activation.
        }
    }

    void save_recovery(const bosskey::IniDocument& doc) {
        if (!recovery_loaded_) {
            recovery_error_ = true;
            return;
        }
        if (preserve_original_) {
            auto backup = recovery_path_;
            backup += L".damaged-" + std::to_wstring(win_detail::current_system_filetime());
            std::error_code ec;
            if (!std::filesystem::copy_file(recovery_path_, backup, ec)) {
                recovery_error_ = true;
                return;
            }
            preserve_original_ = false;
        }
        recovery_error_ = !doc.save(recovery_path_);
    }

    void clear_recovery_file() noexcept {
        if (recovery_path_.empty() || !recovery_loaded_ || preserve_original_) return;
        std::error_code ec;
        std::filesystem::remove(recovery_path_, ec);
        recovery_error_ = static_cast<bool>(ec);
    }

    [[nodiscard]] static bool parse_recovery_window(std::string_view raw,
                                                    BossWindowManager::HiddenEntry& out) noexcept {
        std::uint64_t hwnd_val = 0;
        std::uint32_t pid_val = 0;
        int min_max_val = 0;
        std::uint64_t ct_val = 0;

        auto next_part = [&](std::string_view& sv) -> std::string_view {
            const std::size_t comma = sv.find(',');
            if (comma == std::string_view::npos) {
                const std::string_view part = sv;
                sv = {};
                return part;
            }
            const std::string_view part = sv.substr(0, comma);
            sv.remove_prefix(comma + 1);
            return part;
        };

        auto parse_num = [](std::string_view s, auto& target) noexcept -> bool {
            if (s.empty()) return false;
            const auto res = std::from_chars(s.data(), s.data() + s.size(), target);
            return res.ec == std::errc{} && res.ptr == s.data() + s.size();
        };

        std::string_view rest = raw;
        if (!parse_num(next_part(rest), hwnd_val) ||
            !parse_num(next_part(rest), pid_val) ||
            !parse_num(next_part(rest), min_max_val) ||
            !parse_num(next_part(rest), ct_val)) {
            return false;
        }
        if (!rest.empty() || hwnd_val == 0 || pid_val == 0) return false;
        out.hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(hwnd_val));
        out.pid = static_cast<DWORD>(pid_val);
        out.min_max = std::clamp(min_max_val, -1, 1);
        out.process_creation_time = ct_val;
        out.restore_requested = false;
        out.mismatch_checks = 0;
        return true;
    }

    [[nodiscard]] static bool parse_recovery_frozen(std::string_view raw,
                                                    BossProcessFreezer::FrozenProcess& out) noexcept {
        std::uint32_t pid_val = 0;
        std::uint64_t ct_val = 0;
        const std::size_t comma = raw.find(',');
        if (comma == std::string_view::npos) return false;
        const std::string_view pid_sv = raw.substr(0, comma);
        const std::string_view ct_sv = raw.substr(comma + 1);
        if (pid_sv.empty() || ct_sv.empty()) return false;
        const auto pid_res = std::from_chars(pid_sv.data(), pid_sv.data() + pid_sv.size(), pid_val);
        const auto ct_res = std::from_chars(ct_sv.data(), ct_sv.data() + ct_sv.size(), ct_val);
        if (pid_res.ec != std::errc{} || pid_res.ptr != pid_sv.data() + pid_sv.size() ||
            ct_res.ec != std::errc{} || ct_res.ptr != ct_sv.data() + ct_sv.size() ||
            pid_val == 0) {
            return false;
        }
        out.pid = static_cast<DWORD>(pid_val);
        out.process_creation_time = ct_val;
        return true;
    }

    void reset_allowed_apps() noexcept {
        allowed_pids_.clear();
        hybrid_window_ = nullptr;
        hybrid_pid_ = 0;
        hybrid_monitor_ = nullptr;
        cover_retry_ = false;
        last_shell_interaction_tick_ = 0;
        activation_tick_ = 0;
    }

    bool try_authorize_foreground(HWND hwnd, bool focus_event = true) {
        if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) return false;
        if (owns_window(hwnd) || is_shell_window(hwnd) || cover_detail::is_shell_ui_window(hwnd)) {
            return false;
        }
        DWORD pid = 0;
        (void)GetWindowThreadProcessId(hwnd, &pid);
        if (!pid || pid == GetCurrentProcessId() ||
            (windows_.target_pid() != 0 && pid == windows_.target_pid())) {
            return false;
        }
        if (allowed_pids_.contains(pid)) return true;

        const ULONGLONG now = GetTickCount64();
        constexpr ULONGLONG kShellLaunchWindowMs = 5000;
        const bool shell_action = last_shell_interaction_tick_ != 0 && now >= last_shell_interaction_tick_ &&
            now - last_shell_interaction_tick_ <= kShellLaunchWindowMs;
        // Ignore incidental focus transfers during minimize. Later foreground and
        // restore events also cover shortcuts and windows of already running apps.
        // Polling alone must not authorize the pre-existing background window.
        const bool settled = now >= activation_tick_ && now - activation_tick_ >= 400;
        if (shell_action || (settled && (focus_event ||
                win_detail::get_process_creation_time(pid) >= activation_filetime_))) {
            last_shell_interaction_tick_ = 0;
            allowed_pids_.insert(pid);
            return true;
        }
        return false;
    }

    std::unique_ptr<void, decltype(&CloseHandle)> session_{nullptr, &CloseHandle};
    std::filesystem::path recovery_path_;
    bool recovery_loaded_ = false;
    bool preserve_original_ = false;
    bool recovery_error_ = false;
    ULONGLONG last_retry_ms_ = 0;
    std::vector<BossWindowManager::HiddenEntry> recovered_windows_;
    std::vector<std::wstring> recovered_audio_ids_;
    std::vector<BossProcessFreezer::FrozenProcess> recovered_frozen_;
    std::unordered_set<DWORD> allowed_pids_;
    HWND hybrid_window_ = nullptr;
    HMONITOR hybrid_monitor_ = nullptr;
    bool cover_retry_ = false;
    DWORD hybrid_pid_ = 0;
    bool fullscreen_transition_ = false;
    HWND notified_cover_ = nullptr;
    ULONGLONG activation_tick_ = 0;
    std::uint64_t activation_filetime_ = 0;
    ULONGLONG last_shell_interaction_tick_ = 0;
    bool pending_freeze_ = false;
    bosskey::boss_key::BossKeyConfig config_;
    bosskey::boss_key::BossKeyToggleGuard guard_;
    BossWindowManager windows_;
    BossCoverOverlay cover_;
    BossStealthIndicator indicator_;
    BossAsyncAudioController audio_;
    BossMediaController media_;
    BossProcessFreezer freezer_;
};

} // namespace bosskey::win

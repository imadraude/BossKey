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
#include "bosskey/windows/boss_media.hpp"
#include "bosskey/windows/win_utils.hpp"
#include <windows.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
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

[[nodiscard]] inline bool is_shell_class(std::wstring_view cls) noexcept {
    return cls == L"Shell_TrayWnd" ||
           cls == L"Shell_SecondaryTrayWnd" ||
           cls == L"Progman" ||
           cls == L"WorkerW";
}

[[nodiscard]] inline bool is_dwm_cloaked(HWND hwnd) noexcept {
    using DwmGetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);
    static const DwmGetWindowAttributeFn fn = []() -> DwmGetWindowAttributeFn {
        if (const HMODULE mod = LoadLibraryW(L"dwmapi.dll")) {
            return std::bit_cast<DwmGetWindowAttributeFn>(GetProcAddress(mod, "DwmGetWindowAttribute"));
        }
        return nullptr;
    }();
    if (!fn) return false;
    DWORD cloaked = 0;
    return SUCCEEDED(fn(hwnd, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof(cloaked))) && cloaked != 0;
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
        int min_max = 0; // -1 minimized, 0 normal, 1 maximized
    };

    void begin(HWND active_hwnd) noexcept {
        entries_.clear();
        captured_.clear();
        uipi_blocked_count_ = 0;
        target_hwnd_ = active_hwnd;
        target_pid_ = 0;
        if (active_hwnd && IsWindow(active_hwnd)) {
            (void)GetWindowThreadProcessId(active_hwnd, &target_pid_);
        }
    }

    void hide_active_process(HWND active_hwnd) {
        if (!active_hwnd || !IsWindow(active_hwnd) || is_shell_window(active_hwnd)) {
            return;
        }

        DWORD pid = 0;
        (void)GetWindowThreadProcessId(active_hwnd, &pid);
        if (!pid) {
            hide_window(active_hwnd);
            return;
        }
        if (pid == GetCurrentProcessId()) {
            return;
        }

        hide_window(active_hwnd);

        struct PidCtx {
            BossWindowManager* self = nullptr;
            DWORD pid = 0;
        } ctx{this, pid};

        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<PidCtx*>(lp);
            DWORD wpid = 0;
            (void)GetWindowThreadProcessId(hwnd, &wpid);
            if (wpid == c->pid) {
                c->self->hide_window(hwnd);
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));
    }

    bool hide_window(HWND hwnd) {
        if (!hwnd || captured_.contains(hwnd) || !IsWindow(hwnd) || is_shell_window(hwnd)) {
            return false;
        }
        if (!IsWindowVisible(hwnd) || is_internal_helper_window(hwnd)) {
            return false;
        }

        DWORD pid = 0;
        (void)GetWindowThreadProcessId(hwnd, &pid);
        if (pid == GetCurrentProcessId()) {
            return false;
        }

        const int min_max = IsIconic(hwnd) ? -1 : (IsZoomed(hwnd) ? 1 : 0);
        SetLastError(ERROR_SUCCESS);
        if (ShowWindowAsync(hwnd, SW_HIDE)) {
            captured_.insert(hwnd);
            entries_.push_back(HiddenEntry{hwnd, pid, min_max});
            return true;
        }
        if (GetLastError() == ERROR_ACCESS_DENIED) {
            ++uipi_blocked_count_;
        }
        return false;
    }

    HWND activate_cover_app(std::string_view cover_apps_raw) const {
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
            if (!pid || pid == GetCurrentProcessId()) return TRUE;

            const std::string proc = win_detail::get_process_filename(pid);
            const std::string cls = bosskey::win::to_utf8(win_detail::get_window_class(hwnd));
            const std::string title = bosskey::win::to_utf8(win_detail::get_window_title(hwnd));
            c->visible->push_back(Candidate{hwnd, proc, cls, title});
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));

        for (const auto& selector : selectors) {
            for (const auto& cand : visible) {
                if (bosskey::boss_key::selector_matches_window(selector, cand.process, cand.cls, cand.title)) {
                    (void)ShowWindowAsync(cand.hwnd, SW_SHOWMAXIMIZED);
                    (void)bosskey::win::activate_window_foreground(cand.hwnd, nullptr, true);
                    return cand.hwnd;
                }
            }
        }
        return nullptr;
    }

    HWND restore() {
        std::unordered_set<HWND> restored;
        HWND first_restored = nullptr;

        for (const auto& entry : entries_) {
            HWND hwnd = entry.hwnd;
            if (!hwnd || !IsWindow(hwnd)) {
                hwnd = find_replacement_window(entry.pid);
            }
            if (!hwnd || restored.contains(hwnd)) continue;

            if (restore_entry(hwnd, entry.min_max)) {
                restored.insert(hwnd);
                if (!first_restored) first_restored = hwnd;
            }
        }

        HWND target = resolve_target();
        if (!target || !restored.contains(target)) {
            target = first_restored;
        }
        if (target && !is_internal_helper_window(target)) {
            (void)bosskey::win::activate_window_foreground(target, nullptr, true);
        }

        clear();
        return target;
    }

    int force_restore() {
        std::unordered_set<HWND> restored;
        int count = 0;

        for (const auto& entry : entries_) {
            HWND hwnd = entry.hwnd;
            if (!hwnd || !IsWindow(hwnd)) {
                hwnd = find_replacement_window(entry.pid);
            }
            if (!hwnd || restored.contains(hwnd)) continue;
            if (restore_entry(hwnd, entry.min_max)) {
                restored.insert(hwnd);
                ++count;
            }
        }

        const HWND target = resolve_target();
        if (target && !is_internal_helper_window(target)) {
            (void)bosskey::win::activate_window_foreground(target, nullptr, true);
        }

        clear();
        return count;
    }

    void clear() noexcept {
        entries_.clear();
        captured_.clear();
        uipi_blocked_count_ = 0;
        target_hwnd_ = nullptr;
        target_pid_ = 0;
    }

    [[nodiscard]] std::size_t captured_count() const noexcept { return entries_.size(); }
    [[nodiscard]] int uipi_blocked_count() const noexcept { return uipi_blocked_count_; }

private:
    static bool restore_entry(HWND hwnd, int saved_min_max) noexcept {
        if (!hwnd || !IsWindow(hwnd) || is_internal_helper_window(hwnd)) {
            return false;
        }
        const int cmd = (saved_min_max == -1) ? SW_SHOWMINNOACTIVE
                      : ((saved_min_max == 1) ? SW_SHOWMAXIMIZED : SW_SHOWNOACTIVATE);
        return ShowWindowAsync(hwnd, cmd) != FALSE;
    }

    [[nodiscard]] HWND resolve_target() const noexcept {
        if (target_hwnd_ && IsWindow(target_hwnd_)) {
            return target_hwnd_;
        }
        return find_replacement_window(target_pid_);
    }

    [[nodiscard]] static HWND find_replacement_window(DWORD pid) noexcept {
        if (!pid) return nullptr;
        struct FindCtx {
            DWORD pid = 0;
            HWND best = nullptr;
            long long best_area = -1;
        } ctx{pid, nullptr, -1};

        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<FindCtx*>(lp);
            DWORD wpid = 0;
            (void)GetWindowThreadProcessId(hwnd, &wpid);
            if (wpid != c->pid) return TRUE;
            if (is_shell_window(hwnd) || is_internal_helper_window(hwnd)) return TRUE;

            RECT rc{};
            long long area = 0;
            if (GetWindowRect(hwnd, &rc)) {
                area = static_cast<long long>(rc.right - rc.left) *
                       static_cast<long long>(rc.bottom - rc.top);
            }
            if (area > c->best_area) {
                c->best_area = area;
                c->best = hwnd;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));
        return ctx.best;
    }

    std::vector<HiddenEntry> entries_;
    std::unordered_set<HWND> captured_;
    int uipi_blocked_count_ = 0;
    HWND target_hwnd_ = nullptr;
    DWORD target_pid_ = 0;
};

class BossKeyController {
public:
    struct TransitionResult {
        bool toggled = false;
        bool now_active = false;
        bool session_busy = false;
        int audio_failures = 0;
        int restored_count = 0;
        int uipi_blocked = 0;
    };

    void set_config(bosskey::boss_key::BossKeyConfig cfg) { config_ = std::move(cfg); }
    [[nodiscard]] const bosskey::boss_key::BossKeyConfig& config() const noexcept { return config_; }

    [[nodiscard]] bool active() const noexcept { return guard_.active(); }

    [[nodiscard]] bool owns_window(HWND hwnd) const noexcept {
        return cover_.owns(hwnd) || indicator_.hwnd() == hwnd;
    }

    void prepare_cover(HINSTANCE instance, const std::filesystem::path& exe_path, bool allow_capture) {
        if (config_.cover_mode == bosskey::boss_key::CoverMode::image_only ||
            config_.cover_mode == bosskey::boss_key::CoverMode::hybrid) {
            SYSTEMTIME st{};
            GetLocalTime(&st);
            (void)cover_.prepare(instance, bosskey::boss_key::path_from_utf8(config_.cover_image_path),
                                 exe_path, allow_capture, st.wMinute);
        }
    }

    void invalidate_cover() noexcept {
        cover_.destroy();
    }

    void set_capture_allowed(bool allow_capture) noexcept {
        cover_.set_capture_allowed(allow_capture);
        indicator_.set_capture_allowed(allow_capture);
    }

    void on_display_change(HINSTANCE instance) {
        cover_.on_display_change(instance);
    }

    TransitionResult toggle(HINSTANCE instance, const std::filesystem::path& exe_path,
                            bool allow_capture, bool force = false) {
        TransitionResult result;
        if (!guard_.try_begin_toggle(GetTickCount64(), force)) {
            result.now_active = guard_.active();
            return result;
        }
        if (!guard_.active() && !acquire_session()) {
            guard_.end_toggle(false);
            result.session_busy = true;
            return result;
        }
        result.toggled = true;
        if (guard_.active()) {
            const auto deact = deactivate_unlocked(false);
            result.now_active = false;
            result.audio_failures = deact.audio_failures;
        } else {
            const auto act = activate_unlocked(instance, exe_path, allow_capture);
            result.now_active = true;
            result.audio_failures = act.audio_failures;
            result.uipi_blocked = act.uipi_blocked;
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
        indicator_.hide();
        cover_.destroy();
        result.restored_count = windows_.force_restore();
        result.audio_failures = audio_.restore();
        (void)media_.restore_media();
        guard_.reset_state(false);
        release_session();
        result.toggled = true;
        result.now_active = false;
        return result;
    }

    void shutdown() noexcept {
        if (guard_.active()) {
            (void)deactivate_unlocked(true);
        } else {
            indicator_.hide();
            cover_.hide();
            if (audio_.has_saved() && acquire_session()) {
                (void)audio_.restore();
            }
            if (session_) (void)media_.restore_media();
        }
        indicator_.destroy();
        cover_.destroy();
        media_.drain_and_stop();
        audio_.reset();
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
        if (!audio_.has_saved()) session_.reset();
    }

    TransitionResult activate_unlocked(HINSTANCE instance,
                                       const std::filesystem::path& exe_path,
                                       bool allow_capture) {
        TransitionResult res;
        // Priority 1: Instant window hiding & screen replacement.
        const HWND active_hwnd = GetForegroundWindow();
        windows_.begin(active_hwnd);
        windows_.hide_active_process(active_hwnd);
        res.uipi_blocked = windows_.uipi_blocked_count();

        bool covered_by_app = false;
        if (config_.cover_mode == bosskey::boss_key::CoverMode::app_only ||
            config_.cover_mode == bosskey::boss_key::CoverMode::hybrid) {
            covered_by_app = (windows_.activate_cover_app(config_.cover_app) != nullptr);
        }

        if (!covered_by_app &&
            (config_.cover_mode == bosskey::boss_key::CoverMode::image_only ||
             config_.cover_mode == bosskey::boss_key::CoverMode::hybrid)) {
            SYSTEMTIME st{};
            GetLocalTime(&st);
            (void)cover_.show(instance, bosskey::boss_key::path_from_utf8(config_.cover_image_path),
                              exe_path, allow_capture, st.wMinute);
            if (const HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr)) {
                (void)SetForegroundWindow(tray);
            }
        }

        // Priority 2: Mute speakers & microphones, then pause playing media.
        if (config_.mute_audio) {
            res.audio_failures = audio_.mute();
        }
        if (config_.pause_media) {
            (void)media_.pause_active_media();
        }

        // Priority 3: Stealth corner micro-indicator.
        if (config_.show_indicator) {
            indicator_.show(instance, allow_capture);
        }

        guard_.end_toggle(true);
        res.now_active = true;
        return res;
    }

    TransitionResult deactivate_unlocked(bool is_exiting) {
        (void)is_exiting;
        TransitionResult res;
        indicator_.hide();
        cover_.hide();
        (void)windows_.restore();
        res.audio_failures = audio_.restore();
        (void)media_.restore_media();
        guard_.end_toggle(false);
        release_session();
        res.now_active = false;
        return res;
    }

    std::unique_ptr<void, decltype(&CloseHandle)> session_{nullptr, &CloseHandle};
    bosskey::boss_key::BossKeyConfig config_;
    bosskey::boss_key::BossKeyToggleGuard guard_;
    BossWindowManager windows_;
    BossCoverOverlay cover_;
    BossStealthIndicator indicator_;
    BossAudioController audio_;
    BossMediaController media_;
};

} // namespace bosskey::win

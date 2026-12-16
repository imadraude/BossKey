#pragma once
#ifndef _WIN32
#error "bosskey/windows/boss_freeze.hpp is Windows-only"
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "bosskey/boss_key.hpp"
#include "bosskey/windows/win_utils.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace bosskey::win {

namespace freeze_detail {

inline constexpr LONG kStatusAccessDenied = static_cast<LONG>(0xC0000022L);
inline constexpr LONG kStatusProcessIsTerminating = static_cast<LONG>(0xC000010AL);

struct JobObjectWakeFilter {
    ULONG high_edge_filter = 0;
    ULONG low_edge_filter = 0;
};

struct JobObjectFreezeInformation {
    ULONG flags = 0; // bit 0 = FreezeOperation, bit 1 = FilterOperation, bit 2 = SwapOperation
    BOOLEAN freeze = FALSE;
    BOOLEAN swap = FALSE;
    UCHAR reserved0[2]{};
    JobObjectWakeFilter wake_filter{};
};

static_assert(sizeof(JobObjectFreezeInformation) == 16);

inline constexpr ULONG kJobObjectFreezeInformationClass = 18;

struct NtdllFreezeApi {
    using NtSuspendProcessFn = LONG(NTAPI*)(HANDLE);
    using NtResumeProcessFn = LONG(NTAPI*)(HANDLE);
    using NtSetInformationJobObjectFn = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG);

    NtSuspendProcessFn suspend_process = nullptr;
    NtResumeProcessFn resume_process = nullptr;
    NtSetInformationJobObjectFn set_information_job_object = nullptr;

    [[nodiscard]] static const NtdllFreezeApi& get() noexcept {
        static const NtdllFreezeApi api = [] {
            NtdllFreezeApi out;
            HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
            if (!ntdll) {
                ntdll = LoadLibraryW(L"ntdll.dll");
            }
            if (ntdll) {
                out.suspend_process = std::bit_cast<NtSuspendProcessFn>(
                    GetProcAddress(ntdll, "NtSuspendProcess"));
                out.resume_process = std::bit_cast<NtResumeProcessFn>(
                    GetProcAddress(ntdll, "NtResumeProcess"));
                out.set_information_job_object = std::bit_cast<NtSetInformationJobObjectFn>(
                    GetProcAddress(ntdll, "NtSetInformationJobObject"));
            }
            return out;
        }();
        return api;
    }

    [[nodiscard]] bool ready() const noexcept {
        return suspend_process != nullptr && resume_process != nullptr;
    }

    [[nodiscard]] bool job_freeze_ready() const noexcept {
        return set_information_job_object != nullptr;
    }
};

[[nodiscard]] inline std::string query_process_filename(HANDLE proc) {
    if (!proc) return {};
    wchar_t path[MAX_PATH * 4]{};
    DWORD size = static_cast<DWORD>(std::size(path));
    if (!QueryFullProcessImageNameW(proc, 0, path, &size) || size == 0) {
        return {};
    }
    return bosskey::win::to_utf8(
        std::filesystem::path(std::wstring_view(path, size)).filename().wstring());
}

[[nodiscard]] inline std::uint64_t query_process_creation_time(HANDLE proc) noexcept {
    if (!proc) return 0;
    FILETIME create{}, exit_ft{}, kernel{}, user{};
    if (!GetProcessTimes(proc, &create, &exit_ft, &kernel, &user)) {
        return 0;
    }
    return (static_cast<std::uint64_t>(create.dwHighDateTime) << 32) |
           static_cast<std::uint64_t>(create.dwLowDateTime);
}

[[nodiscard]] inline bool is_process_handle_alive(HANDLE proc) noexcept {
    if (!proc) return false;
    DWORD exit_code = 0;
    return GetExitCodeProcess(proc, &exit_code) != FALSE && exit_code == STILL_ACTIVE;
}

} // namespace freeze_detail

// Sends a clean hardware-scancode Escape press to the currently focused game window
// while releasing any physically held hotkey modifiers (Ctrl/Alt/Shift) so the game
// receives plain Esc instead of Ctrl+Alt+Esc or Alt+Esc.
// Raw Input ignores injected events (hDevice == nullptr), and BossHotkeys ignores LLKHF_INJECTED.
inline bool send_clean_escape_scancode(HWND target) noexcept {
    if (!target || GetForegroundWindow() != target) return false;
    std::vector<INPUT> release_mods;
    release_mods.reserve(6);

    auto add_scancode = [](std::vector<INPUT>& out, WORD scan, bool key_up, bool extended = false) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wScan = scan;
        in.ki.dwFlags = KEYEVENTF_SCANCODE | (key_up ? KEYEVENTF_KEYUP : 0u) |
                        (extended ? KEYEVENTF_EXTENDEDKEY : 0u);
        out.push_back(in);
    };

    if ((GetAsyncKeyState(VK_LCONTROL) & 0x8000) != 0) add_scancode(release_mods, 0x1D, true, false);
    if ((GetAsyncKeyState(VK_RCONTROL) & 0x8000) != 0) add_scancode(release_mods, 0x1D, true, true);
    if ((GetAsyncKeyState(VK_LMENU) & 0x8000) != 0)    add_scancode(release_mods, 0x38, true, false);
    if ((GetAsyncKeyState(VK_RMENU) & 0x8000) != 0)    add_scancode(release_mods, 0x38, true, true);
    if ((GetAsyncKeyState(VK_LSHIFT) & 0x8000) != 0)   add_scancode(release_mods, 0x2A, true, false);
    if ((GetAsyncKeyState(VK_RSHIFT) & 0x8000) != 0)   add_scancode(release_mods, 0x36, true, false);

    if (!release_mods.empty()) {
        const UINT count = static_cast<UINT>(release_mods.size());
        if (SendInput(count, release_mods.data(), sizeof(INPUT)) != count) return false;
        // Give the game 1 tick to observe clean modifiers before pressing Escape.
        Sleep(12);
    }

    // Hardware scan code 0x01 = Escape (down)
    INPUT esc_down{};
    esc_down.type = INPUT_KEYBOARD;
    esc_down.ki.wScan = 0x01;
    esc_down.ki.dwFlags = KEYEVENTF_SCANCODE;
    if (GetForegroundWindow() != target || SendInput(1, &esc_down, sizeof(INPUT)) != 1) return false;

    // Hold ~45 ms (2-3 frames at 60 FPS) so DirectInput / RawInput / frame-polled games register Esc.
    Sleep(45);

    INPUT esc_up{};
    esc_up.type = INPUT_KEYBOARD;
    esc_up.ki.wScan = 0x01;
    esc_up.ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP;
    if (SendInput(1, &esc_up, sizeof(INPUT)) != 1) return false;

    // Allow the game 1-2 frames to enter its pause menu before taking focus away.
    Sleep(25);
    return true;
}

// Freezes and thaws target processes at 0% CPU.
// Prefers Windows 10/11 JobObjectFreezeInformation (PLM Job Freeze, class 18), which
// causes win32k to natively bypass WH_KEYBOARD_LL / WH_MOUSE_LL hooks owned by the
// frozen game/overlays with ~0.1 ms input latency (zero 5-second LowLevelHooksTimeout stall).
// Automatically caches the Job Object handle per (pid, creation_time) so repeated toggles
// never grow nested jobs, and falls back cleanly to NtSuspendProcess if Job Freeze is unavailable.
class BossProcessFreezer {
public:
    struct FrozenProcess {
        DWORD pid = 0;
        std::uint64_t process_creation_time = 0;
    };

    using BeforeSuspend = std::function<bool(FrozenProcess)>;

    enum class FreezeMethod {
        none,
        job_freeze,
        nt_suspend
    };

    enum class SuspendStatus {
        suspended,
        already_suspended,
        skipped_protected,
        access_denied,
        failed
    };

    BossProcessFreezer() = default;
    ~BossProcessFreezer() {
        thaw_job_entries();
        reset();
    }

    BossProcessFreezer(const BossProcessFreezer&) = delete;
    BossProcessFreezer& operator=(const BossProcessFreezer&) = delete;

    // Asynchronously probes the target window with WM_NULL off the UI thread so we know
    // when it has finished draining focus-loss, SW_MINIMIZE, and SW_HIDE messages.
    void begin_drain_probe(HWND target_hwnd, ULONGLONG delay_ms) noexcept {
        cancel_drain_probe();
        if (!target_hwnd || !IsWindow(target_hwnd)) {
            probe_drained_.store(true, std::memory_order_release);
            return;
        }
        probe_drained_.store(false, std::memory_order_release);
        try {
            probe_thread_ = std::jthread([this, target_hwnd, delay_ms](std::stop_token stop) {
                const ULONGLONG start = GetTickCount64();
                while (!stop.stop_requested() && (GetTickCount64() - start) < delay_ms) {
                    Sleep(20);
                }
                if (stop.stop_requested()) return;
                for (int attempt = 0; attempt < 8 && !stop.stop_requested(); ++attempt) {
                    if (!IsWindow(target_hwnd)) {
                        probe_drained_.store(true, std::memory_order_release);
                        return;
                    }
                    DWORD_PTR res = 0;
                    if (SendMessageTimeoutW(target_hwnd, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 120, &res) != 0) {
                        probe_drained_.store(true, std::memory_order_release);
                        return;
                    }
                    Sleep(40);
                }
                if (!stop.stop_requested()) {
                    probe_drained_.store(true, std::memory_order_release);
                }
            });
        } catch (...) {
            probe_drained_.store(true, std::memory_order_release);
        }
    }

    void cancel_drain_probe() noexcept {
        if (probe_thread_.joinable()) {
            probe_thread_.request_stop();
            probe_thread_.join();
        }
        probe_drained_.store(false, std::memory_order_release);
    }

    [[nodiscard]] bool is_drain_ready() const noexcept {
        return probe_drained_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool has_frozen() const noexcept {
        return std::ranges::any_of(tracked_, [](const TrackedProcess& entry) {
            return entry.active && freeze_detail::is_process_handle_alive(entry.handle);
        });
    }

    [[nodiscard]] std::size_t frozen_count() const noexcept {
        std::size_t count = 0;
        for (const auto& entry : tracked_) {
            if (entry.active && freeze_detail::is_process_handle_alive(entry.handle)) {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] std::size_t cached_job_count() const noexcept {
        std::size_t count = 0;
        for (const auto& entry : tracked_) {
            if (entry.method == FreezeMethod::job_freeze && entry.job_handle) {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] FreezeMethod last_freeze_method() const noexcept { return last_method_; }

    // Returns NtSuspendProcess-frozen processes for boss_recovery.ini crash recovery.
    // (Job-frozen processes use FreezeCount rather than SuspendCount and cannot be resumed by NtResumeProcess.)
    [[nodiscard]] std::vector<FrozenProcess> saved_processes() const {
        std::vector<FrozenProcess> out;
        out.reserve(tracked_.size());
        for (const auto& entry : tracked_) {
            if (entry.active && entry.method == FreezeMethod::nt_suspend &&
                entry.pid != 0 && freeze_detail::is_process_handle_alive(entry.handle)) {
                out.push_back(FrozenProcess{entry.pid, entry.process_creation_time});
            }
        }
        return out;
    }

    [[nodiscard]] SuspendStatus suspend_process(DWORD pid,
                                                std::string_view cover_apps_raw,
                                                bool prefer_job_freeze = true,
                                                std::uint64_t expected_creation = 0,
                                                const BeforeSuspend& before_nt = {}) {
        if (!pid || pid == GetCurrentProcessId()) {
            return SuspendStatus::skipped_protected;
        }
        prune_dead();

        for (const auto& entry : tracked_) {
            if (entry.pid == pid && entry.active) {
                return SuspendStatus::already_suspended;
            }
        }

        const auto& api = freeze_detail::NtdllFreezeApi::get();
        bool saw_access_denied = false;

        if (prefer_job_freeze && api.job_freeze_ready()) {
            const auto job_res = try_job_freeze(pid, cover_apps_raw, api, expected_creation);
            if (job_res == SuspendStatus::suspended ||
                job_res == SuspendStatus::already_suspended ||
                job_res == SuspendStatus::skipped_protected) {
                return job_res;
            }
            if (job_res == SuspendStatus::access_denied) {
                saw_access_denied = true;
            }
        }

        const auto nt_res = try_nt_suspend(pid, cover_apps_raw, api, expected_creation, before_nt);
        if (nt_res == SuspendStatus::failed && saw_access_denied) {
            return SuspendStatus::access_denied;
        }
        return nt_res;
    }

    int resume_all() noexcept {
        if (tracked_.empty()) return 0;

        const auto& api = freeze_detail::NtdllFreezeApi::get();
        int failures = 0;
        std::vector<TrackedProcess> kept;
        kept.reserve(tracked_.size());

        for (auto& entry : tracked_) {
            if (!entry.handle || !freeze_detail::is_process_handle_alive(entry.handle)) {
                close_entry(entry);
                continue;
            }
            if (!entry.active) {
                if (entry.method == FreezeMethod::job_freeze && entry.job_handle) {
                    kept.push_back(entry);
                } else {
                    close_entry(entry);
                }
                continue;
            }

            if (entry.method == FreezeMethod::job_freeze) {
                if (!entry.job_handle || !api.job_freeze_ready()) {
                    ++failures;
                    kept.push_back(entry);
                    continue;
                }
                if (set_job_frozen(api, entry.job_handle, false)) {
                    entry.active = false;
                    // Keep the Job Object cached for reuse on repeated toggles while the process lives.
                    kept.push_back(entry);
                } else {
                    ++failures;
                    kept.push_back(entry);
                }
            } else {
                if (!api.ready()) {
                    ++failures;
                    kept.push_back(entry);
                    continue;
                }
                const LONG status = api.resume_process(entry.handle);
                if (status >= 0 || status == freeze_detail::kStatusProcessIsTerminating) {
                    close_entry(entry);
                } else {
                    ++failures;
                    kept.push_back(entry);
                }
            }
        }

        tracked_ = std::move(kept);
        return failures;
    }

    // Thaws any active Job-frozen processes while leaving NtSuspendProcess processes untouched
    // (used during fail-closed WM_ENDSESSION so OS shutdown does not stall on frozen jobs).
    void thaw_job_entries() noexcept {
        const auto& api = freeze_detail::NtdllFreezeApi::get();
        if (!api.job_freeze_ready()) return;
        for (auto& entry : tracked_) {
            if (entry.active && entry.method == FreezeMethod::job_freeze && entry.job_handle &&
                freeze_detail::is_process_handle_alive(entry.handle)) {
                if (set_job_frozen(api, entry.job_handle, false)) {
                    entry.active = false;
                }
            }
        }
    }

    void reset() noexcept {
        cancel_drain_probe();
        for (auto& entry : tracked_) {
            close_entry(entry);
        }
        tracked_.clear();
        last_method_ = FreezeMethod::none;
    }

    // Keep inaccessible entries for a retry, but never resume without verifying identity.
    [[nodiscard]] static bool may_still_exist(const FrozenProcess& entry) noexcept {
        if (!entry.pid || !entry.process_creation_time || entry.pid == GetCurrentProcessId()) return false;
        const HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.pid);
        if (!proc) return GetLastError() != ERROR_INVALID_PARAMETER;
        const auto actual = freeze_detail::query_process_creation_time(proc);
        const bool keep = !actual || (actual == entry.process_creation_time &&
                                      freeze_detail::is_process_handle_alive(proc));
        CloseHandle(proc);
        return keep;
    }

    static int resume_recovered(std::vector<FrozenProcess>& entries) noexcept {
        const auto& api = freeze_detail::NtdllFreezeApi::get();
        std::erase_if(entries, [&](const FrozenProcess& entry) {
            if (!entry.pid || !entry.process_creation_time || entry.pid == GetCurrentProcessId()) return true;
            const HANDLE proc = OpenProcess(
                PROCESS_SUSPEND_RESUME | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.pid);
            if (!proc) return GetLastError() == ERROR_INVALID_PARAMETER;
            const auto actual = freeze_detail::query_process_creation_time(proc);
            bool done = actual && actual != entry.process_creation_time;
            if (actual == entry.process_creation_time && api.ready()) {
                const LONG status = api.resume_process(proc);
                done = status >= 0 || status == freeze_detail::kStatusProcessIsTerminating;
            }
            CloseHandle(proc);
            return done;
        });
        return static_cast<int>(entries.size());
    }

private:
    struct TrackedProcess {
        DWORD pid = 0;
        std::uint64_t process_creation_time = 0;
        HANDLE handle = nullptr;
        HANDLE job_handle = nullptr;
        FreezeMethod method = FreezeMethod::none;
        bool active = false;
    };

    static void close_entry(TrackedProcess& entry) noexcept {
        if (entry.job_handle) {
            CloseHandle(entry.job_handle);
            entry.job_handle = nullptr;
        }
        if (entry.handle) {
            CloseHandle(entry.handle);
            entry.handle = nullptr;
        }
        entry.active = false;
        entry.method = FreezeMethod::none;
    }

    void prune_dead() noexcept {
        std::vector<TrackedProcess> alive;
        alive.reserve(tracked_.size());
        for (auto& entry : tracked_) {
            if (entry.handle && freeze_detail::is_process_handle_alive(entry.handle)) {
                alive.push_back(entry);
            } else {
                close_entry(entry);
            }
        }
        tracked_ = std::move(alive);
    }

    [[nodiscard]] static bool set_job_frozen(const freeze_detail::NtdllFreezeApi& api,
                                             HANDLE job,
                                             bool freeze) noexcept {
        if (!job || !api.set_information_job_object) return false;
        freeze_detail::JobObjectFreezeInformation info{};
        info.flags = 1u; // FreezeOperation = 1
        info.freeze = freeze ? TRUE : FALSE;
        return api.set_information_job_object(
            job, freeze_detail::kJobObjectFreezeInformationClass,
            &info, static_cast<ULONG>(sizeof(info))) >= 0;
    }

    [[nodiscard]] SuspendStatus try_job_freeze(DWORD pid,
                                               std::string_view cover_apps_raw,
                                               const freeze_detail::NtdllFreezeApi& api, std::uint64_t expected_creation) {
        SetLastError(ERROR_SUCCESS);
        const HANDLE proc = OpenProcess(
            PROCESS_SET_QUOTA | PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!proc) {
            return GetLastError() == ERROR_ACCESS_DENIED
                ? SuspendStatus::access_denied
                : SuspendStatus::failed;
        }
        if (!freeze_detail::is_process_handle_alive(proc)) {
            CloseHandle(proc);
            return SuspendStatus::failed;
        }

        const std::string proc_name = freeze_detail::query_process_filename(proc);
        if (!bosskey::boss_key::can_freeze_process(proc_name, cover_apps_raw)) {
            CloseHandle(proc);
            return SuspendStatus::skipped_protected;
        }

        const std::uint64_t creation_time = freeze_detail::query_process_creation_time(proc);
        if (!creation_time || (expected_creation && creation_time != expected_creation)) {
            CloseHandle(proc);
            return SuspendStatus::failed;
        }

        // Reuse cached Job Object for this exact process instance if already assigned.
        for (auto& entry : tracked_) {
            if (entry.method == FreezeMethod::job_freeze && entry.job_handle &&
                entry.pid == pid &&
                entry.process_creation_time == creation_time) {
                CloseHandle(proc);
                if (entry.active) {
                    return SuspendStatus::already_suspended;
                }
                if (!set_job_frozen(api, entry.job_handle, true)) {
                    return SuspendStatus::failed;
                }
                entry.active = true;
                last_method_ = FreezeMethod::job_freeze;
                return SuspendStatus::suspended;
            }
        }

        const HANDLE job = CreateJobObjectW(nullptr, nullptr);
        if (!job) {
            CloseHandle(proc);
            return SuspendStatus::failed;
        }

        SetLastError(ERROR_SUCCESS);
        if (!AssignProcessToJobObject(job, proc)) {
            const DWORD err = GetLastError();
            CloseHandle(job);
            CloseHandle(proc);
            return err == ERROR_ACCESS_DENIED
                ? SuspendStatus::access_denied
                : SuspendStatus::failed;
        }

        if (!set_job_frozen(api, job, true)) {
            CloseHandle(job);
            CloseHandle(proc);
            return SuspendStatus::failed;
        }

        tracked_.push_back(TrackedProcess{
            pid, creation_time, proc, job, FreezeMethod::job_freeze, true});
        last_method_ = FreezeMethod::job_freeze;
        return SuspendStatus::suspended;
    }

    [[nodiscard]] SuspendStatus try_nt_suspend(DWORD pid,
                                               std::string_view cover_apps_raw,
                                               const freeze_detail::NtdllFreezeApi& api, std::uint64_t expected_creation,
                                               const BeforeSuspend& before_nt) {
        if (!api.ready()) {
            return SuspendStatus::failed;
        }

        SetLastError(ERROR_SUCCESS);
        const HANDLE proc = OpenProcess(
            PROCESS_SUSPEND_RESUME | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!proc) {
            return GetLastError() == ERROR_ACCESS_DENIED
                ? SuspendStatus::access_denied
                : SuspendStatus::failed;
        }

        if (!freeze_detail::is_process_handle_alive(proc)) {
            CloseHandle(proc);
            return SuspendStatus::failed;
        }

        const std::string proc_name = freeze_detail::query_process_filename(proc);
        if (!bosskey::boss_key::can_freeze_process(proc_name, cover_apps_raw)) {
            CloseHandle(proc);
            return SuspendStatus::skipped_protected;
        }

        const std::uint64_t creation_time = freeze_detail::query_process_creation_time(proc);
        if (!creation_time || (expected_creation && creation_time != expected_creation)) {
            CloseHandle(proc);
            return SuspendStatus::failed;
        }
        // Reserve storage before suspending so recording the handle cannot allocate.
        tracked_.reserve(tracked_.size() + 1);
        if (before_nt && !before_nt({pid, creation_time})) {
            CloseHandle(proc);
            return SuspendStatus::failed;
        }
        const LONG status = api.suspend_process(proc);
        if (status < 0) {
            CloseHandle(proc);
            return status == freeze_detail::kStatusAccessDenied
                ? SuspendStatus::access_denied
                : SuspendStatus::failed;
        }

        tracked_.push_back(TrackedProcess{
            pid, creation_time, proc, nullptr, FreezeMethod::nt_suspend, true});
        last_method_ = FreezeMethod::nt_suspend;
        return SuspendStatus::suspended;
    }

    std::vector<TrackedProcess> tracked_;
    FreezeMethod last_method_ = FreezeMethod::none;
    std::jthread probe_thread_;
    std::atomic<bool> probe_drained_{false};
};

} // namespace bosskey::win

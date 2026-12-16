#include "bosskey/windows/boss_key_form.hpp"
#include "bosskey/windows/boss_hotkeys.hpp"
#include "bosskey/windows/boss_perf.hpp"
#include "bosskey/windows/boss_windows.hpp"
#include "bosskey/windows/form_utils.hpp"
#include "bosskey/windows/tray_menu.hpp"
#include <shellapi.h>
#include <atomic>
#include <bit>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace {

constexpr wchar_t kWindowClass[] = L"BossKeyMainWindow";
constexpr wchar_t kRawInputWindowClass[] = L"BossKeyRawInputWindow";
constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kOpenSettings = WM_APP + 2;
constexpr UINT kToggle = WM_APP + 3;
constexpr UINT kResetHotkeys = WM_APP + 4;
constexpr UINT kAudioDone = WM_APP + 5;
constexpr UINT kTrayLost = WM_APP + 6;
constexpr int kTraySettings = 1;
constexpr int kTrayRestore = 2;
constexpr int kTrayExit = 3;
constexpr UINT_PTR kSettleTimer = 1;
constexpr UINT_PTR kTrayRetryTimer = 2;
constexpr UINT kSettleDelaysMs[] = {100u, 180u, 220u, 250u};
constexpr UINT kActiveWatchdogMs = 500u;

#ifndef WM_WTSSESSION_CHANGE
constexpr UINT WM_WTSSESSION_CHANGE = 0x02B1;
#endif
#ifndef NOTIFY_FOR_THIS_SESSION
constexpr DWORD NOTIFY_FOR_THIS_SESSION = 0;
#endif

[[nodiscard]] bool is_directory_writable(const std::filesystem::path& dir) noexcept {
    if (dir.empty()) return false;
    const std::filesystem::path probe =
        dir / (L".bosskey_probe_" + std::to_wstring(GetCurrentProcessId()) + L".tmp");
    const HANDLE h = CreateFileW(
        probe.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

[[nodiscard]] std::filesystem::path resolve_data_directory(const std::filesystem::path& exe_path) {
    const std::filesystem::path exe_dir = exe_path.parent_path();
    if (is_directory_writable(exe_dir)) {
        return exe_dir;
    }

    wchar_t local_app_data[32768]{};
    const DWORD len = GetEnvironmentVariableW(
        L"LOCALAPPDATA", local_app_data, static_cast<DWORD>(std::size(local_app_data)));
    if (len > 0 && len < std::size(local_app_data)) {
        std::filesystem::path fallback = std::filesystem::path(local_app_data) / L"BossKey";
        std::error_code ec;
        std::filesystem::create_directories(fallback, ec);
        if (!ec && is_directory_writable(fallback)) {
            const auto src_ini = exe_dir / L"boss_key.ini";
            const auto dst_ini = fallback / L"boss_key.ini";
            if (std::filesystem::is_regular_file(src_ini, ec) && !std::filesystem::exists(dst_ini, ec)) {
                std::filesystem::copy_file(src_ini, dst_ini, std::filesystem::copy_options::skip_existing, ec);
            }
            return fallback;
        }
    }
    return exe_dir;
}

void allow_uipi_message(HWND hwnd, UINT message) noexcept {
    if (!hwnd || !message) return;
    CHANGEFILTERSTRUCT filter{sizeof(CHANGEFILTERSTRUCT), 0};
    (void)ChangeWindowMessageFilterEx(hwnd, message, MSGFLT_ALLOW, &filter);
}

class WtsSessionNotifier {
public:
    void attach(HWND hwnd) noexcept {
        if (!hwnd || attached_) return;
        module_ = LoadLibraryW(L"wtsapi32.dll");
        if (!module_) return;
        using RegisterFn = BOOL(WINAPI*)(HWND, DWORD);
        const auto reg = std::bit_cast<RegisterFn>(GetProcAddress(module_, "WTSRegisterSessionNotification"));
        if (reg && reg(hwnd, NOTIFY_FOR_THIS_SESSION)) {
            hwnd_ = hwnd;
            attached_ = true;
        }
    }

    void detach() noexcept {
        if (attached_ && module_ && hwnd_) {
            using UnregisterFn = BOOL(WINAPI*)(HWND);
            const auto unreg = std::bit_cast<UnregisterFn>(
                GetProcAddress(module_, "WTSUnRegisterSessionNotification"));
            if (unreg) (void)unreg(hwnd_);
        }
        attached_ = false;
        hwnd_ = nullptr;
        if (module_) {
            FreeLibrary(module_);
            module_ = nullptr;
        }
    }

    ~WtsSessionNotifier() { detach(); }

private:
    HMODULE module_ = nullptr;
    HWND hwnd_ = nullptr;
    bool attached_ = false;
};

// Runs NIM_MODIFY Shell_NotifyIconW updates off the UI thread so Explorer's taskbar
// rebuild during fullscreen game transitions can never stall BossKey's cover UI.
class AsyncTrayUpdater {
public:
    ~AsyncTrayUpdater() { stop(); }

    void enqueue_modify(const NOTIFYICONDATAW& data) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = false;
            pending_ = data;
            if (!worker_.joinable()) {
                worker_ = std::thread([this] { loop(); });
            }
        }
        cv_.notify_one();
    }

    void stop() noexcept {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            pending_.reset();
        }
        cv_.notify_one();
        if (worker_.joinable()) {
            worker_.join();
        }
    }

private:
    void loop() noexcept {
        for (;;) {
            NOTIFYICONDATAW data{};
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [&] { return stopping_ || pending_.has_value(); });
                if (stopping_) break;
                data = *pending_;
                pending_.reset();
            }
            const double t0 = bosskey::win::qpc_now_ms();
            if (!Shell_NotifyIconW(NIM_MODIFY, &data))
                (void)PostMessageW(data.hWnd, kTrayLost, 0, 0);
            const double dt = bosskey::win::qpc_now_ms() - t0;
            bosskey::win::BossPerfLogger::instance().logf("TRAY_MODIFY_DONE dt=%.1fms", dt);
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    std::optional<NOTIFYICONDATAW> pending_;
    bool stopping_ = false;
    std::thread worker_;
};

class BossKeyApp {
public:
    explicit BossKeyApp(HINSTANCE instance) : instance_(instance) {}

    ~BossKeyApp() {
        cleanup();
    }

    int run() {
        wchar_t path[32768]{};
        const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        if (!length || length >= std::size(path)) return 1;
        exe_path_ = path;
        const std::filesystem::path data_dir = resolve_data_directory(exe_path_);
        data_dir_ = data_dir;
        settings_path_ = data_dir / L"boss_key.ini";
        controller_.set_recovery_path(data_dir / L"boss_recovery.ini");
        controller_.set_rotation_path(data_dir / L"scene_rotation.bin");

        WNDCLASSW wc{};
        wc.hInstance = instance_;
        wc.lpfnWndProc = &window_proc;
        wc.lpszClassName = kWindowClass;
        if (!RegisterClassW(&wc)) return 1;
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kWindowClass, L"Boss Key", WS_POPUP,
                                  0, 0, 0, 0, nullptr, nullptr, instance_, this);
        if (!window_) return 1;

        tray_icon_ = static_cast<HICON>(LoadImageW(
            instance_, MAKEINTRESOURCEW(1), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
        if (tray_icon_) {
            tray_icon_owned_ = true;
        } else {
            tray_icon_ = LoadIconW(instance_, MAKEINTRESOURCEW(1));
        }

        taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
        allow_uipi_message(window_, taskbar_created_);
        allow_uipi_message(window_, kOpenSettings);
        controller_.set_audio_notify_window(window_, kAudioDone);

        if (!start_hook_thread()) {
            MessageBoxW(nullptr, L"Не вдалося ввімкнути гарячі клавіші.",
                        L"BossKey", MB_OK | MB_ICONWARNING);
            return 1;
        }
        wts_notifier_.attach(window_);

        // Fail-closed startup recovery: keep any orphaned windows/audio hidden & muted
        // until the user explicitly chooses "Відновити вікна та звук".
        (void)controller_.load_pending_recovery();
        register_tray();

        settings_.set_callbacks(
            [this](const bosskey::boss_key::BossKeyConfig& config) {
                controller_.set_config(config);
                if (!controller_.active()) {
                    controller_.invalidate_cover();
                    controller_.prepare_cover(instance_, allow_capture_);
                }
            },
            [this] { restore(); });
        reload_settings();
        controller_.prepare_cover(instance_, allow_capture_);

        MSG msg{};
        BOOL result;
        double last_dispatch_end = 0.0;
        while ((result = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
            const bool log_perf = bosskey::win::BossPerfLogger::instance().enabled() &&
                controller_.active() &&
                bosskey::win::BossPerfLogger::instance().ms_since_activation() < 30000.0;
            const double t_before = log_perf ? bosskey::win::qpc_now_ms() : 0.0;
            if (log_perf && last_dispatch_end > 0.0) {
                const double wait_dt = t_before - last_dispatch_end;
                if (wait_dt > 120.0) {
                    bosskey::win::BossPerfLogger::instance().logf(
                        "GETMSG_GAP dt=%.1fms next_msg=0x%04X", wait_dt, msg.message);
                }
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (log_perf) {
                const double t_after = bosskey::win::qpc_now_ms();
                const double mdt = t_after - t_before;
                if (mdt > 40.0) {
                    bosskey::win::BossPerfLogger::instance().logf(
                        "MSG_SLOW msg=0x%04X wp=0x%llX dt=%.1fms",
                        msg.message, static_cast<unsigned long long>(msg.wParam), mdt);
                }
                last_dispatch_end = t_after;
            } else {
                last_dispatch_end = 0.0;
            }
        }
        return result < 0 ? 1 : static_cast<int>(msg.wParam);
    }

private:
    void cleanup() noexcept {
        if (cleaned_up_) return;
        cleaned_up_ = true;
        stop_settle_timer();
        stop_active_win_events();
        stop_hook_thread();
        tray_updater_.stop();
        wts_notifier_.detach();
        controller_.shutdown();
        settings_.destroy();
        if (window_) {
            (void)update_tray(NIM_DELETE);
            DestroyWindow(window_);
            window_ = nullptr;
        }
        if (tray_icon_ && tray_icon_owned_) {
            DestroyIcon(tray_icon_);
            tray_icon_ = nullptr;
        }
    }

    // Fail-closed teardown for Windows shutdown/logoff/restart: never exposes hidden
    // windows, never drops covers, and never unmutes/resumes hidden apps during shutdown.
    void cleanup_for_endsession() noexcept {
        if (cleaned_up_) return;
        cleaned_up_ = true;
        stop_settle_timer();
        stop_active_win_events();
        stop_hook_thread();
        tray_updater_.stop();
        wts_notifier_.detach();
        controller_.shutdown_for_endsession();
        if (window_) {
            (void)update_tray(NIM_DELETE);
        }
    }

    void start_active_win_events() noexcept {
        stop_active_win_events();
        const DWORD target_pid = controller_.target_pid();
        if (target_pid != 0 && target_pid != GetCurrentProcessId()) {
            target_show_event_hook_ = SetWinEventHook(
                EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, &win_event_proc,
                target_pid, 0, WINEVENT_OUTOFCONTEXT);
        }
        foreground_event_hook_ = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &win_event_proc,
            0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        capture_event_hook_ = SetWinEventHook(
            EVENT_SYSTEM_CAPTURESTART, EVENT_SYSTEM_CAPTURESTART, nullptr, &win_event_proc,
            0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        shell_switch_event_hook_ = SetWinEventHook(
            EVENT_SYSTEM_SWITCHSTART, EVENT_SYSTEM_MINIMIZEEND, nullptr, &win_event_proc,
            0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }

    void stop_active_win_events() noexcept {
        if (target_show_event_hook_) {
            UnhookWinEvent(target_show_event_hook_);
            target_show_event_hook_ = nullptr;
        }
        if (foreground_event_hook_) {
            UnhookWinEvent(foreground_event_hook_);
            foreground_event_hook_ = nullptr;
        }
        if (capture_event_hook_) {
            UnhookWinEvent(capture_event_hook_);
            capture_event_hook_ = nullptr;
        }
        if (shell_switch_event_hook_) {
            UnhookWinEvent(shell_switch_event_hook_);
            shell_switch_event_hook_ = nullptr;
        }
    }

    void drain_queued_toggles() noexcept {
        if (!window_) return;
        MSG discard{};
        while (PeekMessageW(&discard, window_, kToggle, kToggle, PM_REMOVE)) {}
    }

    bool start_hook_thread() {
        const HANDLE ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ready_event) return false;

        hook_target_window_.store(window_, std::memory_order_release);
        hook_installed_.store(false, std::memory_order_release);
        hook_tid_.store(0, std::memory_order_release);
        active_ = this;

        try {
            hook_thread_ = std::jthread([this, ready_event](std::stop_token stop) {
                // Force creation of the thread message queue before signalling readiness.
                MSG msg{};
                PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
                hook_tid_.store(GetCurrentThreadId(), std::memory_order_release);

                // Prefer Raw Input (RIDEV_INPUTSINK) on a dedicated message-only window:
                // unlike WH_KEYBOARD_LL, Windows never evicts Raw Input on LowLevelHooksTimeout,
                // it adds zero latency to system input, and it works reliably even over games
                // or while a suspended process holds a stalled low-level hook.
                WNDCLASSW rwc{};
                rwc.hInstance = instance_;
                rwc.lpfnWndProc = &raw_input_proc;
                rwc.lpszClassName = kRawInputWindowClass;
                (void)RegisterClassW(&rwc);

                HWND raw_hwnd = CreateWindowExW(
                    0, kRawInputWindowClass, L"", 0, 0, 0, 0, 0,
                    HWND_MESSAGE, nullptr, instance_, this);
                bool raw_registered = false;
                if (raw_hwnd) {
                    RAWINPUTDEVICE rid{};
                    rid.usUsagePage = 0x01; // HID_USAGE_PAGE_GENERIC
                    rid.usUsage = 0x06;     // HID_USAGE_GENERIC_KEYBOARD
                    rid.dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
                    rid.hwndTarget = raw_hwnd;
                    raw_registered = (RegisterRawInputDevices(&rid, 1, sizeof(rid)) != FALSE);
                }

                HHOOK fallback_hook = nullptr;
                if (!raw_registered) {
                    if (raw_hwnd) {
                        DestroyWindow(raw_hwnd);
                        raw_hwnd = nullptr;
                    }
                    // Only the synchronous fallback is subject to LowLevelHooksTimeout.
                    (void)SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
                    fallback_hook = SetWindowsHookExW(WH_KEYBOARD_LL, &keyboard_proc, instance_, 0);
                }

                hook_installed_.store(raw_registered || fallback_hook != nullptr, std::memory_order_release);
                SetEvent(ready_event);
                if (!raw_registered && !fallback_hook) return;

                while (!stop.stop_requested() && GetMessageW(&msg, nullptr, 0, 0) > 0) {
                    if (msg.message == kResetHotkeys) {
                        hotkeys_.reset();
                        continue;
                    }
                    DispatchMessageW(&msg);
                }

                if (raw_registered) {
                    RAWINPUTDEVICE rid{};
                    rid.usUsagePage = 0x01;
                    rid.usUsage = 0x06;
                    rid.dwFlags = RIDEV_REMOVE;
                    rid.hwndTarget = nullptr;
                    (void)RegisterRawInputDevices(&rid, 1, sizeof(rid));
                }
                if (raw_hwnd) {
                    DestroyWindow(raw_hwnd);
                }
                if (fallback_hook) {
                    UnhookWindowsHookEx(fallback_hook);
                }
            });
        } catch (...) {
            CloseHandle(ready_event);
            active_ = nullptr;
            hook_target_window_.store(nullptr, std::memory_order_release);
            return false;
        }

        const DWORD waited = WaitForSingleObject(ready_event, 3000);
        const bool started = waited == WAIT_OBJECT_0 && hook_installed_.load(std::memory_order_acquire);
        if (!started) stop_hook_thread();
        CloseHandle(ready_event);
        return started;
    }

    void stop_hook_thread() noexcept {
        hook_thread_.request_stop();
        hook_target_window_.store(nullptr, std::memory_order_release);
        const DWORD tid = hook_tid_.load(std::memory_order_acquire);
        if (tid != 0) {
            (void)PostThreadMessageW(tid, WM_QUIT, 0, 0);
        }
        if (hook_thread_.joinable()) {
            hook_thread_.join();
        }
        hook_tid_.store(0, std::memory_order_release);
        hook_installed_.store(false, std::memory_order_release);
        active_ = nullptr;
    }

    void reset_hotkeys_async() noexcept {
        const DWORD tid = hook_tid_.load(std::memory_order_acquire);
        if (tid != 0) {
            (void)PostThreadMessageW(tid, kResetHotkeys, 0, 0);
        }
    }

    void reload_settings() {
        bosskey::IniDocument ini;
        (void)ini.load(settings_path_);
        bosskey::boss_key::BossKeyConfig config;
        config.load_from_ini(ini);
        controller_.set_config(std::move(config));
        allow_capture_ = !ini.get_bool("General", "CaptureProtection", true);
        const bool debug_timing = ini.get_bool("General", "DebugTiming", false);
        bosskey::win::BossPerfLogger::instance().configure(
            debug_timing, data_dir_.empty() ? std::filesystem::path{} : (data_dir_ / L"boss_perf.log"));
        controller_.set_capture_allowed(allow_capture_);
        settings_.set_capture_allowed(allow_capture_);
    }

    NOTIFYICONDATAW make_tray_icon_data(const wchar_t* warning = nullptr) const {
        NOTIFYICONDATAW icon{};
        icon.cbSize = sizeof(icon);
        icon.hWnd = window_;
        icon.uID = 1;
        icon.uFlags = NIF_MESSAGE | NIF_TIP | NIF_ICON;
        icon.uCallbackMessage = kTrayMessage;
        icon.hIcon = tray_icon_ ? tray_icon_ : LoadIconW(instance_, MAKEINTRESOURCEW(1));
        wcscpy_s(icon.szTip, controller_.active()
                                 ? L"BossKey увімкнено (Ctrl + Alt)"
                                 : (controller_.has_pending_recovery()
                                        ? L"BossKey: виберіть «Відновити вікна та звук»"
                                        : L"BossKey (Ctrl + Alt)"));
        if (warning) {
            icon.uFlags |= NIF_INFO;
            icon.dwInfoFlags = NIIF_WARNING;
            wcscpy_s(icon.szInfoTitle, L"BossKey");
            wcscpy_s(icon.szInfo, warning);
        }
        return icon;
    }

    bool update_tray(DWORD operation, const wchar_t* warning = nullptr) const {
        NOTIFYICONDATAW icon = make_tray_icon_data(warning);
        return Shell_NotifyIconW(operation, &icon) != FALSE;
    }

    void register_tray() {
        if (cleaned_up_ || !window_) return;
        if (update_tray(NIM_ADD) || update_tray(NIM_MODIFY)) {
            KillTimer(window_, kTrayRetryTimer);
            if (controller_.recovery_error()) update_tray_async();
        } else {
            (void)SetTimer(window_, kTrayRetryTimer, 2000, nullptr);
        }
    }

    void update_tray_async(const wchar_t* warning = nullptr) {
        if (!warning && controller_.recovery_error()) {
            warning = L"Не вдалося прочитати або зберегти дані відновлення. Перевірте файл boss_recovery.ini.";
        }
        if (!window_) return;
        tray_updater_.enqueue_modify(make_tray_icon_data(warning));
    }

    void toggle(HWND pressed_window = nullptr) {
        const double posted_ms = last_toggle_post_ms_.exchange(0.0, std::memory_order_acq_rel);
        if (posted_ms > 0.0) {
            const double delay = bosskey::win::qpc_now_ms() - posted_ms;
            bosskey::win::BossPerfLogger::instance().logf(
                "TOGGLE_RECV active_before=%d queue_delay=%.2fms",
                controller_.active() ? 1 : 0, delay);
        }
        if (menu_open_) {
            pending_toggle_after_menu_ = true;
            bosskey::ui::win::TrayMenu::dismiss_active();
            return;
        }
        if (!controller_.active()) reload_settings();
        const HWND foreground = GetForegroundWindow();
        const bool same_target = pressed_window && pressed_window == foreground;
        const auto result = controller_.toggle(instance_, allow_capture_, false, foreground, same_target);
        if (result.session_busy) {
            update_tray_async(L"BossKey уже ввімкнено в іншій копії програми.");
        } else if (!result.toggled && result.window_restore_pending) {
            update_tray_async(L"Спочатку виберіть «Відновити вікна та звук» у меню трея.");
        } else if (result.toggled) {
            hook_active_mode_.store(result.now_active, std::memory_order_release);
            if (result.now_active) {
                settings_.hide(false);
                // Discard any panicked double-tap queued while activation was running.
                drain_queued_toggles();
                start_active_win_events();
                start_settle_timer();
            } else {
                stop_active_win_events();
                if (result.window_restore_pending) {
                    start_settle_timer();
                } else {
                    stop_settle_timer();
                }
            }
            const wchar_t* warning = nullptr;
            if (result.now_active) {
                if (result.cover_failed) {
                    warning = L"Не вдалося показати робоче вікно або сцену.";
                } else if (result.pause_failed && !result.uipi_blocked) {
                    warning = L"Не вдалося надіслати Esc. Гра може продовжувати працювати.";
                } else if (result.uipi_blocked > 0 && result.audio_failures > 0) {
                    warning = L"Деякі вікна програм, запущених від адміністратора, лишилися видимими. "
                              L"На частині пристроїв звук залишився ввімкненим.";
                } else if (result.uipi_blocked > 0) {
                    warning = L"Деякі вікна програм, запущених від адміністратора, лишилися видимими.";
                } else if (result.audio_failures > 0) {
                    warning = L"Не вдалося вимкнути звук на деяких пристроях.";
                }
            } else if (result.audio_failures > 0 && result.freeze_failures > 0) {
                warning = L"Не вдалося повністю відновити звук і роботу процесів. "
                          L"У треї виберіть «Відновити вікна та звук».";
            } else if (result.audio_failures > 0) {
                warning = L"Не вдалося відновити звук на деяких пристроях. "
                          L"У треї виберіть «Відновити вікна та звук».";
            } else if (result.freeze_failures > 0) {
                warning = L"Не вдалося відновити роботу процесу. "
                          L"У треї виберіть «Відновити вікна та звук».";
            }
            update_tray_async(warning);
        }
    }

    void start_settle_timer() noexcept {
        capture_warning_ = display_warning_ = false;
        settle_step_ = 0;
        if (window_) {
            (void)SetTimer(window_, kSettleTimer, kSettleDelaysMs[0], nullptr);
        }
    }

    void stop_settle_timer() noexcept {
        settle_step_ = 0;
        if (window_) {
            (void)KillTimer(window_, kSettleTimer);
        }
    }

    void restore() {
        stop_settle_timer();
        stop_active_win_events();
        const auto result = controller_.force_restore();
        hook_active_mode_.store(false, std::memory_order_release);
        if (result.window_restore_pending) start_settle_timer();
        const wchar_t* warning = nullptr;
        if (result.session_busy) {
            warning = L"Відновіть вікна з меню тієї копії BossKey, яка їх приховала.";
        } else if (result.audio_failures > 0 && result.freeze_failures > 0) {
            warning = L"Не вдалося повністю відновити звук і роботу процесів. Спробуйте ще раз.";
        } else if (result.audio_failures > 0) {
            warning = L"Не вдалося відновити звук на деяких пристроях. Спробуйте ще раз.";
        } else if (result.freeze_failures > 0) {
            warning = L"Не вдалося відновити роботу процесу. Спробуйте ще раз.";
        }
        update_tray_async(warning);
    }

    void on_audio_done(bool was_restore, int failures) {
        const bool had_error = controller_.recovery_error();
        controller_.on_audio_operation_done();
        if (was_restore || (!had_error && controller_.recovery_error())) update_tray_async();
        if (failures > 0) {
            update_tray_async(was_restore
                                  ? L"Не вдалося відновити звук на деяких пристроях. "
                                    L"У треї виберіть «Відновити вікна та звук»."
                                  : L"Не вдалося вимкнути звук на деяких пристроях.");
        }
    }

    void show_settings() {
        if (menu_open_) return;
        if (settings_.is_visible()) {
            (void)bosskey::ui::win::form_utils::activate_window_foreground(settings_.hwnd(), GetForegroundWindow());
            return;
        }
        if (!controller_.active()) reload_settings();
        settings_.show(GetForegroundWindow(), settings_path_, exe_path_, allow_capture_);
        if (settings_.capture_error())
            update_tray_async(L"Windows не підтвердила зміну захисту вікна налаштувань від захоплення.");
    }

    void tray_menu() {
        if (menu_open_) return;
        const HWND previous = GetForegroundWindow();
        POINT cursor{};
        GetCursorPos(&cursor);
        using Item = bosskey::ui::win::TrayMenuItem;
        menu_open_ = true;
        pending_toggle_after_menu_ = false;
        const int selected = bosskey::ui::win::TrayMenu::track(instance_, window_, cursor, {
            Item::action(kTraySettings, L"Налаштування"),
            Item::action(kTrayRestore, L"Відновити вікна та звук"),
            Item::separator(),
            Item::action(kTrayExit, L"Вийти"),
        }, allow_capture_, previous, [](int command) { return command == 0; });
        menu_open_ = false;
        if (std::exchange(pending_toggle_after_menu_, false)) {
            toggle();
            return;
        }
        if (selected == kTraySettings) show_settings();
        if (selected == kTrayRestore) restore();
        if (selected == kTrayExit) PostQuitMessage(0);
    }

    void sync_win_key_interaction() noexcept {
        const ULONGLONG tick = last_win_key_tick_.exchange(0, std::memory_order_acq_rel);
        if (tick != 0) {
            controller_.note_shell_interaction(tick);
        }
    }

    static void CALLBACK win_event_proc(HWINEVENTHOOK, DWORD event, HWND hwnd,
                                        LONG id_object, LONG id_child, DWORD, DWORD) {
        if (!active_ || !active_->controller_.active()) return;
        const bool log_perf = bosskey::win::BossPerfLogger::instance().enabled() &&
            bosskey::win::BossPerfLogger::instance().ms_since_activation() < 30000.0;
        const double t_ev0 = log_perf ? bosskey::win::qpc_now_ms() : 0.0;
        auto finish_log = [&]() noexcept {
            if (log_perf) {
                const double dt = bosskey::win::qpc_now_ms() - t_ev0;
                if (dt > 40.0) {
                    bosskey::win::BossPerfLogger::instance().logf(
                        "WINEVENT_SLOW ev=0x%04lX dt=%.1fms",
                        static_cast<unsigned long>(event), dt);
                }
            }
        };
        active_->sync_win_key_interaction();
        if (event == EVENT_SYSTEM_SWITCHSTART || event == EVENT_SYSTEM_SWITCHEND) {
            active_->controller_.note_shell_interaction();
            finish_log();
            return;
        }
        if (!hwnd) { finish_log(); return; }
        const bool suppress = active_->settings_.is_visible() || active_->menu_open_;
        if (event == EVENT_OBJECT_SHOW) {
            if (id_object != OBJID_WINDOW || id_child != CHILDID_SELF) { finish_log(); return; }
            active_->controller_.on_target_window_shown(
                hwnd, active_->instance_, active_->allow_capture_, suppress);
        } else if (event == EVENT_SYSTEM_CAPTURESTART) {
            const HWND root = GetAncestor(hwnd, GA_ROOT);
            if (bosskey::win::cover_detail::is_shell_ui_window(root ? root : hwnd)) {
                active_->controller_.note_shell_interaction();
            }
        } else if (event == EVENT_SYSTEM_MINIMIZEEND) {
            if (active_->controller_.is_past_activation_settle() &&
                !active_->controller_.owns_window(hwnd) &&
                bosskey::win::cover_detail::is_cursor_on_shell_ui()) {
                active_->controller_.note_shell_interaction();
            }
            active_->controller_.on_window_restored(
                hwnd, active_->instance_, active_->allow_capture_, suppress);
        } else if (event == EVENT_SYSTEM_FOREGROUND) {
            if (active_->controller_.is_past_activation_settle() &&
                !active_->controller_.owns_window(hwnd) &&
                bosskey::win::cover_detail::is_cursor_on_shell_ui()) {
                active_->controller_.note_shell_interaction();
            }
            active_->controller_.on_foreground_changed(
                hwnd, active_->instance_, active_->allow_capture_, suppress);
        }
        finish_log();
    }

    static LRESULT CALLBACK raw_input_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            auto* data = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data->lpCreateParams));
        }
        auto* self = reinterpret_cast<BossKeyApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_INPUT_DEVICE_CHANGE && self && wp == GIDC_REMOVAL) {
            self->hotkeys_.remove_device(reinterpret_cast<HANDLE>(lp));
            return 0;
        }
        if (message == WM_INPUT && self) {
            RAWINPUT raw{};
            UINT size = sizeof(raw);
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT,
                                &raw, &size, sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1) &&
                raw.header.dwType == RIM_TYPEKEYBOARD) {
                const bool active_mode = self->hook_active_mode_.load(std::memory_order_acquire);
                self->hotkeys_.set_require_clean_chord_release(active_mode);
                const auto res = self->hotkeys_.handle_raw_input(raw);
                if (active_mode && res.is_shell_nav) {
                    self->last_win_key_tick_.store(GetTickCount64(), std::memory_order_release);
                }
                if (res.decision.trigger) {
                    if (const HWND target = self->hook_target_window_.load(std::memory_order_acquire)) {
                        self->last_toggle_post_ms_.store(bosskey::win::qpc_now_ms(), std::memory_order_release);
                        bosskey::win::BossPerfLogger::instance().logf(
                            "RAW_TOGGLE_POST active=%d", active_mode ? 1 : 0);
                        PostMessageW(target, kToggle, 0, reinterpret_cast<LPARAM>(GetForegroundWindow()));
                    }
                }
            }
            return DefWindowProcW(hwnd, message, wp, lp);
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    }

    static LRESULT CALLBACK keyboard_proc(int code, WPARAM wp, LPARAM lp) {
        if (code == HC_ACTION && active_) {
            const auto& event = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
            const bool active_mode = active_->hook_active_mode_.load(std::memory_order_acquire);
            if (active_mode && (event.flags & LLKHF_INJECTED) == 0 &&
                (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN)) {
                const bool alt_down = ((event.flags & LLKHF_ALTDOWN) != 0) ||
                    (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                const bool ctrl_shift_down =
                    (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0 &&
                    (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                const bool is_shell_nav =
                    event.vkCode == VK_LWIN || event.vkCode == VK_RWIN ||
                    (alt_down && (event.vkCode == VK_TAB || event.vkCode == VK_ESCAPE)) ||
                    (ctrl_shift_down && event.vkCode == VK_ESCAPE);
                if (is_shell_nav) {
                    active_->last_win_key_tick_.store(GetTickCount64(), std::memory_order_release);
                }
            }
            active_->hotkeys_.set_require_clean_chord_release(active_mode);
            const auto decision = active_->hotkeys_.handle_hook_event(wp, event);
            if (decision.trigger) {
                if (const HWND target = active_->hook_target_window_.load(std::memory_order_acquire)) {
                    active_->last_toggle_post_ms_.store(bosskey::win::qpc_now_ms(), std::memory_order_release);
                    bosskey::win::BossPerfLogger::instance().logf(
                        "HOOK_TOGGLE_POST active=%d", active_mode ? 1 : 0);
                    PostMessageW(target, kToggle, 0, reinterpret_cast<LPARAM>(GetForegroundWindow()));
                }
            }
            if (decision.swallow) return 1;
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }

    static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            auto* data = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data->lpCreateParams));
        }
        auto* self = reinterpret_cast<BossKeyApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, message, wp, lp);
        if (self->taskbar_created_ && message == self->taskbar_created_) {
            self->register_tray();
            return 0;
        }
        switch (message) {
        case kToggle:
            self->toggle(reinterpret_cast<HWND>(lp));
            return 0;
        case kAudioDone:
            self->on_audio_done(wp != 0, static_cast<int>(lp));
            return 0;
        case kOpenSettings:
            self->show_settings();
            return 0;
        case kTrayLost:
            (void)SetTimer(hwnd, kTrayRetryTimer, 2000, nullptr);
            return 0;
        case kTrayMessage:
            if (lp == WM_LBUTTONUP) self->show_settings();
            if (lp == WM_RBUTTONUP) self->tray_menu();
            return 0;
        case WM_TIMER:
            if (wp == kTrayRetryTimer) {
                self->register_tray();
                return 0;
            }
            if (wp == kSettleTimer) {
                KillTimer(hwnd, kSettleTimer);
                bool keep_checking = true;
                const bool in_fast_phase = (self->settle_step_ < std::size(kSettleDelaysMs));
                const bool final_step = (self->settle_step_ + 1 >= std::size(kSettleDelaysMs));
                if (self->controller_.active()) {
                    self->sync_win_key_interaction();
                    const bool log_perf = bosskey::win::BossPerfLogger::instance().enabled() &&
                        bosskey::win::BossPerfLogger::instance().ms_since_activation() < 30000.0;
                    const double ts0 = log_perf ? bosskey::win::qpc_now_ms() : 0.0;
                    const bool had_error = self->controller_.recovery_error();
                    self->controller_.settle_active(
                        self->instance_, self->allow_capture_,
                        self->settings_.is_visible() || self->menu_open_,
                        in_fast_phase);
                    if (!had_error && self->controller_.recovery_error()) self->update_tray_async();
                    const bool capture = self->controller_.capture_error();
                    const bool display = self->controller_.display_error();
                    if (display && !self->display_warning_)
                        self->update_tray_async(L"Проблема з відображенням шторки. Перевірте всі монітори.");
                    if (capture && !self->capture_warning_)
                        self->update_tray_async(L"Windows не підтвердила зміну захисту від захоплення екрана.");
                    self->capture_warning_ = capture;
                    self->display_warning_ = display;
                    if (log_perf) {
                        const double sdt = bosskey::win::qpc_now_ms() - ts0;
                        if (sdt > 40.0) {
                            bosskey::win::BossPerfLogger::instance().logf(
                                "SETTLE_SLOW step=%zu dt=%.1fms", self->settle_step_, sdt);
                        }
                    }
                    if (in_fast_phase) ++self->settle_step_;
                    const UINT next_delay = (self->settle_step_ < std::size(kSettleDelaysMs))
                        ? kSettleDelaysMs[self->settle_step_]
                        : kActiveWatchdogMs;
                    (void)SetTimer(hwnd, kSettleTimer, next_delay, nullptr);
                    return 0;
                }
                keep_checking = self->controller_.settle_restore(final_step);
                ++self->settle_step_;
                if (!keep_checking) {
                    self->update_tray_async();
                } else if (self->settle_step_ < std::size(kSettleDelaysMs)) {
                    (void)SetTimer(hwnd, kSettleTimer, kSettleDelaysMs[self->settle_step_], nullptr);
                } else if (!self->controller_.active()) {
                    self->update_tray_async(
                        L"Не вдалося повернути деякі вікна. У треї виберіть «Відновити вікна та звук».");
                }
                return 0;
            }
            break;
        case WM_DEVICECHANGE:
            self->controller_.on_device_change();
            return TRUE;
        case WM_DISPLAYCHANGE:
            self->controller_.on_display_change(self->instance_, self->allow_capture_);
            return 0;
        case WM_WTSSESSION_CHANGE:
        case WM_POWERBROADCAST:
            self->reset_hotkeys_async();
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (wp != FALSE) {
                self->cleanup_for_endsession();
            }
            return 0;
        case WM_CLOSE:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    }

    HINSTANCE instance_;
    inline static BossKeyApp* active_ = nullptr;
    HWND window_ = nullptr;
    HICON tray_icon_ = nullptr;
    bool tray_icon_owned_ = false;
    bool cleaned_up_ = false;
    bool capture_warning_ = false;
    bool display_warning_ = false;
    std::jthread hook_thread_;
    std::atomic<HWND> hook_target_window_{nullptr};
    std::atomic<DWORD> hook_tid_{0};
    std::atomic<bool> hook_installed_{false};
    std::atomic<bool> hook_active_mode_{false};
    std::atomic<ULONGLONG> last_win_key_tick_{0};
    std::atomic<double> last_toggle_post_ms_{0.0};
    HWINEVENTHOOK target_show_event_hook_ = nullptr;
    HWINEVENTHOOK foreground_event_hook_ = nullptr;
    HWINEVENTHOOK capture_event_hook_ = nullptr;
    HWINEVENTHOOK shell_switch_event_hook_ = nullptr;
    WtsSessionNotifier wts_notifier_;
    AsyncTrayUpdater tray_updater_;
    UINT taskbar_created_ = 0;
    bool allow_capture_ = false;
    bool menu_open_ = false;
    bool pending_toggle_after_menu_ = false;
    std::size_t settle_step_ = 0;
    std::filesystem::path exe_path_;
    std::filesystem::path data_dir_;
    std::filesystem::path settings_path_;
    bosskey::win::BossHotkeys hotkeys_;
    bosskey::win::BossKeyController controller_;
    bosskey::ui::win::BossKeySettingsForm settings_;
};

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    const HANDLE singleton = CreateMutexW(nullptr, FALSE, L"Local\\BossKeyStandaloneMutex");
    if (!singleton) return 1;
    const DWORD status = GetLastError();
    if (status == ERROR_ALREADY_EXISTS) {
        if (const HWND window = FindWindowW(kWindowClass, nullptr)) {
            PostMessageW(window, kOpenSettings, 0, 0);
        }
        CloseHandle(singleton);
        return 0;
    }

    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    int result;
    {
        BossKeyApp app(instance);
        result = app.run();
    }
    if (SUCCEEDED(com)) CoUninitialize();
    CloseHandle(singleton);
    return result;
}

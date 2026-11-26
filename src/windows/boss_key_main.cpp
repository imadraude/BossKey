#include "bosskey/windows/boss_key_form.hpp"
#include "bosskey/windows/boss_hotkeys.hpp"
#include "bosskey/windows/boss_windows.hpp"
#include "bosskey/windows/form_utils.hpp"
#include "bosskey/windows/tray_menu.hpp"
#include <shellapi.h>

namespace {

constexpr wchar_t kWindowClass[] = L"BossKeyMainWindow";
constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kOpenSettings = WM_APP + 2;
constexpr UINT kToggle = WM_APP + 3;
constexpr int kTraySettings = 1;
constexpr int kTrayRestore = 2;
constexpr int kTrayExit = 3;

class BossKeyApp {
public:
    explicit BossKeyApp(HINSTANCE instance) : instance_(instance) {}

    ~BossKeyApp() {
        if (keyboard_hook_) UnhookWindowsHookEx(keyboard_hook_);
        active_ = nullptr;
        controller_.shutdown();
        settings_.destroy();
        if (window_) {
            (void)update_tray(NIM_DELETE);
            DestroyWindow(window_);
        }
        if (tray_icon_ && tray_icon_owned_) {
            DestroyIcon(tray_icon_);
            tray_icon_ = nullptr;
        }
    }

    int run() {
        wchar_t path[32768]{};
        const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        if (!length || length >= std::size(path)) return 1;
        exe_path_ = path;
        settings_path_ = exe_path_.parent_path() / L"boss_key.ini";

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

        active_ = this;
        keyboard_hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, &keyboard_proc, instance_, 0);
        if (!keyboard_hook_) {
            MessageBoxW(nullptr, L"Не вдалося ввімкнути гарячі клавіші Boss Key.",
                        L"Boss Key", MB_OK | MB_ICONWARNING);
            return 1;
        }
        taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
        (void)update_tray(NIM_ADD);

        settings_.set_callbacks(
            [this](const bosskey::boss_key::BossKeyConfig& config) {
                controller_.set_config(config);
                if (!controller_.active()) {
                    controller_.invalidate_cover();
                    controller_.prepare_cover(instance_, exe_path_, allow_capture_);
                }
            },
            [this] { restore(); });
        reload_settings();
        controller_.prepare_cover(instance_, exe_path_, allow_capture_);

        MSG msg{};
        BOOL result;
        while ((result = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return result < 0 ? 1 : static_cast<int>(msg.wParam);
    }

private:
    void reload_settings() {
        bosskey::IniDocument ini;
        (void)ini.load(settings_path_);
        bosskey::boss_key::BossKeyConfig config;
        config.load_from_ini(ini);
        controller_.set_config(std::move(config));
        allow_capture_ = !ini.get_bool("General", "CaptureProtection", true);
        controller_.set_capture_allowed(allow_capture_);
        settings_.set_capture_allowed(allow_capture_);
    }

    bool update_tray(DWORD operation, const wchar_t* warning = nullptr) const {
        NOTIFYICONDATAW icon{};
        icon.cbSize = sizeof(icon);
        icon.hWnd = window_;
        icon.uID = 1;
        icon.uFlags = NIF_MESSAGE | NIF_TIP | NIF_ICON;
        icon.uCallbackMessage = kTrayMessage;
        icon.hIcon = tray_icon_ ? tray_icon_ : LoadIconW(instance_, MAKEINTRESOURCEW(1));
        wcscpy_s(icon.szTip, controller_.active() ? L"Boss Key активний (Pause / Ctrl+Alt)"
                                               : L"Boss Key (Pause / Ctrl+Alt)");
        if (warning) {
            icon.uFlags |= NIF_INFO;
            icon.dwInfoFlags = NIIF_WARNING;
            wcscpy_s(icon.szInfoTitle, L"Boss Key");
            wcscpy_s(icon.szInfo, warning);
        }
        return Shell_NotifyIconW(operation, &icon) != FALSE;
    }

    void toggle() {
        if (menu_open_) return;
        if (!controller_.active()) reload_settings();
        const auto result = controller_.toggle(instance_, exe_path_, allow_capture_);
        if (result.session_busy) {
            (void)update_tray(NIM_MODIFY, L"Boss Key уже активний в іншому екземплярі.");
        } else if (result.toggled) {
            if (result.now_active) settings_.hide(false);
            const wchar_t* warning = nullptr;
            if (result.now_active) {
                if (result.uipi_blocked > 0 && result.audio_failures > 0) {
                    warning = L"Не всі вікна (адміністратор) або аудіопристрої вдалося приховати.";
                } else if (result.uipi_blocked > 0) {
                    warning = L"Деякі вікна (запущені від адміністратора) не вдалося сховати.";
                } else if (result.audio_failures > 0) {
                    warning = L"Не всі аудіопристрої вдалося вимкнути.";
                }
            } else if (result.audio_failures > 0) {
                warning = L"Не всі аудіопристрої відновлено. Повторіть відновлення з трея.";
            }
            (void)update_tray(NIM_MODIFY, warning);
        }
    }

    void restore() {
        const auto result = controller_.force_restore();
        const wchar_t* warning = nullptr;
        if (result.session_busy) {
            warning = L"Відновіть вікна в екземплярі, який увімкнув Boss Key.";
        } else if (result.audio_failures > 0) {
            warning = L"Не всі аудіопристрої відновлено. Спробуйте ще раз.";
        }
        (void)update_tray(NIM_MODIFY, warning);
    }

    void show_settings() {
        if (menu_open_) return;
        if (settings_.is_visible()) {
            (void)bosskey::ui::win::form_utils::activate_window_foreground(settings_.hwnd(), GetForegroundWindow());
            return;
        }
        if (!controller_.active()) reload_settings();
        settings_.show(GetForegroundWindow(), settings_path_, exe_path_, allow_capture_);
    }

    void tray_menu() {
        if (menu_open_) return;
        const HWND previous = GetForegroundWindow();
        POINT cursor{};
        GetCursorPos(&cursor);
        using Item = bosskey::ui::win::TrayMenuItem;
        menu_open_ = true;
        const int selected = bosskey::ui::win::TrayMenu::track(instance_, window_, cursor, {
            Item::action(kTraySettings, L"Налаштування"),
            Item::action(kTrayRestore, L"Відновити вікна та звук"),
            Item::separator(),
            Item::action(kTrayExit, L"Вийти"),
        }, allow_capture_, previous, [](int command) { return command == 0; });
        menu_open_ = false;
        if (selected == kTraySettings) show_settings();
        if (selected == kTrayRestore) restore();
        if (selected == kTrayExit) PostQuitMessage(0);
    }

    static LRESULT CALLBACK keyboard_proc(int code, WPARAM wp, LPARAM lp) {
        if (code == HC_ACTION && active_) {
            const auto& event = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
            const auto decision = active_->hotkeys_.handle_hook_event(wp, event);
            if (decision.trigger) PostMessageW(active_->window_, kToggle, 0, 0);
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
            (void)self->update_tray(NIM_ADD);
            return 0;
        }
        switch (message) {
        case kToggle:
            self->toggle();
            return 0;
        case kOpenSettings:
            self->show_settings();
            return 0;
        case kTrayMessage:
            if (lp == WM_LBUTTONUP) self->show_settings();
            if (lp == WM_RBUTTONUP) self->tray_menu();
            return 0;
        case WM_DISPLAYCHANGE:
            self->controller_.on_display_change(self->instance_);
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
    HHOOK keyboard_hook_ = nullptr;
    UINT taskbar_created_ = 0;
    bool allow_capture_ = false;
    bool menu_open_ = false;
    std::filesystem::path exe_path_;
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

#include "bosskey/windows/boss_windows.hpp"
#include "bosskey/windows/boss_key_form.hpp"
#include "bosskey/windows/boss_hotkeys.hpp"
#include "bosskey/windows/tray_menu.hpp"
#include "bosskey/windows/win_utils.hpp"
#include <wrl/implements.h>
#include "bosskey/windows/workspaces.hpp"
#undef NDEBUG
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

namespace {

constexpr UINT kBlockMockWindow = WM_APP + 1;

class MockAudioEndpointVolume final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IAudioEndpointVolume> {
public:
    HRESULT set_mute_hr = S_OK;
    BOOL last_mute = TRUE;
    int set_mute_calls = 0;

    HRESULT STDMETHODCALLTYPE RegisterControlChangeNotify(IAudioEndpointVolumeCallback*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnregisterControlChangeNotify(IAudioEndpointVolumeCallback*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetChannelCount(UINT*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetMasterVolumeLevel(float, LPCGUID) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetMasterVolumeLevelScalar(float, LPCGUID) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetMasterVolumeLevel(float*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetMasterVolumeLevelScalar(float*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetChannelVolumeLevel(UINT, float, LPCGUID) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetChannelVolumeLevelScalar(UINT, float, LPCGUID) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetChannelVolumeLevel(UINT, float*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetChannelVolumeLevelScalar(UINT, float*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetMute(BOOL bMute, LPCGUID) override {
        ++set_mute_calls;
        if (SUCCEEDED(set_mute_hr)) last_mute = bMute;
        return set_mute_hr;
    }
    HRESULT STDMETHODCALLTYPE GetMute(BOOL* pbMute) override {
        if (!pbMute) return E_POINTER;
        *pbMute = last_mute;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVolumeStepInfo(UINT*, UINT*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE VolumeStepUp(LPCGUID) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE VolumeStepDown(LPCGUID) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetVolumeRange(float*, float*, float*) override { return E_NOTIMPL; }
};

class MockAudioDevice final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IMMDevice> {
public:
    DWORD state = DEVICE_STATE_ACTIVE;

    HRESULT STDMETHODCALLTYPE Activate(REFIID, DWORD, PROPVARIANT*, void**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE OpenPropertyStore(DWORD, IPropertyStore**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetId(LPWSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetState(DWORD* pdwState) override {
        if (!pdwState) return E_POINTER;
        *pdwState = state;
        return S_OK;
    }
};

struct DelayedAudio {
    inline static std::atomic<int> mutes{}, restores{}, recovered{};
    inline static std::atomic<bool> blocked{};
    bool muted = false;
    template<class Progress>
    int mute(Progress publish) {
        muted = true;
        publish(saved_device_ids());
        ++mutes;
        return 0;
    }
    int restore() {
        ++restores;
        while (blocked.load()) Sleep(1);
        muted = false;
        return 0;
    }
    std::vector<std::wstring> saved_device_ids() const {
        return muted ? std::vector<std::wstring>{L"live"} : std::vector<std::wstring>{};
    }
    static int unmute_device_ids(std::vector<std::wstring>& ids) {
        recovered += static_cast<int>(ids.size());
        ids.clear();
        return 0;
    }
};

class TestTransportOperation final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::WinRt | Microsoft::WRL::InhibitRoOriginateError>,
    ABI::Windows::Foundation::IAsyncOperation<bool>, IAsyncInfo> {
public:
    ABI::Windows::Foundation::AsyncStatus status = ABI::Windows::Foundation::AsyncStatus::Started;
    boolean result = false;

    HRESULT STDMETHODCALLTYPE get_Id(UINT32* value) override { *value = 1; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Status(ABI::Windows::Foundation::AsyncStatus* value) override {
        *value = status;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_ErrorCode(HRESULT* value) override { *value = E_FAIL; return S_OK; }
    HRESULT STDMETHODCALLTYPE Cancel() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Close() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Completed(ABI::Windows::Foundation::IAsyncOperationCompletedHandler<bool>*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE get_Completed(ABI::Windows::Foundation::IAsyncOperationCompletedHandler<bool>**) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetResults(boolean* value) override { *value = result; return S_OK; }
};

int run_mock_game(const wchar_t* ready_name,
                  const wchar_t* min_name,
                  const wchar_t* min_done_name,
                  const wchar_t* quit_name) {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        static bool reject_show = false;
        if (msg == WM_APP + 2) {
            reject_show = wp != 0;
            return 1;
        }
        if (reject_show && msg == WM_WINDOWPOSCHANGING) {
            reinterpret_cast<WINDOWPOS*>(lp)->flags &= ~SWP_SHOWWINDOW;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    };
    wc.hInstance = instance;
    wc.lpszClassName = L"BossKeyMockGame";
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return 1;
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_APPWINDOW, wc.lpszClassName, L"", WS_POPUP,
        0, 0, 800, 600, nullptr, nullptr, instance, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, SW_SHOW);

    const HANDLE ready_ev = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, ready_name);
    const HANDLE min_ev = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, min_name);
    const HANDLE min_done_ev = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, min_done_name);
    const HANDLE quit_ev = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, quit_name);
    if (!ready_ev || !min_ev || !min_done_ev || !quit_ev) {
        if (ready_ev) CloseHandle(ready_ev);
        if (min_ev) CloseHandle(min_ev);
        if (min_done_ev) CloseHandle(min_done_ev);
        if (quit_ev) CloseHandle(quit_ev);
        DestroyWindow(hwnd);
        return 1;
    }

    SetEvent(ready_ev);

    const HANDLE handles[2] = {min_ev, quit_ev};
    bool running = true;
    while (running) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            if (msg.message == kBlockMockWindow) {
                SetEvent(min_done_ev);
                WaitForSingleObject(min_ev, 3000);
                ResetEvent(min_ev);
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        const DWORD wait = MsgWaitForMultipleObjects(2, handles, FALSE, 30000, QS_ALLINPUT);
        if (wait == WAIT_OBJECT_0) {
            ResetEvent(min_ev);
            ShowWindow(hwnd, SW_MINIMIZE);
            SetEvent(min_done_ev);
        } else if (wait == WAIT_OBJECT_0 + 1 || wait == WAIT_FAILED || wait == WAIT_TIMEOUT) {
            running = false;
        }
    }

    DestroyWindow(hwnd);
    CloseHandle(ready_ev);
    CloseHandle(min_ev);
    CloseHandle(min_done_ev);
    CloseHandle(quit_ev);
    return 0;
}

bool is_above_in_zorder(HWND upper, HWND lower) noexcept {
    if (!upper || !lower || upper == lower) return false;
    for (HWND w = GetWindow(upper, GW_HWNDNEXT); w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (w == lower) return true;
    }
    return false;
}

template <typename Pred>
bool pump_until(Pred&& pred, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (pred()) return true;
        Sleep(10);
    }
    return pred();
}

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

    const bool passed = [&] {
        using Clock = std::chrono::steady_clock;
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        wchar_t path[32768]{};
        const DWORD size = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        if (!size || size >= std::size(path)) return false;
        const std::filesystem::path exe(path);

        bosskey::win::BossCoverOverlay overlay;
        if (!overlay.prepare(instance, {}, true)) return false;
        const HWND prepared = overlay.primary_hwnd();
        if (!prepared) return false;

        RECT cover_rc{};
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        const HMONITOR mon = MonitorFromWindow(prepared, MONITOR_DEFAULTTONEAREST);
        if (!GetWindowRect(prepared, &cover_rc) || !mon || !GetMonitorInfoW(mon, &mi)) {
            return false;
        }
        const RECT expected_rc = bosskey::win::cover_detail::target_rect_for_monitor(mi);
        if (!EqualRect(&cover_rc, &expected_rc)) {
            return false;
        }

        const auto has_extra_cover = [&] {
            for (HWND hwnd = FindWindowExW(nullptr, nullptr, L"StandaloneBossCover", nullptr); hwnd;
                 hwnd = FindWindowExW(nullptr, hwnd, L"StandaloneBossCover", nullptr)) {
                if (!overlay.owns(hwnd)) return true;
            }
            return false;
        };
        if (pump_until(has_extra_cover, std::chrono::milliseconds(350))) {
            std::cerr << "Prepared a second cover before the first activation.\n";
            return false;
        }

        const auto before_show = Clock::now();
        if (!overlay.show(instance, {}, true)) return false;
        const auto warmed_show = Clock::now() - before_show;
        if (overlay.primary_hwnd() != prepared || !IsWindowVisible(prepared)) return false;

        // Simulate a tray which stays hidden or behind another window after DXGI yields.
        // Use a separate mock work area even on desktops with no actual Explorer taskbar.
        const HWND surface = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"Mock work area", WS_POPUP,
            mi.rcMonitor.left, mi.rcMonitor.top, 320, 180, nullptr, nullptr, instance, nullptr);
        const HWND tray = CreateWindowExW(0, L"STATIC", L"Delayed tray", WS_POPUP,
            mi.rcMonitor.left, mi.rcMonitor.top + 180, 320, 40, nullptr, nullptr, instance, nullptr);
        const HWND blocker = CreateWindowExW(0, L"STATIC", L"Stale fullscreen window", WS_POPUP,
            mi.rcMonitor.left, mi.rcMonitor.top, 320, 220, nullptr, nullptr, instance, nullptr);
        if (!surface || !tray || !blocker) return false;
        ShowWindow(surface, SW_SHOWNOACTIVATE);
        const HWND focus = GetFocus();
        using bosskey::win::cover_detail::reveal_taskbar;
        if (reveal_taskbar(tray, surface, true) || IsWindowVisible(tray)) return false;
        if (!reveal_taskbar(tray, surface, false) || !IsWindowVisible(tray)) return false;
        SetWindowPos(blocker, HWND_TOP, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        if (!is_above_in_zorder(blocker, tray) || !reveal_taskbar(tray, surface, false) ||
            !is_above_in_zorder(tray, blocker) || (GetWindowLongPtrW(tray, GWL_EXSTYLE) & WS_EX_TOPMOST) ||
            GetFocus() != focus) {
            std::cerr << "Tray recovery changed focus or failed to restore window order.\n";
            return false;
        }
        DestroyWindow(blocker);
        DestroyWindow(tray);
        DestroyWindow(surface);

        const HWND ordinary = CreateWindowExW(0, L"STATIC", L"Ordinary window", WS_POPUP,
            10, 10, 120, 120, nullptr, nullptr, instance, nullptr);
        if (!ordinary) return false;
        const bool shown = SetWindowPos(ordinary, HWND_TOP, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW) != FALSE;
        const bool cover_topmost = (GetWindowLongPtrW(prepared, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        const bool cover_above_ordinary = is_above_in_zorder(prepared, ordinary);
        DestroyWindow(ordinary);
        if (!shown || !cover_topmost || !cover_above_ordinary) return false;

        overlay.hide();
        if (IsWindowVisible(prepared)) return false;
        const auto before_next = Clock::now();
        if (!overlay.show(instance, {}, true)) return false;
        const auto next_show = Clock::now() - before_next;
        const HWND next = overlay.primary_hwnd();
        if (next != prepared || !IsWindowVisible(next) || has_extra_cover()) return false;

        // Active decoy cover must resist Alt+F4 (WM_CLOSE), SC_CLOSE, SC_MINIMIZE, and external SW_HIDE.
        SendMessageW(next, WM_CLOSE, 0, 0);
        SendMessageW(next, WM_SYSCOMMAND, SC_CLOSE, 0);
        SendMessageW(next, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        ShowWindow(next, SW_HIDE);
        if (!IsWindow(next) || !IsWindowVisible(next) || IsIconic(next)) {
            std::cerr << "Active cover was dismissed or hidden by external close/minimize/hide.\n";
            return false;
        }
        // Use an explicit 1:1 logical viewport to exercise drag and context menu hit zones.
        {
            bosskey::win::LiveSceneSession view;
            constexpr auto kind = bosskey::boss_key::LiveSceneKind::winbox;
            if (!view.initialize(prepared, 1000, 640, kind, 0, 0, 3)) return false;
            view.on_left_click(672, 107);
            if (!view.dragging()) return false;
            (void)view.on_mouse_move(300, 200);
            view.end_drag();
            view.paint();
            if (view.desk_.panel.x != 278.f || view.desk_.panel.y != 189.f) return false;
            view.on_right_click(20, 20);
            view.paint();
            view.on_left_click(50, 32);
            if (view.desk_layout() != 0 || view.dragging()) return false;
            // The header starts immediately below the reflowed status bar.
            view.on_key_down(VK_OEM_3);
            for (auto [height, top] : {std::pair{640,549}, {720,569}, {768,617},
                                      {900,719}, {1080,854}, {1440,1199}}) {
                view.resize(1000, height);
                view.paint();
                view.on_left_click(80, top+4);
                if (!view.dragging() || view.desk_.dy != 4.f) return false;
                view.end_drag();
            }
            view.on_left_click(80, 1203);
            (void)view.on_mouse_move(80, 1120);
            view.end_drag();
            view.paint();
            view.on_left_click(80, 1120);
            if (!view.dragging() || view.desk_.dy != 4.f) return false;
            view.end_drag();
            view.on_key_down(VK_OEM_3);
            view.paint();
            if (view.console_open()) return false;
            view.resize(1024, 720);
            for(int id=17; id<=bosskey::boss_key::kLiveSceneCount; ++id) {
                view.set_scene(static_cast<bosskey::boss_key::LiveSceneKind>(id), 1, 0);
                view.on_key_down(VK_OEM_3);
                const auto lines=view.console_lines_.size();
                const int selected=view.selected_row_[0];
                const int reading=view.workspace_value(selected);
                for(int tab=0; tab<4; ++tab){
                    view.active_tab_=tab;
                    view.paint();
                    if(view.console_lines_.size()!=lines || view.selected_row_[0]!=selected ||
                       view.workspace_value(selected)!=reading || !view.cmd_history_.empty()) return false;
                }
            }
            view.destroy();
        }

        overlay.destroy();

        // Verify all interactive scenes initialize, render,
        // accept mouse/wheel/keyboard input, resist close/hide, and stop cleanly on hide.
        {
            bosskey::win::BossCoverOverlay live_overlay;
            for (int s = 1; s <= bosskey::boss_key::kLiveSceneCount; ++s) {
                const auto kind = static_cast<bosskey::boss_key::LiveSceneKind>(s);
                if (!live_overlay.show(instance, {}, true, bosskey::boss_key::CoverStyle::live, kind)) {
                    std::cerr << "Failed to show live sysadmin scene " << s << ".\n";
                    return false;
                }
                const HWND lh = live_overlay.primary_hwnd();
                if (!lh || !IsWindowVisible(lh) ||
                    (GetWindowLongPtrW(lh, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0) {
                    std::cerr << "Live sysadmin scene " << s << " window not topmost/visible.\n";
                    return false;
                }
                if (GetEnvironmentVariableW(L"BOSSKEY_BENCH_PAINT", nullptr, 0)) {
                    constexpr int frames = 10;
                    const auto start = std::chrono::steady_clock::now();
                    for (int frame = 0; frame < frames; ++frame)
                        RedrawWindow(lh, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                    const auto duration = std::chrono::steady_clock::now() - start;
                    std::cout << "paint_ms " << s << " "
                              << std::chrono::duration<double, std::milli>(duration).count() / frames << '\n';
                }
                if (GetEnvironmentVariableW(L"BOSSKEY_BENCH_PAINT", nullptr, 0)) {
                    const auto start = Clock::now();
                    for (int frame=0; frame<8; ++frame) {
                        SendMessageW(lh,WM_CHAR,L'x',0);
                        SendMessageW(lh,WM_KEYDOWN,VK_RETURN,0);
                        RedrawWindow(lh,nullptr,nullptr,RDW_INVALIDATE | RDW_UPDATENOW);
                    }
                    const auto elapsed = std::chrono::duration<double,std::milli>(Clock::now()-start);
                    std::cout << "console_ms " << s << " " << elapsed.count()/8 << std::endl;
                    SendMessageW(lh, WM_KEYDOWN, VK_OEM_3, 0);
                }
                for (int layout = 0; layout < 6; ++layout) {
                    SendMessageW(lh, WM_KEYDOWN, VK_F7, 0);
                    if (!RedrawWindow(lh, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW)) return false;
                }
                SendMessageW(lh, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(260, 190));
                RedrawWindow(lh, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                SendMessageW(lh, WM_KEYDOWN, VK_ESCAPE, 0);
                SendMessageW(lh, WM_KEYDOWN, VK_F8, 0);
                SendMessageW(lh, WM_CHAR, L'A', 0);
                RedrawWindow(lh, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                SendMessageW(lh, WM_KEYDOWN, VK_RETURN, 0);
                RedrawWindow(lh, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                // Exercise interaction, dropdown console, theme/env switch & live paint
                SendMessageW(lh, WM_MOUSEMOVE, 0, MAKELPARAM(220, 140));
                SendMessageW(lh, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(220, 140));
                SendMessageW(lh, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(220, 140));
                SendMessageW(lh, WM_KEYDOWN, VK_TAB, 0);
                SendMessageW(lh, WM_KEYDOWN, VK_OEM_3, 0); // open dropdown console
                SendMessageW(lh, WM_KEYDOWN, VK_TAB, 0);
                SendMessageW(lh, WM_KEYDOWN, VK_RETURN, 0);
                RedrawWindow(lh, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                SendMessageW(lh, WM_KEYDOWN, VK_OEM_3, 0); // close dropdown console
                SendMessageW(lh, WM_KEYDOWN, VK_F4, 0);    // cycle palette
                RedrawWindow(lh, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);

                SendMessageW(lh, WM_CLOSE, 0, 0);
                SendMessageW(lh, WM_SYSCOMMAND, SC_MINIMIZE, 0);
                if (!IsWindow(lh) || !IsWindowVisible(lh) || IsIconic(lh)) {
                    std::cerr << "Live sysadmin scene " << s << " was dismissed externally.\n";
                    return false;
                }
                live_overlay.hide();
                if (IsWindowVisible(lh)) {
                    std::cerr << "Live sysadmin scene " << s << " failed to hide.\n";
                    return false;
                }
            }
            live_overlay.destroy();
        }

        {
            const auto rotation_file = std::filesystem::temp_directory_path() / (name + L".rotation");
            auto read_state = [&] {
                bosskey::boss_key::LiveSceneQueue::Snapshot state{};
                std::ifstream file(rotation_file, std::ios::binary);
                file.read(reinterpret_cast<char*>(state.data()), static_cast<std::streamsize>(state.size()));
                return state;
            };
            for (int i=0; i<2; ++i) {
                bosskey::win::BossCoverOverlay session;
                session.set_rotation_path(rotation_file);
                if (!session.prepare(instance, {}, true) || !session.show(instance, {}, true)) return false;
                session.hide();
                const auto state = read_state();
                bosskey::boss_key::LiveSceneQueue queue;
                if (!queue.restore(state) || state[1] != i+1) return false;
            }
            std::filesystem::remove(rotation_file);
        }

        // Regression test: first activation from a cross-process foreground game,
        // DXGI minimizing the game after SW_HIDE, and Explorer re-raising the taskbar.
        const HWND behind_window = CreateWindowExW(0, L"STATIC", L"Background Browser", WS_POPUP,
            40, 40, 640, 480, nullptr, nullptr, instance, nullptr);
        const HWND topmost_taskbar = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"MockTaskbar", WS_POPUP,
            0, std::max<LONG>(0, mi.rcMonitor.bottom - 48),
            mi.rcMonitor.right - mi.rcMonitor.left, 48,
            nullptr, nullptr, instance, nullptr);
        if (!behind_window || !topmost_taskbar) {
            if (behind_window) DestroyWindow(behind_window);
            if (topmost_taskbar) DestroyWindow(topmost_taskbar);
            return false;
        }
        SetWindowPos(behind_window, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowPos(topmost_taskbar, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);

        const std::wstring pid_str = std::to_wstring(GetCurrentProcessId());
        const std::wstring ready_name = L"BossKeyTestReady_" + pid_str;
        const std::wstring min_name = L"BossKeyTestMin_" + pid_str;
        const std::wstring min_done_name = L"BossKeyTestMinDone_" + pid_str;
        const std::wstring quit_name = L"BossKeyTestQuit_" + pid_str;

        const HANDLE ready_ev = CreateEventW(nullptr, TRUE, FALSE, ready_name.c_str());
        const HANDLE min_ev = CreateEventW(nullptr, TRUE, FALSE, min_name.c_str());
        const HANDLE min_done_ev = CreateEventW(nullptr, TRUE, FALSE, min_done_name.c_str());
        const HANDLE quit_ev = CreateEventW(nullptr, TRUE, FALSE, quit_name.c_str());

        std::wstring cmd_line = L"\"" + exe.wstring() + L"\" --mock-game " +
            ready_name + L" " + min_name + L" " + min_done_name + L" " + quit_name;
        std::wstring desktop_name = name;

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.lpDesktop = desktop_name.data();
        PROCESS_INFORMATION pi{};

        bool regression_ok = ready_ev && min_ev && min_done_ev && quit_ev &&
            CreateProcessW(exe.c_str(), cmd_line.data(), nullptr, nullptr, FALSE, 0,
                           nullptr, nullptr, &si, &pi) != FALSE;

        HWND game_window = nullptr;
        if (regression_ok) {
            const bool ready = WaitForSingleObject(ready_ev, 3000) == WAIT_OBJECT_0;
            if (ready) {
                pump_until([&] {
                    game_window = FindWindowW(L"BossKeyMockGame", nullptr);
                    return game_window != nullptr && IsWindowVisible(game_window);
                }, std::chrono::milliseconds(1000));
            }
            regression_ok = (game_window != nullptr && IsWindowVisible(game_window));
            if (!regression_ok) {
                std::cerr << "Isolated regression: child mock game window did not become ready.\n";
            }
        }

        if (regression_ok) {
            bosskey::win::BossKeyController controller;
            bosskey::boss_key::BossKeyConfig cfg;
            cfg.cover_mode = bosskey::boss_key::CoverMode::image_only;
            cfg.mute_audio = false;
            cfg.pause_media = false;
            cfg.show_indicator = true;
            controller.set_config(cfg);

            const auto toggle_res = controller.toggle(instance, true, true, game_window);
            const bool hid_initially = toggle_res.toggled && toggle_res.now_active &&
                pump_until([&] { return !IsWindowVisible(game_window); },
                           std::chrono::milliseconds(1000));

            const HWND original_cover = controller.primary_cover_hwnd();
            assert(original_cover);
            controller.set_capture_allowed(false);
            DWORD affinity = 0;
            const bool protected_ok = GetWindowDisplayAffinity(original_cover, &affinity) && affinity == 0x11;
            assert(protected_ok || controller.capture_error());
            controller.set_capture_allowed(true);
            controller.on_display_change(instance, true);
            assert(controller.primary_cover_hwnd() != original_cover);
            assert(IsWindowVisible(controller.primary_cover_hwnd()) && !IsWindow(original_cover));
            assert(!IsWindowVisible(game_window));
            // Simulate DXGI re-minimizing the game window and Explorer re-raising the taskbar.
            SetEvent(min_ev);
            const bool simulated_min = WaitForSingleObject(min_done_ev, 2000) == WAIT_OBJECT_0;
            SetWindowPos(topmost_taskbar, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);

            controller.settle_active(instance, true, false);
            const bool rehid_after_settle = simulated_min && pump_until(
                [&] { return !IsWindowVisible(game_window); },
                std::chrono::milliseconds(1000));

            const HWND cover_hwnd = FindWindowW(L"StandaloneBossCover", nullptr);
            const HWND ind_hwnd = FindWindowW(L"StandaloneBossIndicator", nullptr);
            const bool cover_ok = cover_hwnd != nullptr &&
                controller.owns_window(cover_hwnd) &&
                IsWindowVisible(cover_hwnd) &&
                (GetWindowLongPtrW(cover_hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 &&
                is_above_in_zorder(cover_hwnd, behind_window);
            const bool indicator_ok = ind_hwnd != nullptr &&
                controller.owns_window(ind_hwnd) &&
                IsWindowVisible(ind_hwnd) &&
                is_above_in_zorder(ind_hwnd, cover_hwnd);

            (void)controller.deactivate(false);
            const bool restored_ok = pump_until(
                [&] { return IsWindowVisible(game_window) && !IsIconic(game_window); },
                std::chrono::milliseconds(1000)) &&
                (cover_hwnd == nullptr || !IsWindowVisible(cover_hwnd));

            if (!(hid_initially && rehid_after_settle && cover_ok && indicator_ok && restored_ok)) {
                std::cerr << "Isolated regression details: game=" << game_window
                          << " hid_initially=" << hid_initially
                          << " simulated_min=" << simulated_min
                          << " rehid_after_settle=" << rehid_after_settle
                          << " cover_ok=" << cover_ok
                          << " indicator_ok=" << indicator_ok
                          << " restored_ok=" << restored_ok << '\n';
            }

            controller.shutdown();
            regression_ok = hid_initially && rehid_after_settle && cover_ok && indicator_ok && restored_ok;
        }

        if (regression_ok) {
            bosskey::win::BossKeyController controller;
            bosskey::boss_key::BossKeyConfig cfg;
            cfg.cover_mode = bosskey::boss_key::CoverMode::hybrid;
            cfg.cover_app = "ahk_class BossKeyMockGame";
            cfg.mute_audio = false;
            cfg.pause_media = false;
            cfg.show_indicator = false;
            controller.set_config(cfg);

            // A matching app on this undisplayed desktop cannot take the foreground.
            SetWindowTextW(game_window, L"Mock cover app");
            const auto result = controller.toggle(instance, true, true, behind_window);
            const HWND fallback = FindWindowW(L"StandaloneBossCover", nullptr);
            regression_ok = bosskey::win::win_detail::get_window_title(game_window) == L"Mock cover app" &&
                result.now_active && GetForegroundWindow() != game_window &&
                fallback && controller.owns_window(fallback) && IsWindowVisible(fallback);
            if (!regression_ok) std::cerr << "Hybrid mode did not show its image after app activation failed.\n";
            controller.shutdown();
        }

        if (regression_ok) {
            bosskey::win::BossWindowManager windows;
            windows.begin(game_window);
            const bool hidden = windows.hide_window(game_window, true) &&
                pump_until([&] { return !IsWindowVisible(game_window); }, std::chrono::milliseconds(1000));
            ResetEvent(min_done_ev);
            const bool blocked = hidden && PostMessageW(game_window, kBlockMockWindow, 0, 0) &&
                WaitForSingleObject(min_done_ev, 1000) == WAIT_OBJECT_0;

            const bool retained = blocked && windows.force_restore() == 0 &&
                windows.captured_count() == 1 && !IsWindowVisible(game_window);
            SetEvent(min_ev);
            const bool recovered = blocked && pump_until([&] { return IsWindowVisible(game_window); },
                                                          std::chrono::milliseconds(1000)) &&
                windows.force_restore() == 1 && windows.captured_count() == 0;
            regression_ok = retained && recovered;
            if (!regression_ok) std::cerr << "Restore did not retain and confirm the delayed window.\n";
        }

        if (regression_ok) {
            const RECT monitor = mi.rcMonitor;
            const bool fullscreen_sized = SetWindowPos(game_window, nullptr, monitor.left, monitor.top,
                monitor.right - monitor.left, monitor.bottom - monitor.top,
                SWP_NOACTIVATE | SWP_NOZORDER) != FALSE;

            bosskey::win::BossWindowManager windows;
            windows.begin(game_window);
            const bool hidden = fullscreen_sized && windows.hide_window(game_window, true) &&
                pump_until([&] { return !IsWindowVisible(game_window) && IsIconic(game_window); },
                           std::chrono::milliseconds(1000));

            (void)windows.force_restore();
            const bool restored = pump_until([&] { return IsWindowVisible(game_window) && !IsIconic(game_window); },
                                             std::chrono::milliseconds(1000)) &&
                windows.confirm_restore() == 1 && windows.captured_count() == 0;
            regression_ok = hidden && restored;
            if (!regression_ok) {
                std::cerr << "Fullscreen-sized window: minimized and hidden=" << hidden
                          << ", restored=" << restored << '\n';
            }
        }

        // Regression test: visible window whose min_max changed must not permanently lock out BossKey.
        if (regression_ok) {
            ShowWindow(game_window, SW_SHOWMAXIMIZED);
            const bool became_max = pump_until([&] { return IsWindowVisible(game_window) && IsZoomed(game_window); },
                                               std::chrono::milliseconds(1000));
            bosskey::win::BossWindowManager windows;
            windows.begin(game_window);
            const bool hidden = became_max && windows.hide_window(game_window, true) &&
                pump_until([&] { return !IsWindowVisible(game_window); }, std::chrono::milliseconds(1000));
            (void)windows.force_restore();
            const bool visible_again = hidden && pump_until([&] { return IsWindowVisible(game_window); },
                                                            std::chrono::milliseconds(1000));
            // Simulate a window that refuses maximize / was restored to normal before settle finished.
            ShowWindow(game_window, SW_RESTORE);
            const bool became_normal = visible_again && pump_until(
                [&] { return IsWindowVisible(game_window) && !IsZoomed(game_window) && !IsIconic(game_window); },
                std::chrono::milliseconds(1000));
            const int cleared = windows.confirm_restore(true);
            regression_ok = became_normal && cleared == 1 && windows.captured_count() == 0;
            if (!regression_ok) {
                std::cerr << "Visible window with changed min_max remained stuck in restore queue.\n";
            }
        }

        // Regression test: fail-closed crash recovery keeps hidden window hidden on startup
        // and only reveals it when the user explicitly requests force_restore().
        if (regression_ok) {
            const auto rec_path = std::filesystem::temp_directory_path() /
                (L"bosskey-recovery-test-" + std::to_wstring(GetCurrentProcessId()) + L".ini");
            std::error_code rec_ec;
            std::filesystem::remove(rec_path, rec_ec);

            DWORD gpid = 0;
            (void)GetWindowThreadProcessId(game_window, &gpid);
            const std::uint64_t gct = bosskey::win::win_detail::get_process_creation_time(gpid);
            const bool hid_game = ShowWindowAsync(game_window, SW_HIDE) != FALSE &&
                pump_until([&] { return !IsWindowVisible(game_window); }, std::chrono::milliseconds(1000));

            bosskey::IniDocument rec_doc;
            rec_doc.set_int("Windows", "Count", 1);
            rec_doc.set_string("Windows", "W0",
                std::to_string(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(game_window))) + "," +
                std::to_string(gpid) + ",0," + std::to_string(gct));
            rec_doc.set_int("Audio", "Count", 0);
            const bool wrote_rec = hid_game && rec_doc.save(rec_path);

            bosskey::win::BossKeyController recovered_ctrl;
            recovered_ctrl.set_recovery_path(rec_path);
            const auto loaded = recovered_ctrl.load_pending_recovery();
            const bool stayed_hidden_on_startup = wrote_rec && loaded.had_state && !loaded.session_busy &&
                recovered_ctrl.has_pending_recovery() && !IsWindowVisible(game_window);

            assert(SendMessageW(game_window, WM_APP + 2, 1, 0));
            const auto denied = recovered_ctrl.force_restore();
            assert(denied.restored_count == 0 && denied.window_restore_pending);
            assert(!pump_until([&] { return IsWindowVisible(game_window) != FALSE; },
                               std::chrono::milliseconds(100)));
            assert(recovered_ctrl.settle_restore(true) && recovered_ctrl.has_pending_recovery());
            assert(SendMessageW(game_window, WM_APP + 2, 0, 0));
            assert(std::filesystem::exists(rec_path));
            (void)recovered_ctrl.force_restore();
            const bool came_back = stayed_hidden_on_startup &&
                pump_until([&] { return !recovered_ctrl.settle_restore() && IsWindowVisible(game_window); },
                           std::chrono::milliseconds(1000)) &&
                !recovered_ctrl.has_pending_recovery() &&
                !std::filesystem::exists(rec_path, rec_ec);
            regression_ok = came_back;
            if (!regression_ok) {
                std::cerr << "Fail-closed crash recovery check failed.\n";
            }
            std::filesystem::remove(rec_path, rec_ec);
        }

        if (regression_ok) {
            const auto file = std::filesystem::temp_directory_path() / (L"boss-exit-" + pid_str + L".ini");
            bosskey::win::BossKeyController exiting;
            bosskey::boss_key::BossKeyConfig cfg;
            cfg.cover_mode = bosskey::boss_key::CoverMode::disabled;
            cfg.mute_audio = cfg.pause_media = cfg.show_indicator = false;
            exiting.set_config(cfg);
            exiting.set_recovery_path(file);
            assert(exiting.toggle(instance, true, true, game_window).now_active);
            assert(pump_until([&]{ return !IsWindowVisible(game_window); }, std::chrono::milliseconds(1000)));
            assert(SendMessageW(game_window, WM_APP + 2, 1, 0));
            exiting.shutdown();
            assert(!IsWindowVisible(game_window) && std::filesystem::exists(file));
            assert(SendMessageW(game_window, WM_APP + 2, 0, 0));
            bosskey::IniDocument doc;
            assert(doc.load(file));
            const auto raw = doc.get_string("Windows", "W0");
            assert(!raw.empty());
            using Manager = bosskey::win::BossWindowManager;
            DWORD actual_pid = 0;
            GetWindowThreadProcessId(game_window, &actual_pid);
            const auto created = bosskey::win::win_detail::get_process_creation_time(actual_pid);
            assert(Manager::identify({game_window, actual_pid, 0}) == Manager::Identity::unknown);
            assert(Manager::identify({game_window, actual_pid, created + 1}) == Manager::Identity::replaced);
            assert(Manager::identify({game_window, actual_pid, created}) == Manager::Identity::original);
            doc.set_string("Windows", "W0", "1,1,0,1");
            for (int i = 1; i < 256; ++i) doc.set_string("Windows", "W" + std::to_string(i), "1,1,0,1");
            doc.set_int("Windows", "Count", 257);
            doc.set_string("Windows", "W256", raw);
            assert(doc.save(file));
            bosskey::win::BossKeyController restarted;
            restarted.set_recovery_path(file);
            assert(restarted.load_pending_recovery().had_state && !IsWindowVisible(game_window));
            (void)restarted.force_restore();
            assert(pump_until([&]{ return !restarted.settle_restore() && IsWindowVisible(game_window); },
                              std::chrono::milliseconds(1000)));
            assert(!std::filesystem::exists(file));

            std::ofstream(file, std::ios::binary).write("\xff\xfe[", 3);
            bosskey::win::BossKeyController damaged;
            damaged.set_recovery_path(file);
            assert(!damaged.load_pending_recovery().had_state);
            damaged.shutdown();
            assert(std::filesystem::file_size(file) == 3);
            std::filesystem::remove(file);

            // Make the temporary destination unavailable without filling the user's disk.
            auto blocked = file;
            blocked += L".tmp";
            assert(std::filesystem::create_directory(blocked));
            bosskey::win::BossKeyController no_disk;
            cfg.game_pause_mode = bosskey::boss_key::GamePauseMode::freeze_process;
            no_disk.set_config(cfg);
            no_disk.set_recovery_path(file);
            assert(no_disk.toggle(instance, true, true, game_window).now_active);
            assert(no_disk.recovery_error() && !no_disk.has_frozen_process());
            no_disk.settle_active(instance, true);
            assert(!no_disk.has_frozen_process());
            assert(std::filesystem::remove(blocked));
            no_disk.shutdown();
            assert(pump_until([&] { return IsWindowVisible(game_window) != FALSE; }, std::chrono::milliseconds(1000)));
            assert(!std::filesystem::exists(file));
        }

        // Regression test: fail-closed WM_ENDSESSION teardown must not expose hidden windows or drop cover.
        if (regression_ok) {
            bosskey::win::BossKeyController endsession_ctrl;
            bosskey::boss_key::BossKeyConfig cfg;
            cfg.cover_mode = bosskey::boss_key::CoverMode::image_only;
            cfg.mute_audio = false;
            cfg.pause_media = false;
            cfg.show_indicator = false;
            endsession_ctrl.set_config(cfg);
            const auto end_path = std::filesystem::temp_directory_path() / (L"boss-endsession-" + pid_str + L".ini");
            endsession_ctrl.set_recovery_path(end_path);

            const auto act = endsession_ctrl.toggle(instance, true, true, game_window);
            const bool hid = act.toggled && act.now_active &&
                pump_until([&] { return !IsWindowVisible(game_window); }, std::chrono::milliseconds(1000));
            const HWND cover_hwnd = FindWindowW(L"StandaloneBossCover", nullptr);
            endsession_ctrl.shutdown_for_endsession();
            const bool stayed_fail_closed = hid && !IsWindowVisible(game_window) &&
                cover_hwnd != nullptr && IsWindowVisible(cover_hwnd);
            if (!stayed_fail_closed) {
                std::cerr << "shutdown_for_endsession exposed hidden window or hid cover.\n";
                regression_ok = false;
            }
            assert(std::filesystem::exists(end_path));
            bosskey::win::BossKeyController after_logoff;
            after_logoff.set_recovery_path(end_path);
            assert(after_logoff.load_pending_recovery().had_state && !IsWindowVisible(game_window));
            (void)after_logoff.force_restore();
            assert(pump_until([&] { return !after_logoff.settle_restore() && IsWindowVisible(game_window); },
                              std::chrono::milliseconds(1000)));
            assert(!std::filesystem::exists(end_path));
        }

        // Integration test: hard pause (FreezeProcess) freezes via JobObjectFreezeInformation
        // (with cached job reuse), resumes cleanly on deactivate, and NtSuspendProcess fallback
        // still supports fail-closed crash recovery via boss_recovery.ini.
        if (regression_ok) {
            const auto freeze_rec_path = std::filesystem::temp_directory_path() /
                (L"bosskey-freeze-test-" + std::to_wstring(GetCurrentProcessId()) + L".ini");
            std::error_code rec_ec;
            std::filesystem::remove(freeze_rec_path, rec_ec);

            DWORD gpid = 0;
            (void)GetWindowThreadProcessId(game_window, &gpid);
            const std::uint64_t gct = bosskey::win::win_detail::get_process_creation_time(gpid);

            bosskey::win::BossKeyController freeze_ctrl;
            freeze_ctrl.set_recovery_path(freeze_rec_path);
            bosskey::boss_key::BossKeyConfig cfg;
            cfg.cover_mode = bosskey::boss_key::CoverMode::image_only;
            cfg.cover_app = "ahk_exe Code.exe";
            cfg.mute_audio = false;
            cfg.pause_media = false;
            cfg.show_indicator = false;
            cfg.game_pause_mode = bosskey::boss_key::GamePauseMode::freeze_process;
            freeze_ctrl.set_config(cfg);

            ResetEvent(min_ev);
            ResetEvent(min_done_ev);
            const auto act = freeze_ctrl.toggle(instance, true, true, game_window);
            const bool not_prematurely_frozen = act.toggled && act.now_active && !freeze_ctrl.has_frozen_process();
            const bool hid = not_prematurely_frozen &&
                pump_until([&] { return !IsWindowVisible(game_window); }, std::chrono::milliseconds(1000));
            const bool frozen_active = hid && pump_until([&] {
                freeze_ctrl.settle_active(instance, true, false, true);
                return freeze_ctrl.has_frozen_process();
            }, std::chrono::milliseconds(1200));
            const bool used_job_freeze = frozen_active &&
                (freeze_ctrl.last_freeze_method() == bosskey::win::BossProcessFreezer::FreezeMethod::job_freeze);
            // While frozen, signaling min_ev must NOT be processed by the mock game.
            SetEvent(min_ev);
            const bool stayed_frozen = used_job_freeze &&
                (WaitForSingleObject(min_done_ev, 150) == WAIT_TIMEOUT);

            const auto deact = freeze_ctrl.deactivate(false);
            const bool resumed_on_deact = stayed_frozen && deact.toggled && !deact.now_active &&
                deact.freeze_failures == 0 && !freeze_ctrl.has_frozen_process() &&
                (WaitForSingleObject(min_done_ev, 1500) == WAIT_OBJECT_0);
            // Restore window from the queued minimize event triggered above.
            ShowWindow(game_window, SW_RESTORE);
            const bool window_back = resumed_on_deact &&
                pump_until([&] { return IsWindowVisible(game_window) && !IsIconic(game_window); },
                           std::chrono::milliseconds(1000));
            freeze_ctrl.shutdown();

            // A failed journal write must prevent the NT fallback from suspending anything.
            {
                bosskey::win::BossProcessFreezer guarded;
                bool called = false;
                const auto rejected = guarded.suspend_process(gpid, "", false, gct, [&](auto entry) {
                    called = true;
                    assert(entry.pid == gpid && entry.process_creation_time == gct);
                    return false;
                });
                assert(called && rejected == bosskey::win::BossProcessFreezer::SuspendStatus::failed);
                assert(!guarded.has_frozen());
                assert(guarded.suspend_process(gpid, "", false, gct + 1) ==
                       bosskey::win::BossProcessFreezer::SuspendStatus::failed);
                assert(!guarded.has_frozen());
            }
            // Direct Job Freeze reuse check: repeated freeze/resume reuses the single Job Object.
            bool job_reuse_ok = false;
            if (window_back) {
                bosskey::win::BossProcessFreezer job_freezer;
                const auto s1 = job_freezer.suspend_process(gpid, "ahk_exe Code.exe", true);
                const bool f1 = (s1 == bosskey::win::BossProcessFreezer::SuspendStatus::suspended) &&
                    job_freezer.last_freeze_method() == bosskey::win::BossProcessFreezer::FreezeMethod::job_freeze &&
                    job_freezer.cached_job_count() == 1 && job_freezer.has_frozen();
                const int r1 = job_freezer.resume_all();
                const bool resumed_once = f1 && r1 == 0 && !job_freezer.has_frozen();
                const auto s2 = job_freezer.suspend_process(gpid, "ahk_exe Code.exe", true);
                const bool reused = resumed_once &&
                    (s2 == bosskey::win::BossProcessFreezer::SuspendStatus::suspended) &&
                    job_freezer.cached_job_count() == 1 && job_freezer.has_frozen();
                const int r2 = job_freezer.resume_all();
                job_reuse_ok = reused && r2 == 0 && !job_freezer.has_frozen();
                job_freezer.reset();
            }

            // Crash-recovery test for NtSuspendProcess fallback: fail-closed on startup, resumed on force_restore().
            bool crash_freeze_ok = false;
            if (job_reuse_ok) {
                ResetEvent(min_ev);
                ResetEvent(min_done_ev);
                bosskey::win::BossProcessFreezer crashed_freezer;
                const auto st = crashed_freezer.suspend_process(gpid, "ahk_exe Code.exe", false);
                const bool suspended = (st == bosskey::win::BossProcessFreezer::SuspendStatus::suspended) &&
                    crashed_freezer.last_freeze_method() == bosskey::win::BossProcessFreezer::FreezeMethod::nt_suspend &&
                    crashed_freezer.saved_processes().size() == 1;
                // Simulate abrupt BossKey crash by dropping handle without resuming.
                crashed_freezer.reset();

                bosskey::IniDocument crash_doc;
                crash_doc.set_int("Windows", "Count", 0);
                crash_doc.set_int("Audio", "Count", 0);
                crash_doc.set_int("Frozen", "Count", 1);
                crash_doc.set_string("Frozen", "P0", std::to_string(gpid) + "," + std::to_string(gct));
                const bool wrote_crash = suspended && crash_doc.save(freeze_rec_path);

                bosskey::win::BossKeyController recovery_ctrl;
                recovery_ctrl.set_recovery_path(freeze_rec_path);
                const auto loaded = recovery_ctrl.load_pending_recovery();
                SetEvent(min_ev);
                const bool stayed_frozen_on_load = wrote_crash && loaded.had_state &&
                    loaded.frozen_restored_attempted == 1 && recovery_ctrl.has_pending_recovery() &&
                    (WaitForSingleObject(min_done_ev, 150) == WAIT_TIMEOUT);

                const auto restored = recovery_ctrl.force_restore();
                crash_freeze_ok = stayed_frozen_on_load && restored.freeze_failures == 0 &&
                    (WaitForSingleObject(min_done_ev, 1500) == WAIT_OBJECT_0) &&
                    !recovery_ctrl.has_pending_recovery() &&
                    !std::filesystem::exists(freeze_rec_path, rec_ec);
                ShowWindow(game_window, SW_RESTORE);
                (void)pump_until([&] { return IsWindowVisible(game_window) && !IsIconic(game_window); },
                                 std::chrono::milliseconds(1000));
            }

            if (!window_back || !job_reuse_ok || !crash_freeze_ok) {
                std::cerr << "Hard pause (FreezeProcess) test details: hid=" << hid
                          << " frozen_active=" << frozen_active
                          << " used_job_freeze=" << used_job_freeze
                          << " stayed_frozen=" << stayed_frozen
                          << " resumed_on_deact=" << resumed_on_deact
                          << " window_back=" << window_back
                          << " job_reuse_ok=" << job_reuse_ok
                          << " crash_freeze_ok=" << crash_freeze_ok << '\n';
                regression_ok = false;
            }
            std::filesystem::remove(freeze_rec_path, rec_ec);
        }

        // Integration test: user-launched app via Start/Taskbar appears ABOVE the cover while
        // the cover stays visible above background windows and returns to TOPMOST once closed.
        if (regression_ok) {
            bosskey::win::BossKeyController controller;
            bosskey::boss_key::BossKeyConfig cfg;
            cfg.cover_mode = bosskey::boss_key::CoverMode::image_only;
            cfg.mute_audio = false;
            cfg.pause_media = false;
            cfg.show_indicator = false;
            controller.set_config(cfg);

            const auto act = controller.toggle(instance, true, true, game_window);
            const bool hid_game = act.toggled && act.now_active &&
                pump_until([&] { return !IsWindowVisible(game_window); }, std::chrono::milliseconds(1000));
            const HWND cover_hwnd = controller.primary_cover_hwnd();

            // Spawn a fresh cross-process work app after activation.
            const std::wstring wready_name = L"BossKeyWorkReady_" + pid_str;
            const std::wstring wmin_name = L"BossKeyWorkMin_" + pid_str;
            const std::wstring wmin_done_name = L"BossKeyWorkMinDone_" + pid_str;
            const std::wstring wquit_name = L"BossKeyWorkQuit_" + pid_str;
            const HANDLE wready_ev = CreateEventW(nullptr, TRUE, FALSE, wready_name.c_str());
            const HANDLE wmin_ev = CreateEventW(nullptr, TRUE, FALSE, wmin_name.c_str());
            const HANDLE wmin_done_ev = CreateEventW(nullptr, TRUE, FALSE, wmin_done_name.c_str());
            const HANDLE wquit_ev = CreateEventW(nullptr, TRUE, FALSE, wquit_name.c_str());

            std::wstring work_cmd = L"\"" + exe.wstring() + L"\" --mock-game " +
                wready_name + L" " + wmin_name + L" " + wmin_done_name + L" " + wquit_name;
            PROCESS_INFORMATION wpi{};
            const bool spawned_work = hid_game && cover_hwnd && wready_ev && wmin_ev && wmin_done_ev && wquit_ev &&
                CreateProcessW(exe.c_str(), work_cmd.data(), nullptr, nullptr, FALSE, 0,
                               nullptr, nullptr, &si, &wpi) != FALSE;

            HWND work_hwnd = nullptr;
            if (spawned_work && WaitForSingleObject(wready_ev, 3000) == WAIT_OBJECT_0) {
                pump_until([&] {
                    for (HWND w = FindWindowExW(nullptr, nullptr, L"BossKeyMockGame", nullptr); w;
                         w = FindWindowExW(nullptr, w, L"BossKeyMockGame", nullptr)) {
                        if (w != game_window && IsWindowVisible(w)) {
                            work_hwnd = w;
                            return true;
                        }
                    }
                    return false;
                }, std::chrono::milliseconds(1000));
            }

            bool smart_zorder_ok = false;
            if (work_hwnd) {
                ShowWindow(topmost_taskbar, SW_HIDE);
                // Unauthorized pre-existing background window must remain below cover.
                controller.on_foreground_changed(behind_window, instance, true, false);
                const bool behind_blocked = is_above_in_zorder(cover_hwnd, behind_window);

                // Keyboard launch without a taskbar click or a shell interaction hint.
                (void)pump_until([] { return false; }, std::chrono::milliseconds(420));
                SetWindowPos(work_hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                // An unrelated non-activating popup above the work window must not veto it.
                const HWND popup = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                    L"STATIC", L"Overlay", WS_POPUP, 40, 40, 200, 70, nullptr, nullptr, instance, nullptr);
                assert(popup && SetWindowPos(popup, HWND_TOP, 40, 40, 200, 70, SWP_SHOWWINDOW | SWP_NOACTIVATE));
                const UINT keep_rect = SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE;
                assert(SetWindowPos(work_hwnd, popup, 0, 0, 0, 0, keep_rect));
                assert(SetWindowPos(behind_window, work_hwnd, 0, 0, 0, 0, keep_rect));
                assert(is_above_in_zorder(popup, work_hwnd));
                controller.on_foreground_changed(work_hwnd, instance, true, false);
                controller.settle_active(instance, true, false, false);
                assert(is_above_in_zorder(work_hwnd, cover_hwnd));
                assert(is_above_in_zorder(cover_hwnd, behind_window));
                assert(!IsWindowVisible(game_window));

                DestroyWindow(popup);
                // Simulate the WM_ACTIVATE delivered when switching back without
                // a click. This desktop is isolated from the user's input queue.
                SetFocus(nullptr);
                SendMessageW(cover_hwnd, WM_ACTIVATE, WA_ACTIVE, reinterpret_cast<LPARAM>(work_hwnd));
                assert(GetFocus() == cover_hwnd);
                ValidateRect(cover_hwnd, nullptr);
                SendMessageW(GetFocus(), WM_CHAR, L'x', 1);
                assert(GetUpdateRect(cover_hwnd, nullptr, FALSE));
                assert(!IsWindowVisible(game_window));
                // User clicks a minimized window on Taskbar -> foreground event arrives while iconic,
                // then window unminimizes to top of Z-order and must appear ABOVE the cover via on_window_restored().
                ShowWindow(work_hwnd, SW_MINIMIZE);
                (void)pump_until([&] { return IsIconic(work_hwnd) != FALSE; }, std::chrono::milliseconds(1000));
                controller.note_shell_interaction();
                controller.on_foreground_changed(work_hwnd, instance, true, false);
                ShowWindow(work_hwnd, SW_RESTORE);
                (void)pump_until([&] { return IsWindowVisible(work_hwnd) && !IsIconic(work_hwnd); },
                                 std::chrono::milliseconds(1000));
                SetWindowPos(behind_window, work_hwnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                controller.on_window_restored(work_hwnd, instance, true, false);
                const bool work_above_cover = is_above_in_zorder(work_hwnd, cover_hwnd);
                const bool cover_still_visible = IsWindowVisible(cover_hwnd) != FALSE;
                const bool cover_still_above_behind = is_above_in_zorder(cover_hwnd, behind_window);
                const bool game_still_hidden = !IsWindowVisible(game_window);
                // Bury the allowed window under an ordinary unrelated one.
                SetWindowPos(work_hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                const bool buried = is_above_in_zorder(behind_window, work_hwnd);
                controller.settle_active(instance, true, false, true);
                const bool blocked_again = is_above_in_zorder(cover_hwnd, behind_window);

                // Once user closes work_hwnd, cover automatically returns to TOPMOST.
                SetEvent(wquit_ev);
                (void)WaitForSingleObject(wpi.hProcess, 3000);
                controller.settle_active(instance, true, false, false);
                const bool back_to_topmost = IsWindowVisible(cover_hwnd) &&
                    (GetWindowLongPtrW(cover_hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 &&
                    is_above_in_zorder(cover_hwnd, behind_window);

                smart_zorder_ok = behind_blocked && work_above_cover && cover_still_visible &&
                    cover_still_above_behind && game_still_hidden && buried && blocked_again && back_to_topmost;
                if (!smart_zorder_ok) {
                    std::cerr << "Smart cover z-order details: behind_blocked=" << behind_blocked
                              << " work_above_cover=" << work_above_cover
                              << " cover_still_visible=" << cover_still_visible
                              << " cover_still_above_behind=" << cover_still_above_behind
                              << " game_still_hidden=" << game_still_hidden
                              << " buried=" << buried << " blocked_again=" << blocked_again
                              << " back_to_topmost=" << back_to_topmost << '\n';
                }
            }
            if (wquit_ev) SetEvent(wquit_ev);
            if (wpi.hProcess) {
                if (WaitForSingleObject(wpi.hProcess, 2000) != WAIT_OBJECT_0) {
                    TerminateProcess(wpi.hProcess, 1);
                    WaitForSingleObject(wpi.hProcess, 1000);
                }
                CloseHandle(wpi.hProcess);
            }
            if (wpi.hThread) CloseHandle(wpi.hThread);
            if (wready_ev) CloseHandle(wready_ev);
            if (wmin_ev) CloseHandle(wmin_ev);
            if (wmin_done_ev) CloseHandle(wmin_done_ev);
            if (wquit_ev) CloseHandle(wquit_ev);

            controller.shutdown();
            (void)pump_until([&] { return IsWindowVisible(game_window); }, std::chrono::milliseconds(1000));
            regression_ok = smart_zorder_ok;
        }

        // Regression test: TrayMenu::track must preserve WM_QUIT for the outer message loop.
        if (regression_ok) {
            PostQuitMessage(42);
            const int chosen = bosskey::ui::win::TrayMenu::track(
                instance, nullptr, POINT{100, 100},
                {bosskey::ui::win::TrayMenuItem::action(1, L"Тест")}, true);
            MSG quit_msg{};
            const bool preserved_quit = chosen == 0 &&
                PeekMessageW(&quit_msg, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE) != FALSE &&
                quit_msg.wParam == 42;
            regression_ok = preserved_quit;
            if (!regression_ok) {
                std::cerr << "TrayMenu::track swallowed WM_QUIT instead of reposting it.\n";
            }
        }

        // Regression test: clicking checkboxes and Save in BossKeySettingsForm must not
        // lose pressed_id_ when ReleaseCapture() synchronously sends WM_CAPTURECHANGED.
        if (regression_ok) {
            const auto form_ini = std::filesystem::temp_directory_path() /
                (L"bosskey-form-click-" + std::to_wstring(GetCurrentProcessId()) + L".ini");
            std::error_code form_ec;
            std::filesystem::remove(form_ini, form_ec);

            bool saved_called = false;
            bosskey::boss_key::BossKeyConfig saved_cfg{};
            bosskey::ui::win::BossKeySettingsForm form;
            form.set_callbacks(
                [&](const bosskey::boss_key::BossKeyConfig& cfg) {
                    saved_called = true;
                    saved_cfg = cfg;
                },
                [] {});
            std::ofstream(form_ini) << "[BossKey]\nCoverApp=ahk_exe notepad.exe, ahk_exe Code.exe\n";
            form.show(nullptr, form_ini, exe, true);
            const HWND form_hwnd = form.hwnd();
            bool click_ok = false;
            if (form_hwnd && form.is_visible()) {
                RedrawWindow(form_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                const auto mon_form = MonitorFromWindow(form_hwnd, MONITOR_DEFAULTTONEAREST);
                MONITORINFO info{};
                info.cbSize = sizeof(info);
                assert(GetMonitorInfoW(mon_form, &info));
                using Form = bosskey::ui::win::BossKeySettingsForm;
                const UINT dpi = Form::fitted_dpi(bosskey::win::query_monitor_dpi(mon_form, form_hwnd),
                    info.rcWork.right - info.rcWork.left, info.rcWork.bottom - info.rcWork.top);
                assert(Form::fitted_dpi(120, 1366, 728) == 100);
                assert(Form::fitted_dpi(144, 1920, 1040) == 144);
                for (UINT scale_dpi : {96u, 120u, 144u, 168u, 192u}) {
                    for (const int height : {540, 728, 900, 1040, 1440}) {
                        const auto fitted = Form::fitted_dpi(scale_dpi, 1024, height);
                        assert(fitted > 0 && fitted <= scale_dpi);
                        assert(Form::kBaseW * fitted / 96 <= 1000 && Form::kBaseH * fitted / 96 <= height - 24);
                    }
                }
                const float scale = static_cast<float>(dpi) / 96.0f;
                auto click_dip = [&](float lx, float ly) {
                    const LPARAM lp = MAKELPARAM(
                        static_cast<int>(lx * scale),
                        static_cast<int>(ly * scale));
                    SendMessageW(form_hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp);
                    SendMessageW(form_hwnd, WM_LBUTTONUP, 0, lp);
                };
                RECT bounds{};
                GetClientRect(form_hwnd, &bounds);
                click_dip(bounds.right / scale - 82.0f, 232.0f);
                RedrawWindow(form_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                click_dip(120.0f, bounds.bottom / scale - 37.0f);
                RedrawWindow(form_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                // Select "Клавіша Esc" then "Заморозка" segment in y = 518..540
                click_dip(342.0f, 529.0f);
                click_dip(489.0f, 529.0f);
                // Click "Save" button (y = dip_h - 90 .. dip_h - 56)
                RECT rc{};
                GetClientRect(form_hwnd, &rc);
                const float dip_h = static_cast<float>(rc.bottom - rc.top) / scale;
                click_dip(120.0f, dip_h - 73.0f);

                bosskey::IniDocument check_ini;
                click_ok = saved_called && saved_cfg.cover_app == "ahk_exe notepad.exe, ahk_exe Code.exe" &&
                    saved_cfg.game_pause_mode == bosskey::boss_key::GamePauseMode::freeze_process &&
                    !form.is_visible() &&
                    check_ini.load(form_ini) &&
                    check_ini.get_int("BossKey", "GamePauseMode", 0) == 2;
            }
            form.destroy();
            std::filesystem::remove(form_ini, form_ec);
            if (!click_ok) {
                std::cerr << "BossKeySettingsForm click regression failed: saved_called="
                          << saved_called << " pause_mode="
                          << static_cast<int>(saved_cfg.game_pause_mode) << '\n';
                regression_ok = false;
            }
        }

        if (quit_ev) SetEvent(quit_ev);
        if (pi.hProcess) {
            if (WaitForSingleObject(pi.hProcess, 3000) != WAIT_OBJECT_0) {
                TerminateProcess(pi.hProcess, 1);
                WaitForSingleObject(pi.hProcess, 1000);
            }
            CloseHandle(pi.hProcess);
        }
        if (pi.hThread) CloseHandle(pi.hThread);
        if (ready_ev) CloseHandle(ready_ev);
        if (min_ev) CloseHandle(min_ev);
        if (min_done_ev) CloseHandle(min_done_ev);
        if (quit_ev) CloseHandle(quit_ev);
        DestroyWindow(behind_window);
        DestroyWindow(topmost_taskbar);

        using Ms = std::chrono::duration<double, std::milli>;
        std::cout << "First cached show: " << Ms(warmed_show).count()
                  << " ms, next cached show: " << Ms(next_show).count() << " ms\n";
        return regression_ok;
    }();

    if (!SetThreadDesktop(original)) return 1;
    CloseDesktop(desktop);
    if (!passed) std::cerr << "Boss Key cover failed the isolated desktop check.\n";
    return passed ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
#ifdef _MSC_VER
    // Never display an assertion dialog on an invisible test desktop.
    _set_error_mode(_OUT_TO_STDERR);
#endif
    if (argc == 2 && std::string_view(argv[1]) == "--isolated-cover") {
        return check_cover_on_isolated_desktop();
    }
    if (argc == 6 && std::string_view(argv[1]) == "--mock-game") {
        const auto ready_w = bosskey::win::to_wide(argv[2]);
        const auto min_w = bosskey::win::to_wide(argv[3]);
        const auto min_done_w = bosskey::win::to_wide(argv[4]);
        const auto quit_w = bosskey::win::to_wide(argv[5]);
        return run_mock_game(ready_w.c_str(), min_w.c_str(), min_done_w.c_str(), quit_w.c_str());
    }
    {
        bosskey::win::LiveSceneSession scene;
        scene.set_scene(bosskey::boss_key::LiveSceneKind::winbox, 0);
        scene.workspace_command(L"set 7");
        scene.workspace_command(L"add 2147483647");
        assert(scene.workspace_value(0) == 99999);
        scene.workspace_command(L"add -3foo");
        assert(scene.workspace_value(0) == 99999);
        scene.workspace_command(L"add -2147483648");
        assert(scene.workspace_value(0) == 0);
    }
    // Demo typing starts enabled and runs the scene's suggested command.
    {
        using bosskey::boss_key::LiveSceneKind;
        bosskey::win::LiveSceneSession scene;
        scene.set_scene(LiveSceneKind::wireshark_dpi, 0);
        scene.on_char(L'z');
        assert(scene.console_open());
        const auto auto_command = scene.cmd_template_;
        assert(auto_command.size() > 3);
        assert(scene.cmd_input_.size() >= 1 && scene.cmd_input_.size() <= 4);
        assert(auto_command.starts_with(scene.cmd_input_));
        assert(scene.cmd_history_.empty());
        for (std::size_t pos = 0; pos < auto_command.size() && scene.cmd_history_.empty(); ++pos) {
            scene.on_char(L'x');
        }
        assert(scene.cmd_input_.empty());
        assert(scene.cmd_history_.size() == 1 && scene.cmd_history_.back() == auto_command);
    }

    // F6 switches to literal typing. Tab fills a command for review.
    {
        using bosskey::boss_key::LiveSceneKind;
        bosskey::win::LiveSceneSession scene;
        scene.set_scene(LiveSceneKind::wireshark_dpi, 0);
        scene.on_key_down(VK_F6);
        scene.on_char(L'z');
        assert(scene.cmd_input_ == L"z");
        assert(scene.cmd_history_.empty());
        const auto initial_lines = scene.console_lines_.size();
        scene.on_key_down(VK_BACK);
        scene.on_key_down(VK_RETURN);
        assert(scene.cmd_input_.empty());
        assert(scene.active_filter_.empty());
        assert(scene.cmd_history_.empty());
        assert(scene.console_lines_.size() == initial_lines);
        scene.on_char(L'z');
        scene.on_key_down(VK_TAB);
        assert(scene.cmd_input_ == L"z");
        scene.on_key_down(VK_BACK);
        scene.on_key_down(VK_TAB);
        assert(scene.cmd_input_ == L"tshark -i eth0 -c 5");
        assert(scene.cmd_history_.empty());

        scene.cmd_input_.clear();
        for (const wchar_t ch : std::wstring_view(L"filter DS")) scene.on_char(ch);
        scene.on_key_down(VK_LEFT);
        scene.on_char(L'N');
        assert(scene.cmd_input_ == L"filter DNS");
        assert(scene.active_filter_.empty());
        scene.on_key_down(VK_RETURN);
        assert(scene.active_filter_ == L"DNS");
        for (const wchar_t ch : std::wstring_view(L"filter CLEAR")) scene.on_char(ch);
        scene.on_key_down(VK_RETURN);
        assert(scene.active_filter_.empty());
    }
    // F4 must never switch the cover back to a light surface.
    for (int i = 0; i < bosskey::win::live_detail::kPaletteCount; ++i) {
        const auto& palette = bosskey::win::live_detail::get_palette(i);
        for (auto rgb : {palette.bg_void, palette.bg_panel, palette.bg_header, palette.bg_header_active}) {
            const auto luma = 2126u * ((rgb >> 16) & 255u) + 7152u * ((rgb >> 8) & 255u)
                            + 722u * (rgb & 255u);
            assert(luma < 64u * 10000u);
        }
    }
    for (int id = 1; id <= bosskey::boss_key::kLiveSceneCount; ++id) {
        bosskey::win::LiveSceneSession scene;
        const auto kind = static_cast<bosskey::boss_key::LiveSceneKind>(id);
        scene.set_scene(kind, 0);
        std::array<bool,6> seen{};
        for (int i=0; i<6; ++i) {
            assert(!seen[scene.desk_layout()]);
            seen[scene.desk_layout()] = true;
            scene.on_key_down(VK_F7);
        }
        scene.on_key_down(VK_F8);
        scene.on_char(L'Я');
        scene.on_key_down(VK_RETURN);
        assert(scene.desk_.notes[0] == L"Я" && !scene.desk_.editing);
        scene.on_key_down(VK_F8);
        scene.on_key_down(VK_BACK);
        scene.on_key_down(VK_ESCAPE);
        assert(scene.desk_.notes[0] == L"Я");
        scene.set_scene(kind, 1);
        assert(scene.desk_.notes[0].empty());
    }
    // Drive the complete assisted deck through the regular input and execution path.
    {
        using namespace bosskey::win;
        using Kind = bosskey::boss_key::LiveSceneKind;
        using Clock = std::chrono::steady_clock;
        std::chrono::nanoseconds exec_time{};
        std::size_t commands=0, chars=0, short_queries=0, long_queries=0, max_queue=0;
        for (int id=1; id<=bosskey::boss_key::kLiveSceneCount; ++id) {
            const auto kind=static_cast<Kind>(id);
            LiveSceneSession scene;
            scene.set_scene(kind, 0);
            if (!scene.console_open()) scene.on_key_down(VK_OEM_3);
            const auto* ws=workspaces::lookup(kind);
            const int expected=ws ? 52 : 48;
            std::set<std::wstring> unique;
            std::set<std::wstring> responses;
            for (int i=0;i<expected;++i) {
                const auto before=scene.cmd_history_.size();
                const auto start=Clock::now();
                for(int key=0;key<512 && scene.cmd_history_.size()==before;++key)scene.on_char(L'x');
                exec_time += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start);
                assert(scene.cmd_history_.size()==before+1);
                const auto& query=scene.cmd_history_.back();
                if(!unique.insert(query).second) {
                    std::wcerr << L"Duplicate command in scene " << id << L" " << query << std::endl;
                    return 1;
                }
                assert(query.size()<=512 && query.find(L"{DOM}")==std::wstring::npos);
                assert(query.find(L"~i")==std::wstring::npos && query.find(L"~v")==std::wstring::npos);
                ++commands;
                chars+=query.size();
                short_queries+=query.size()<=15;
                long_queries+=query.size()>=60;
                max_queue=std::max(max_queue,scene.pending_report_.size());
                const auto entry=scene.cmd_deck_[scene.cmd_deck_pos_-1];
                if (ws) assert(scene.selected_row_[0]==(entry>=48?entry-48:entry/12));
                responses.insert(scene.console_lines_.back().text);
                for(int j=0;j<16 && !scene.pending_report_.empty();++j) scene.tick(.2f);
                assert(scene.pending_report_.empty() && scene.console_lines_.size()<=140);
                const auto& last=scene.console_lines_.back().text;
                assert(!last.starts_with(L"Unknown") && last.find(L"command not found")==std::wstring::npos);
            }
            assert(unique.size()==static_cast<std::size_t>(expected));
            assert(responses.size()>=4);
            const auto run=[&](std::wstring_view cmd) {
                for(auto c:cmd)scene.on_char(c);
                scene.on_key_down(VK_RETURN);
            };
            scene.on_key_down(VK_F6);
            if(ws) {
                run(L"select "+std::wstring(ws->objects[0])+L"-9");
                run(kind==Kind::spectrum?L"set -70":L"set 7");
                assert(scene.report_base_==8);
                const auto reading=scene.workspace_value(8);
                const auto query=scene.reports_[10];
                run(query);
                assert(scene.selected_row_[0]==8 && scene.workspace_value(8)==reading);
                scene.on_key_down(VK_TAB);
                assert(scene.cmd_input_==scene.reports_[0]);
                scene.on_key_down(VK_RETURN);
                run(L"select "+std::wstring(ws->objects[1])+L"-2");
                run(query);
                assert(scene.selected_row_[0]==8 && scene.workspace_value(8)==reading);
                if(kind==Kind::veeam) {
                    run(L"advance job");
                    assert(scene.workspace_value(8)==19);
                    run(query);
                    assert(scene.console_lines_.back().text==L"19");
                }
                if(kind==Kind::room) {
                    const int sum=scene.workspace_value(8)+scene.workspace_value(9);
                    run(L"rebalance rack");
                    assert(scene.workspace_value(8)+scene.workspace_value(9)==sum);
                }
            }
            run(L"clear");
            assert(scene.pending_report_.empty() && scene.console_lines_.empty());
            scene.tick(.25f);
            assert(scene.console_lines_.empty());
        }
        assert(max_queue<=64 && commands==3264);
        if (GetEnvironmentVariableW(L"BOSSKEY_BENCH_PAINT",nullptr,0))
            std::cout << "console_bench commands=" << commands << " chars=" << chars
                      << " short=" << short_queries << " long=" << long_queries
                      << " max_pending=" << max_queue << " total_us="
                      << std::chrono::duration_cast<std::chrono::microseconds>(exec_time).count() << std::endl;
    }
    // Every workspace uses the same selection for its mouse, keyboard and console.
    for (int id = bosskey::win::workspaces::first; id <= bosskey::boss_key::kLiveSceneCount; ++id) {
        bosskey::win::LiveSceneSession scene;
        const auto kind = static_cast<bosskey::boss_key::LiveSceneKind>(id);
        const auto& spec = *bosskey::win::workspaces::lookup(kind);
        scene.set_scene(kind, 0);
        assert(!scene.needs_smooth_animation());
        int updates = 0;
        for (int i = 0; i < 80; ++i) if (scene.tick(.125f)) ++updates;
        assert(updates == 10 * spec.hz);
        scene.on_key_down(VK_SPACE);
        assert(!scene.tick(.25f));
        scene.on_key_down(VK_SPACE);
        scene.on_mouse_wheel(0, 0, -2);
        assert(scene.selected_row_[0] == 2);
        scene.on_key_down(VK_UP);
        assert(scene.selected_row_[0] == 1);
        scene.on_key_down(VK_RETURN);
        assert(scene.console_open());
        for (std::size_t i = 0; i < spec.commands.size(); ++i) {
            const auto previous = scene.cmd_history_.size();
            for (int j = 0; j < 512 && previous == scene.cmd_history_.size(); ++j) scene.on_char(L'x');
            assert(scene.cmd_history_.size() == previous + 1);
            assert(!scene.console_lines_.back().text.starts_with(L"Unknown"));
        }
        scene.on_key_down(VK_F6);
        for (const auto* command : spec.commands) {
            for (wchar_t ch : std::wstring_view(command)) scene.on_char(ch);
            scene.on_key_down(VK_RETURN);
            assert(!scene.console_lines_.back().text.starts_with(L"Unknown"));
        }
        assert(scene.active_tab_ == 3 && scene.selected_row_[0] == 11);
        const auto run = [&](std::wstring_view input) {
            for (auto ch : input) scene.on_char(ch);
            scene.on_key_down(VK_RETURN);
        };
        const bool spectrum = kind == bosskey::boss_key::LiveSceneKind::spectrum;
        run(spectrum ? L"set -77" : L"set 7");
        assert(scene.workspace_value(11) == (spectrum ? -77 : 7));
        run(L"set 9999999999999");
        assert(scene.workspace_value(11) == (spectrum ? -77 : 7));
        run(L"reset");
        assert(!scene.desk_.values[11]);
    }
    // Inspection uses the current scene's data without starting an operation.
    {
        using bosskey::boss_key::LiveSceneKind;
        bosskey::win::LiveSceneSession scene;
        scene.on_key_down(VK_F6);
        for (int i = 1; i <= bosskey::boss_key::kLiveSceneCount; ++i) {
            scene.set_scene(static_cast<LiveSceneKind>(i), 0);
            assert(scene.console_lines_.size() >= 2);
            const auto& prompt_line = scene.console_lines_.front().text;
            assert(!prompt_line.starts_with(L"SSH") && prompt_line.find(L'{') == std::wstring::npos);
            assert(scene.cmd_history_.empty());
        }

        const auto run = [&](std::wstring_view command) {
            for (const auto ch : command) scene.on_char(ch);
            scene.on_key_down(VK_RETURN);
        };
        scene.set_scene(LiveSceneKind::argocd_gitops, 0);
        run(L"argocd app get prod-ledger-core");
        assert(!scene.argocd_syncing_);
        assert(scene.console_lines_.back().text.starts_with(L"Health Status:"));
        run(L"argocd app sync prod-ledger-core");
        assert(scene.argocd_syncing_);

        scene.set_scene(LiveSceneKind::terraform_ansible, 0);
        run(L"terraform plan");
        assert(!scene.tf_running_);
        assert(scene.console_lines_.back().text.starts_with(L"Plan:"));
        run(L"terraform apply tfplan.bin");
        assert(scene.tf_running_);

        scene.set_scene(LiveSceneKind::ceph_nvme_san, 0);
        const auto scrub = scene.zfs_scrub_pct_;
        run(L"ceph status");
        assert(scene.zfs_scrub_pct_ == scrub);
        assert(scene.console_lines_.back().text.find(L"active+clean") != std::wstring::npos);

        scene.set_scene(LiveSceneKind::dns_anycast, 0);
        const auto serial = scene.dns_zone_serial_;
        scene.on_key_down(VK_OEM_3);
        scene.on_key_down(VK_TAB);
        scene.on_key_down(VK_RETURN);
        assert(scene.dns_zone_serial_ == serial);
        assert(scene.console_lines_.back().text == L"185.44.12.53");

        scene.set_scene(LiveSceneKind::postgres_kafka, 0);
        const auto sessions = scene.sql_queries_.size();
        scene.on_key_down(VK_OEM_3);
        scene.on_key_down(VK_TAB);
        scene.on_key_down(VK_RETURN);
        assert(scene.sql_queries_.size() == sessions);
        assert(scene.console_lines_.back().text == L"(" + std::to_wstring(sessions) + L" rows)");
    }
    {
        using bosskey::boss_key::LiveSceneKind;
        using bosskey::win::live_detail::grafana_series_window;
        bosskey::win::LiveSceneSession scene;
        scene.set_scene(LiveSceneKind::noc_grafana, 0);
        const auto recent = grafana_series_window(scene.series_cpu_, 15);
        const auto hour = grafana_series_window(scene.series_cpu_, 60);
        const auto six_hours = grafana_series_window(scene.series_cpu_, 360);
        const auto day = grafana_series_window(scene.series_cpu_, 1440);
        assert(recent.size() == 31 && hour.size() == 121);
        assert(six_hours.size() == 721 && day.size() == 2881);
        assert(&recent.back() == &day.back() && &hour.back() == &day.back());
        const float previous_sample = recent[recent.size() - 2];
        for (int i = 0; i < 10; ++i) scene.tick(0.1f);
        assert(recent[recent.size() - 2] == previous_sample);
        scene.set_scene(LiveSceneKind::tmux_sre, 0);
        assert(scene.series_cpu_.size() == 90);
    }

    // Hybrid GUI typing (editors + inline formula/URL/filter bars) works without opening console.
    {
        using bosskey::boss_key::LiveSceneKind;
        using bosskey::win::LiveSceneSession;
        using bosskey::win::live_detail::CursorKind;

        // 1) Editor scenes: vscode, sql, notebook, jobs, wiki
        for (const auto kind : {LiveSceneKind::vscode, LiveSceneKind::sql, LiveSceneKind::notebook,
                                LiveSceneKind::jobs, LiveSceneKind::wiki}) {
            LiveSceneSession scene;
            scene.set_scene(kind, 0);
            assert(!scene.console_open());
            // Assisted typing directly into the active editor file
            scene.on_char(L'a');
            scene.on_char(L'b');
            assert(!scene.console_open());
            assert(scene.editor_.dirty);
            assert(scene.editor_.custom_lines[0].size() >= 10);
            // Only the last completion commits the line and triggers a pulse.
            const int runs_before = scene.editor_.query_run_count;
            for (int n = 0; n < 128; ++n) {
                scene.on_key_down(VK_RETURN);
                if (scene.editor_.typed_target.empty()) break;
            }
            assert(!scene.console_open());
            assert(scene.editor_.query_run_count == runs_before + 1);
            assert(scene.pulse_.ttl > 0.0f);
            assert(scene.needs_smooth_animation());
            if (kind == LiveSceneKind::sql || kind == LiveSceneKind::notebook || kind == LiveSceneKind::jobs) {
                assert(scene.live_op_.active);
            }
            // Escape clears editor dirty flag, backtick opens console
            scene.on_key_down(VK_ESCAPE);
            assert(!scene.editor_.dirty);
            scene.on_key_down(VK_OEM_3);
            assert(scene.console_open());
        }

        // 2) Non-editor GUI scenes: default typing goes straight to primary console, NOT the auxiliary top bar;
        //    auxiliary bar (fx/GET/filter) activates ONLY when explicitly focused.
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::excel, 0);
            scene.on_char(L'x');
            assert(scene.console_open() && !scene.workspace_bar_focused_);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::excel, 0);
            scene.workspace_bar_focused_ = true;
            for (wchar_t ch : std::wstring_view(L"420")) scene.on_char(ch);
            assert(!scene.console_open());
            assert(scene.workspace_bar_focused_);
            assert(scene.workspace_bar_input_ == L"420");
            scene.on_key_down(VK_RETURN);
            assert(!scene.console_open() && !scene.workspace_bar_focused_);
            assert(scene.desk_.values[0] && *scene.desk_.values[0] == 420);
            assert(scene.pulse_.ttl > 0.0f);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::postman, 0);
            scene.workspace_bar_focused_ = true;
            for (wchar_t ch : std::wstring_view(L"/v2/health")) scene.on_char(ch);
            assert(!scene.console_open());
            assert(scene.workspace_bar_focused_);
            scene.on_key_down(VK_RETURN);
            assert(!scene.workspace_bar_focused_);
            assert(scene.live_op_.active);
            assert(scene.pulse_.ttl > 0.0f);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::jira, 0);
            scene.workspace_bar_focused_ = true;
            for (wchar_t ch : std::wstring_view(L"ops")) scene.on_char(ch);
            assert(!scene.console_open());
            assert(scene.active_filter_ == L"ops");
            scene.on_key_down(VK_OEM_3);
            assert(scene.console_open());
            assert(!scene.workspace_bar_focused_);
        }

        // 3) Deep console-to-scene reactions across classic infrastructure scenes
        const auto run_cmd = [](LiveSceneSession& scene, std::wstring_view cmd) {
            if (!scene.console_open()) scene.on_key_down(VK_OEM_3);
            if (!scene.raw_typing_mode_) scene.on_key_down(VK_F6);
            scene.cmd_input_.clear();
            scene.on_key_down(VK_END);
            for (wchar_t ch : cmd) scene.on_char(ch);
            scene.on_key_down(VK_RETURN);
        };
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::proxmox_ceph, 0);
            run_cmd(scene, L"zfs list");
            assert(scene.active_tab_ == 6 && scene.pulse_.ttl > 0.0f);
            run_cmd(scene, L"ceph osd tree");
            assert(scene.active_tab_ == 7);
            const auto tasks_before = scene.pve_tasks_.size();
            run_cmd(scene, L"qm migrate 101 pve02");
            assert(scene.pve_tasks_.size() >= tasks_before && scene.live_op_.active);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::noc_grafana, 0);
            run_cmd(scene, L"15m");
            assert(scene.timeframe_idx_ == 0);
            run_cmd(scene, L"24h");
            assert(scene.timeframe_idx_ == 3);
            const auto alerts_before = scene.alerts_.size();
            run_cmd(scene, L"alert fire");
            assert(scene.alerts_.size() >= alerts_before && scene.alerts_.front().state == L"FIRING");
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::wireshark_dpi, 0);
            run_cmd(scene, L"tshark -Y http2");
            assert(scene.active_filter_ == L"http2");
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::bgp_topology, 0);
            run_cmd(scene, L"bgp flap");
            assert(scene.bgp_flapping_);
            assert(scene.needs_smooth_animation());
            run_cmd(scene, L"bgp recover");
            assert(!scene.bgp_flapping_);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::postgres_kafka, 0);
            const auto q_before = scene.sql_queries_.size();
            run_cmd(scene, L"WITH cte AS (SELECT 1) SELECT * FROM cte");
            assert(scene.sql_queries_.size() >= q_before && scene.pulse_.ttl > 0.0f);
            const float lag0 = scene.kafka_lags_[0];
            run_cmd(scene, L"kafka rebalance");
            assert(scene.kafka_lags_[0] <= lag0 && scene.live_op_.active);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::perf_flamegraph, 0);
            run_cmd(scene, L"zoom");
            assert(scene.flame_zoom_depth_ > 0);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::ceph_nvme_san, 0);
            run_cmd(scene, L"nvme smart-log /dev/nvme3n1");
            assert(scene.selected_node_ == 3);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::otel_tracing, 0);
            run_cmd(scene, L"trace 3");
            assert(scene.otel_trace_idx_ == 2);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::ebpf_xdp_ddos, 0);
            run_cmd(scene, L"block 198.51.100.77");
            run_cmd(scene, L"bpftool map dump");
            assert(scene.xdp_show_map_dump_);
            assert(!scene.xdp_blocked_cidrs_.empty() && scene.xdp_blocked_cidrs_.front().find(L"198.51.100.77") != std::wstring::npos);
        }
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::bmc_ipmi_rack, 0);
            const auto sel_before = scene.sel_entries_.size();
            run_cmd(scene, L"ipmitool -H 10.200.99.21 sdr");
            assert(scene.selected_node_ == 6 && scene.sel_entries_.size() >= sel_before);
        }

        // 4) Extended workspace console commands + previously quiet workspaces (events, idea, leases)
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::events, 0);
            run_cmd(scene, L"filter srv");
            assert(scene.active_filter_ == L"srv");
            run_cmd(scene, L"sort");
            assert(scene.workspace_sort_mode_ == 1);
            run_cmd(scene, L"note checked");
            assert(scene.desk_.notes[0] == L"checked");
            run_cmd(scene, L"tab 2");
            assert(scene.active_tab_ == 1);
            const int v0 = scene.workspace_value(0);
            run_cmd(scene, L"inc");
            assert(scene.workspace_value(0) == v0 + 5);
            run_cmd(scene, L"run");
            assert(scene.live_op_.active && scene.pulse_.ttl > 0.0f);
            assert(scene.needs_smooth_animation());
            // Let pulse/live_op/banner finish and confirm smooth animation returns to idle
            for (int i = 0; i < 140; ++i) scene.tick(0.05f);
            assert(!scene.live_op_.active && scene.pulse_.ttl <= 0.0f && scene.action_banner_ttl_ <= 0.0f);
            assert(!scene.needs_smooth_animation());
        }
        for (const auto kind : {LiveSceneKind::events, LiveSceneKind::idea, LiveSceneKind::leases}) {
            LiveSceneSession scene;
            scene.set_scene(kind, 0);
            const auto* ws = bosskey::win::workspaces::lookup(kind);
            const int before = scene.workspace_value(0);
            run_cmd(scene, ws->commands.back());
            assert(scene.pulse_.ttl > 0.0f);
            assert(scene.workspace_value(0) != before || scene.live_op_.active || !scene.action_banner_.empty());
        }

        // 5) 2D node arrow navigation + real Direct2D paint hit-zones (cursor kinds, mouse leave, pane wheel, double-click)
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::noc_grafana, 0);
            assert(scene.selected_node_ == 0);
            scene.on_key_down(VK_RIGHT);
            assert(scene.selected_node_ == 1);
            scene.on_key_down(VK_DOWN);
            assert(scene.selected_node_ == 10);
            scene.on_key_down(VK_LEFT);
            assert(scene.selected_node_ == 9);
            scene.on_key_down(VK_UP);
            assert(scene.selected_node_ == 0);

            const HINSTANCE inst = GetModuleHandleW(nullptr);
            HWND wnd = CreateWindowExW(0, L"STATIC", L"BossInteractiveTest", WS_POPUP,
                                       -3000, -3000, 1280, 720, nullptr, nullptr, inst, nullptr);
            assert(wnd != nullptr);
            assert(scene.initialize(wnd, 1280, 720, LiveSceneKind::excel, 0, 0));
            scene.paint();
            // Tab bar at (60, 48) -> hand cursor; formula bar at (650, 48) -> ibeam cursor
            scene.on_mouse_move(60, 48);
            assert(scene.cursor_kind() == CursorKind::hand);
            scene.on_mouse_move(650, 48);
            assert(scene.cursor_kind() == CursorKind::ibeam);
            assert(scene.on_mouse_leave());
            assert(scene.cursor_kind() == CursorKind::arrow);

            // Real pane-targeted wheel scroll in tmux_sre (4 panes, layout=0 for deterministic bounds)
            scene.set_scene(LiveSceneKind::tmux_sre, 0, 0);
            scene.paint();
            scene.on_mouse_wheel(950, 200, -3);
            assert(scene.active_pane_ == 1);
            assert(scene.scroll_offset_[1] == 6);

            // Real double-click on a workspace editor line commits & triggers pulse
            scene.set_scene(LiveSceneKind::vscode, 0, 0);
            scene.paint();
            scene.on_mouse_move(500, 200);
            assert(scene.cursor_kind() == CursorKind::ibeam);
            scene.on_double_click(500, 200);
            assert(scene.editor_.dirty && scene.pulse_.ttl > 0.0f);

            scene.destroy();
            DestroyWindow(wnd);
        }

        // 6) Editor resilience (early Enter, spam Enter, Tab, Space, Backspace, arrows) & 20+ unique snippets
        for (const auto kind : {LiveSceneKind::vscode, LiveSceneKind::sql, LiveSceneKind::idea,
                                LiveSceneKind::notebook, LiveSceneKind::jobs}) {
            LiveSceneSession scene;
            scene.set_scene(kind, 0, 0);
            scene.on_char(L'a');
            const auto finish = [&] {
                for (int n = 0; n < 128 && !scene.editor_.typed_target.empty(); ++n) {
                    const auto before = scene.editor_.typed_pos;
                    const auto expected = scene.editor_.typed_target;
                    scene.on_key_down(VK_TAB);
                    const auto& line = scene.editor_.custom_lines[0][scene.editor_.cursor_line];
                    assert(expected.starts_with(line) && line.size() > before);
                    assert(line.substr(before).find_last_not_of(L' ') == std::wstring::npos ||
                           line.size() - line.find_first_not_of(L' ', before) <= 12);
                    assert(scene.editor_.typed_target.empty() == (line == expected));
                }
                assert(scene.editor_.typed_target.empty());
            };
            const int typed_line = scene.editor_.cursor_line;
            scene.editor_.typed_target = L"client.fetch(user_id, timeout)";
            scene.editor_.typed_pos = 2;
            scene.editor_.custom_lines[0][typed_line] = L"cl";
            scene.on_key_down(VK_RETURN);
            assert(scene.editor_.custom_lines[0][typed_line] == L"client");
            scene.on_key_down(VK_TAB);
            assert(scene.editor_.custom_lines[0][typed_line] == L"client.");
            finish();
            assert(scene.editor_.custom_lines[0][typed_line] == L"client.fetch(user_id, timeout)");
            scene.on_key_down(VK_RETURN);
            // Spamming Enter repeatedly on the empty line must NOT stack blank lines
            const std::size_t count_after_enter = scene.editor_.custom_lines[0].size();
            for (int k = 0; k < 5; ++k) scene.on_key_down(VK_RETURN);
            assert(scene.editor_.custom_lines[0].size() == count_after_enter);
            // Space/Left/Right/Tab during editing must NOT pause or switch workspace tabs
            scene.on_key_down(VK_SPACE);
            assert(!scene.paused_);
            scene.on_key_down(VK_LEFT);
            scene.on_key_down(VK_RIGHT);
            assert(scene.active_tab_ == 0);
            // Backspace mid-typing preserves assisted target prefix without breaking line
            const std::wstring target_mid = L"items.filter(active)";
            scene.editor_.typed_target = target_mid;
            scene.editor_.typed_pos = 2;
            scene.editor_.custom_lines[0][scene.editor_.cursor_line] = L"it";
            scene.on_char(L'y');
            scene.on_key_down(VK_BACK);
            assert(scene.editor_.typed_target == target_mid);
            finish();
            assert(scene.active_tab_ == 0);
            assert(scene.editor_.typed_target.empty());
            // High variability: 20 sequential Tab-accepted snippets must all be unique
            std::set<std::wstring> uniq;
            for (int k = 0; k < 20; ++k) {
                scene.on_key_down(VK_TAB);
                finish();
                const int cl = scene.editor_.cursor_line;
                uniq.insert(scene.editor_.custom_lines[0][static_cast<std::size_t>(cl)]);
            }
            assert(uniq.size() >= 18);
        }

        // 7) Real app-specific workspace state changes (Jira Kanban, Merge resolve, Postman Send, Gantt)
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::jira, 0, 0);
            const int st0 = scene.kanban_stage_[0];
            run_cmd(scene, bosskey::win::workspaces::lookup(LiveSceneKind::jira)->commands.back());
            assert(scene.kanban_stage_[0] == (st0 + 1) % 4);
            assert(!scene.workspace_activity_.empty());

            scene.set_scene(LiveSceneKind::merge, 0, 0);
            assert(!scene.merge_resolved_[0]);
            run_cmd(scene, bosskey::win::workspaces::lookup(LiveSceneKind::merge)->commands.back());
            assert(scene.merge_resolved_[0]);

            scene.set_scene(LiveSceneKind::postman, 0, 0);
            const int seq0 = scene.postman_req_seq_;
            run_cmd(scene, bosskey::win::workspaces::lookup(LiveSceneKind::postman)->commands.back());
            assert(scene.postman_req_seq_ == seq0 + 1);
            assert(!scene.workspace_activity_.empty());
        }

        // 8) Real observable telemetry/logs/counters on classic scene reports
        {
            LiveSceneSession scene;
            scene.set_scene(LiveSceneKind::proxmox_ceph, 0, 0);
            scene.on_key_down(VK_OEM_3);
            for (int k = 0; k < 256 && scene.cmd_history_.empty(); ++k) scene.on_char(L'x');
            assert(!scene.pve_tasks_.empty());

            scene.set_scene(LiveSceneKind::ebpf_xdp_ddos, 0, 0);
            const auto pass0 = scene.xdp_pass_pkts_;
            scene.on_key_down(VK_OEM_3);
            for (int k = 0; k < 256 && scene.cmd_history_.empty(); ++k) scene.on_char(L'x');
            assert(scene.xdp_pass_pkts_ > pass0);

            scene.set_scene(LiveSceneKind::otel_tracing, 0, 0);
            const int seq0 = scene.otel_trace_seq_;
            scene.on_key_down(VK_OEM_3);
            for (int k = 0; k < 256 && scene.cmd_history_.empty(); ++k) scene.on_char(L'x');
            assert(scene.otel_trace_seq_ > seq0);

            scene.set_scene(LiveSceneKind::postgres_kafka, 0, 0);
            const auto lsn0 = scene.wal_lsn_;
            scene.on_key_down(VK_OEM_3);
            for (int k = 0; k < 256 && scene.cmd_history_.empty(); ++k) scene.on_char(L'x');
            assert(scene.wal_lsn_ > lsn0);
        }
    }

    // 1. Boss Key hotkey decisions (LControl+LAlt, RControl+RAlt, AltGr & LAlt+RAlt & Pause rejection)
    {
        bosskey::win::BossHotkeys hotkeys;

        // Pause MUST NOT trigger or swallow (only Left/Right Ctrl+Alt are enabled)
        auto d = hotkeys.handle(VK_PAUSE, true, false, false, false, false, false);
        assert(!d.swallow && !d.trigger);
        d = hotkeys.handle(VK_PAUSE, false, true, false, false, false, false);
        assert(!d.swallow && !d.trigger);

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

        // AltGr (LControl + RAlt) and cross-side chords (RControl + LAlt, LAlt + RAlt) MUST NOT trigger
        d = hotkeys.handle(VK_RMENU, true, false, true, false, false, false);
        assert(!d.swallow && !d.trigger);
        d = hotkeys.handle(VK_LMENU, true, false, false, false, true, false);
        assert(!d.swallow && !d.trigger);
        d = hotkeys.handle(VK_LMENU, true, false, true, false, false, true);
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

        // Hook-level AltGr synthetic VK_LCONTROL (scanCode 0x21D):
        // Case A: LAlt held, then RAlt pressed (Windows sends fake LCtrl 0x21D then RAlt) -> MUST NOT trigger!
        hotkeys.reset();
        auto mk = [](DWORD vk, DWORD scan, DWORD flags = 0) {
            KBDLLHOOKSTRUCT ev{};
            ev.vkCode = vk;
            ev.scanCode = scan;
            ev.flags = flags;
            return ev;
        };
        const auto ev_lctrl_phys = mk(VK_LCONTROL, 0x1D);
        const auto ev_lctrl_altgr = mk(VK_LCONTROL, 0x21D);
        const auto ev_lalt = mk(VK_LMENU, 0x38);
        const auto ev_rctrl = mk(VK_RCONTROL, 0x1D, LLKHF_EXTENDED);
        const auto ev_ralt = mk(VK_RMENU, 0x38, LLKHF_EXTENDED);

        d = hotkeys.handle_hook_event_with_os(WM_SYSKEYDOWN, ev_lalt, false, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_KEYDOWN, ev_lctrl_altgr, false, true, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_SYSKEYDOWN, ev_ralt, true, true, false, false, false);
        assert(!d.trigger);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_lctrl_altgr, true, true, false, true, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_ralt, false, true, false, true, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_lalt, false, true, false, false, false);

        // Case B: RAlt (AltGr) held first (OS reports VK_LCONTROL=down), then LAlt pressed -> MUST NOT trigger!
        d = hotkeys.handle_hook_event_with_os(WM_KEYDOWN, ev_lctrl_altgr, false, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_SYSKEYDOWN, ev_ralt, true, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_SYSKEYDOWN, ev_lalt, true, false, false, true, false);
        assert(!d.trigger);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_lalt, true, true, false, true, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_lctrl_altgr, true, false, false, true, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_ralt, false, false, false, true, false);

        // Case C: Real RCtrl + RAlt on an AltGr layout (OS reports VK_LCONTROL=down via 0x21D) -> MUST trigger!
        d = hotkeys.handle_hook_event_with_os(WM_KEYDOWN, ev_rctrl, false, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_KEYDOWN, ev_lctrl_altgr, false, false, true, false, false);
        assert(!d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_SYSKEYDOWN, ev_ralt, true, false, true, false, false);
        assert(d.trigger);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_lctrl_altgr, true, false, true, true, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_ralt, false, false, true, true, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_rctrl, false, false, true, false, false);

        // Case D: Real RAlt (AltGr) then RCtrl -> MUST trigger!
        d = hotkeys.handle_hook_event_with_os(WM_KEYDOWN, ev_lctrl_altgr, false, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_SYSKEYDOWN, ev_ralt, true, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_KEYDOWN, ev_rctrl, true, false, false, true, false);
        assert(d.trigger);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_rctrl, true, false, true, true, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_lctrl_altgr, true, false, false, true, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_ralt, false, false, false, true, false);

        // Case E: Real physical LCtrl (0x1D) + LAlt -> MUST trigger; injected must be ignored!
        d = hotkeys.handle_hook_event_with_os(WM_KEYDOWN, ev_lctrl_phys, false, false, false, false, false);
        assert(!d.trigger);
        KBDLLHOOKSTRUCT injected_lalt = ev_lalt;
        injected_lalt.flags |= LLKHF_INJECTED;
        d = hotkeys.handle_hook_event_with_os(WM_SYSKEYDOWN, injected_lalt, true, false, false, false, false);
        assert(!d.swallow && !d.trigger);
        d = hotkeys.handle_hook_event_with_os(WM_SYSKEYDOWN, ev_lalt, true, false, false, false, false);
        assert(d.trigger);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_lalt, true, true, false, false, false);
        (void)hotkeys.handle_hook_event_with_os(WM_KEYUP, ev_lctrl_phys, true, false, false, false, false);

        // Lost KEYUP recovery on Ctrl+Alt latch when other modifier is no longer held
        hotkeys.reset();
        d = hotkeys.handle(VK_LMENU, true, false, true, false, false, false);
        assert(d.trigger);
        d = hotkeys.handle(VK_LCONTROL, true, false, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_LMENU, true, false, true, false, false, false);
        assert(d.trigger);

        // Active-mode reveal protection: Ctrl+Alt+Del / Ctrl+Alt+<key> MUST NOT deactivate BossKey.
        hotkeys.set_require_clean_chord_release(true);
        d = hotkeys.handle(VK_LMENU, false, true, true, true, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_LCONTROL, false, true, true, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_LCONTROL, true, false, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_LMENU, true, false, true, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_DELETE, true, false, true, true, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_LMENU, false, true, true, true, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_LCONTROL, false, true, true, false, false, false);
        assert(!d.trigger);
        (void)hotkeys.handle(VK_DELETE, false, true, false, false, false, false);
        (void)hotkeys.handle('X', true, false, false, false, false, false, 1000);
        hotkeys.reconcile_held_keys(VK_LCONTROL, 2499, [](int) { return false; });
        hotkeys.reconcile_held_keys(VK_LCONTROL, 2500, [](int key) { return key == 'X'; });
        (void)hotkeys.handle(VK_LCONTROL, true, false, false, false, false, false);
        (void)hotkeys.handle(VK_LMENU, true, false, true, false, false, false);
        assert(!hotkeys.handle(VK_LMENU, false, true, true, true, false, false).trigger);
        (void)hotkeys.handle(VK_LCONTROL, false, true, true, false, false, false);
        // Simulate a missed release on a secure desktop.
        hotkeys.reconcile_held_keys(VK_LCONTROL, 2501, [](int) { return false; });
        // Pure Ctrl+Alt tap (no intervening key) DOES reveal on release.
        d = hotkeys.handle(VK_LCONTROL, true, false, false, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_LMENU, true, false, true, false, false, false);
        assert(!d.trigger);
        d = hotkeys.handle(VK_LMENU, false, true, true, true, false, false);
        assert(d.trigger);
        // VK_PAUSE remains disabled in active mode too.
        d = hotkeys.handle(VK_PAUSE, true, false, false, false, false, false);
        assert(!d.swallow && !d.trigger);
        hotkeys.set_require_clean_chord_release(false);
    }

    // 2. Monitor geometry and custom images
    {
        MONITORINFO primary_mi{};
        primary_mi.cbSize = sizeof(primary_mi);
        primary_mi.dwFlags = MONITORINFOF_PRIMARY;
        primary_mi.rcMonitor = RECT{0, 0, 1920, 1080};
        primary_mi.rcWork = RECT{0, 0, 1920, 1032};
        const RECT primary_rect = bosskey::win::cover_detail::target_rect_for_monitor(primary_mi);
        assert(EqualRect(&primary_rect, &primary_mi.rcWork));

        using bosskey::win::cover_detail::reserve_tray_edge;
        auto stale = primary_mi;
        stale.rcWork = stale.rcMonitor;
        const RECT bottom{0, 1032, 1920, 1080};
        const auto corrected = reserve_tray_edge(stale, bottom, false);
        assert(EqualRect(&corrected, &primary_mi.rcWork));
        assert(reserve_tray_edge(stale, bottom, true).bottom == 1080);
        assert(reserve_tray_edge(stale, RECT{0, 0, 1920, 52}, false).top == 52);
        assert(reserve_tray_edge(stale, RECT{0, 0, 64, 1080}, false).left == 64);
        assert(reserve_tray_edge(stale, RECT{1856, 0, 1920, 1080}, false).right == 1856);
        assert(reserve_tray_edge(stale, RECT{0, 1078, 1920, 1080}, false).bottom == 1080);
        assert(reserve_tray_edge(stale, RECT{20, 940, 800, 1080}, false).bottom == 1080);
        assert(reserve_tray_edge(stale, stale.rcMonitor, false).bottom == 1080);

        MONITORINFO secondary_mi{};
        secondary_mi.cbSize = sizeof(secondary_mi);
        secondary_mi.dwFlags = 0;
        secondary_mi.rcMonitor = RECT{1920, 0, 3840, 1080};
        secondary_mi.rcWork = RECT{1920, 0, 3840, 1032};
        const RECT secondary_rect = bosskey::win::cover_detail::target_rect_for_monitor(secondary_mi);
        assert(EqualRect(&secondary_rect, &secondary_mi.rcMonitor));

        const auto cap_dir = std::filesystem::temp_directory_path() /
            (L"bosskey-capture-test-" + std::to_wstring(GetCurrentProcessId()));
        std::error_code ec;
        std::filesystem::remove_all(cap_dir, ec);
        std::filesystem::create_directories(cap_dir, ec);
        {
            HDC mem_dc = CreateCompatibleDC(nullptr);
            HBITMAP mem_bmp = CreateCompatibleBitmap(mem_dc, 64, 48);
            assert(mem_dc && mem_bmp);
            const HGDIOBJ prev_bmp = SelectObject(mem_dc, mem_bmp);
            const RECT r{0, 0, 64, 48};
            assert(bosskey::win::cover_detail::next_user_scene_slot(cap_dir) == 1);
            const auto orphan = cap_dir / L"user_scene_01_2.png";
            std::ofstream(orphan) << "existing";
            assert(bosskey::win::cover_detail::next_user_scene_slot(cap_dir) == 2);
            std::filesystem::remove(orphan);
            const auto p1 = cap_dir / L"user_scene_01.png";
            assert(bosskey::win::cover_detail::capture_dc_rect_to_png(mem_dc, r, p1));
            assert(std::filesystem::is_regular_file(p1, ec) && std::filesystem::file_size(p1, ec) > 0);
            assert(bosskey::win::cover_detail::next_user_scene_slot(cap_dir) == 2);
            const auto p2 = cap_dir / L"user_scene_02.png";
            assert(bosskey::win::cover_detail::capture_dc_rect_to_png(mem_dc, r, p2));
            assert(std::filesystem::is_regular_file(p2, ec) && std::filesystem::file_size(p2, ec) > 0);
            SelectObject(mem_dc, prev_bmp);
            DeleteObject(mem_bmp);
            DeleteDC(mem_dc);
        }
        if (const auto cap_live = bosskey::win::capture_workspace_scene(cap_dir)) {
            assert(cap_live->monitor_count >= 1);
            assert(cap_live->primary_path.filename() == "user_scene_03.png");
            assert(std::filesystem::is_regular_file(cap_live->primary_path, ec));
        }
        {
            using bosskey::boss_key::CoverStyle;
            const HINSTANCE instance = GetModuleHandleW(nullptr);
            bosskey::win::BossCoverOverlay overlay;
            if (!overlay.prepare(instance, cap_dir / L"user_scene_01.png", true, CoverStyle::custom_image) ||
                overlay.is_live() ||
                (GetWindowLongPtrW(overlay.primary_hwnd(), GWL_EXSTYLE) & WS_EX_LAYERED) == 0) {
                std::cerr << "Could not prepare a custom image cover.\n";
                return 1;
            }
            const auto invalid_image = cap_dir / L"invalid.png";
            {
                std::ofstream invalid(invalid_image, std::ios::binary);
                invalid << "invalid image";
            }
            if (!overlay.prepare(instance, invalid_image, true, CoverStyle::custom_image) ||
                !overlay.is_live()) {
                std::cerr << "An invalid custom image did not fall back to an interactive scene.\n";
                return 1;
            }
            std::filesystem::copy_file(cap_dir / L"user_scene_01.png", invalid_image,
                                       std::filesystem::copy_options::overwrite_existing);
            assert(overlay.prepare(instance, invalid_image, true, CoverStyle::custom_image) && !overlay.is_live());
            std::filesystem::remove(invalid_image);
            assert(overlay.prepare(instance, invalid_image, true, CoverStyle::custom_image) && overlay.is_live());
            bosskey::boss_key::BossKeyConfig cfg;
            cfg.cover_image_path = "\xff.png";
            assert(cfg.image_path().empty());
            cfg.cover_style = CoverStyle::custom_image;
            assert(cfg.image_path().empty());
        }
        std::filesystem::remove_all(cap_dir, ec);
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
        if (!overlay.prepare(inst, {}, true) ||
            overlay.monitor_count() == 0 || overlay.is_active()) {
            std::cerr << "Could not prepare the hidden Boss Key cover.\n";
            return 1;
        }
        struct CoverWindows {
            const bosskey::win::BossCoverOverlay& overlay;
            std::size_t topmost_cover = 0;
            std::size_t full_monitor_rect = 0;
        } windows{overlay};
        EnumThreadWindows(GetCurrentThreadId(), [](HWND hwnd, LPARAM param) -> BOOL {
            auto& windows = *reinterpret_cast<CoverWindows*>(param);
            if (windows.overlay.owns(hwnd)) {
                const auto style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                constexpr LONG_PTR kExpected = WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
                if ((style & kExpected) == kExpected && (style & WS_EX_NOACTIVATE) == 0) {
                    ++windows.topmost_cover;
                }
                RECT wr{};
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                const HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                if (GetWindowRect(hwnd, &wr) && mon && GetMonitorInfoW(mon, &mi)) {
                    const RECT expected = bosskey::win::cover_detail::target_rect_for_monitor(mi);
                    if (EqualRect(&wr, &expected)) {
                        ++windows.full_monitor_rect;
                    }
                }
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&windows));
        if (windows.topmost_cover != overlay.monitor_count() ||
            windows.full_monitor_rect != overlay.monitor_count()) {
            std::cerr << "Boss Key covers must be topmost tool windows with the expected monitor bounds.\n";
            return 1;
        }
        overlay.destroy();
    }

    // 4. Safe controller lifecycle without muting system audio
    {
        bosskey::win::BossAudioController audio;
        assert(!audio.has_saved());
        assert(audio.restore() == 0);

        // Disconnected/invalidated audio endpoint must be evicted on restore, not stuck forever.
        {
            auto active_dev = Microsoft::WRL::Make<MockAudioDevice>();
            auto active_vol = Microsoft::WRL::Make<MockAudioEndpointVolume>();
            auto unplugged_dev = Microsoft::WRL::Make<MockAudioDevice>();
            unplugged_dev->state = DEVICE_STATE_UNPLUGGED;
            auto unplugged_vol = Microsoft::WRL::Make<MockAudioEndpointVolume>();
            unplugged_vol->set_mute_hr = bosskey::win::detail::kAudclntEDeviceInvalidated;

            audio.track_endpoint(active_dev, active_vol, L"dev-active", false);
            audio.track_endpoint(unplugged_dev, unplugged_vol, L"dev-unplugged", false);
            assert(audio.saved_count() == 2);
            assert(audio.restore() == 0);
            assert(!audio.has_saved());
            assert(active_vol->last_mute == FALSE);

            // Transient failure on an active device is retained until it succeeds.
            auto flaky_dev = Microsoft::WRL::Make<MockAudioDevice>();
            auto flaky_vol = Microsoft::WRL::Make<MockAudioEndpointVolume>();
            flaky_vol->set_mute_hr = E_FAIL;
            audio.track_endpoint(flaky_dev, flaky_vol, L"dev-flaky", false);
            assert(audio.restore() == 1);
            assert(audio.saved_count() == 1);
            flaky_vol->set_mute_hr = S_OK;
            assert(audio.restore() == 0);
            assert(!audio.has_saved());
            assert(flaky_vol->last_mute == FALSE);
        }

        {
            auto mic = Microsoft::WRL::Make<MockAudioEndpointVolume>();
            auto dev = Microsoft::WRL::Make<MockAudioDevice>();
            assert(audio.mute_endpoint(dev, mic, L"mic") && audio.saved_count() == 0);
            mic->last_mute = FALSE;
            assert(audio.mute_endpoint(dev, mic, L"mic") && mic->last_mute);
            auto reconnected = Microsoft::WRL::Make<MockAudioEndpointVolume>();
            reconnected->last_mute = FALSE;
            assert(audio.mute_endpoint(dev, reconnected, L"mic") && reconnected->last_mute);
            assert(audio.saved_count() == 1 && audio.restore() == 0);
            assert(!reconnected->last_mute && mic->set_mute_calls == 1);
        }
        {
            bosskey::win::AsyncAudioWorker<DelayedAudio> worker;
            worker.mute_async();
            assert(pump_until([] { return DelayedAudio::mutes.load() >= 2; }, std::chrono::milliseconds(3200)));
            worker.restore_async({L"live", L"disk", L"disk"});
            assert(worker.finish_pending());
            assert(!worker.has_saved() && DelayedAudio::recovered == 1);
        }
        {
            DelayedAudio::blocked = true;
            bosskey::win::AsyncAudioWorker<DelayedAudio> worker;
            worker.mute_async();
            worker.restore_async({L"pending"});
            assert(pump_until([] { return DelayedAudio::restores.load() >= 2; }, std::chrono::milliseconds(1000)));
            assert(!worker.finish_pending(30));
            assert(worker.saved_device_ids().size() == 2);
        }
        DelayedAudio::blocked = false;
        assert(pump_until([] { return DelayedAudio::recovered.load() == 2; }, std::chrono::milliseconds(1000)));
        bosskey::win::BossMediaController media;
        assert(media.paused_count() == 0);
        assert(media.restore_media() == 0);

        using namespace bosskey::win::media_detail;
        auto operation = Microsoft::WRL::Make<TestTransportOperation>();
        assert(operation);
        TrackedMediaSession session;
        session.operation = operation;
        session.poll();
        assert(session.state == TrackedMediaSession::State::pausing);
        operation->status = ABI::Windows::Foundation::AsyncStatus::Completed;
        session.poll();
        assert(session.state == TrackedMediaSession::State::finished);

        operation->result = true;
        session.state = TrackedMediaSession::State::pausing;
        session.operation = operation;
        session.poll();
        assert(session.state == TrackedMediaSession::State::paused);

        operation->result = false;
        session.state = TrackedMediaSession::State::resuming;
        session.operation = operation;
        session.poll();
        assert(session.state == TrackedMediaSession::State::paused);

        // A second failed resume (e.g., closed media player) evicts the dead session.
        session.state = TrackedMediaSession::State::resuming;
        session.operation = operation;
        session.poll();
        assert(session.state == TrackedMediaSession::State::finished);

        // AsyncStatus::Error immediately evicts the session.
        session.resume_failures = 0;
        operation->status = ABI::Windows::Foundation::AsyncStatus::Error;
        session.state = TrackedMediaSession::State::resuming;
        session.operation = operation;
        session.poll();
        assert(session.state == TrackedMediaSession::State::finished);

        operation->status = ABI::Windows::Foundation::AsyncStatus::Completed;
        operation->result = true;
        session.resume_failures = 0;
        session.state = TrackedMediaSession::State::resuming;
        session.operation = operation;
        session.poll();
        assert(session.state == TrackedMediaSession::State::finished);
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

    // 6. BossProcessFreezer self-protection & Raw Input hotkey state machine
    {
        bosskey::win::BossProcessFreezer freezer;
        assert(!freezer.has_frozen());
        assert(freezer.suspend_process(0, "") == bosskey::win::BossProcessFreezer::SuspendStatus::skipped_protected);
        assert(freezer.suspend_process(GetCurrentProcessId(), "") ==
               bosskey::win::BossProcessFreezer::SuspendStatus::skipped_protected);
        assert(!freezer.has_frozen());
        assert(freezer.resume_all() == 0);

        // Raw Input (RIDEV_INPUTSINK) hotkey tests:
        // - Left/Right Ctrl+Alt activation & clean release reveal
        // - Fast asynchronous tap where OS key state already released before WM_INPUT dequeues
        // - AltGr / injected (hDevice == nullptr) rejection
        // - Shell navigation detection (Win, Alt+Tab, Ctrl+Shift+Esc)
        bosskey::win::BossHotkeys rhk;
        auto mk_raw = [](USHORT make, USHORT flags, USHORT vk) {
            RAWKEYBOARD kb{};
            kb.MakeCode = make;
            kb.Flags = flags;
            kb.VKey = vk;
            return kb;
        };

        {
            bosskey::win::BossHotkeys multi;
            multi.set_require_clean_chord_release(true);
            int keyboard1 = 1, keyboard2 = 2;
            auto key = [&](HANDLE device, USHORT vk, bool down) {
                RAWINPUT raw{};
                raw.header.dwType = RIM_TYPEKEYBOARD;
                raw.header.hDevice = device;
                raw.data.keyboard = mk_raw(0, down ? 0 : RI_KEY_BREAK, vk);
                return multi.handle_raw_input(raw).decision.trigger;
            };
            auto chord = [&](HANDLE ctrl, HANDLE alt) {
                assert(!key(ctrl, VK_CONTROL, true));
                assert(!key(alt, VK_MENU, true));
                const bool reveal = key(alt, VK_MENU, false);
                assert(!key(ctrl, VK_CONTROL, false));
                return reveal;
            };
            assert(!chord(&keyboard1, &keyboard2));
            assert(!key(&keyboard1, 'X', true));
            assert(!key(&keyboard2, 'X', true));
            assert(!key(&keyboard1, 'X', false));
            assert(!chord(&keyboard1, &keyboard1));
            multi.remove_device(&keyboard2);
            assert(chord(&keyboard1, &keyboard1));
        }

        // Injected events (hDevice == nullptr) must be ignored
        auto rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x1D, 0, VK_CONTROL), false, true, false, false, false, false, false, 1000);
        assert(!rr.decision.trigger);

        // Fast asynchronous LCtrl+LAlt tap: os_lctrl is already false when LAlt down is dequeued 20 ms later!
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x1D, 0, VK_CONTROL), true, false, false, false, false, false, false, 1000);
        assert(!rr.decision.trigger);
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x38, 0, VK_MENU), true, false, false, false, false, false, false, 1020);
        assert(rr.decision.trigger);
        // Release both
        (void)rhk.handle_raw_keyboard_with_os(mk_raw(0x38, RI_KEY_BREAK, VK_MENU), true, false, false, false, false, false, false, 1030);
        (void)rhk.handle_raw_keyboard_with_os(mk_raw(0x1D, RI_KEY_BREAK, VK_CONTROL), true, false, false, false, false, false, false, 1040);

        // Active mode (clean chord release to reveal): works even with stale OS key state
        rhk.set_require_clean_chord_release(true);
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x1D, RI_KEY_E0, VK_CONTROL), true, false, false, false, false, false, false, 2000);
        assert(!rr.decision.trigger);
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x38, RI_KEY_E0, VK_MENU), true, false, false, false, false, false, false, 2020);
        assert(!rr.decision.trigger); // armed, waits for release
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x38, RI_KEY_E0 | RI_KEY_BREAK, VK_MENU), true, false, false, false, false, false, false, 2040);
        assert(rr.decision.trigger);
        (void)rhk.handle_raw_keyboard_with_os(mk_raw(0x1D, RI_KEY_E0 | RI_KEY_BREAK, VK_CONTROL), true, false, false, false, false, false, false, 2050);

        // AltGr (RAlt alone or synthetic 0x21D LCtrl + RAlt) must NEVER trigger
        rhk.set_require_clean_chord_release(false);
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x21D, 0, VK_CONTROL), true, false, false, false, false, false, false, 3000);
        assert(!rr.decision.trigger);
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x38, RI_KEY_E0, VK_MENU), true, false, false, false, true, false, false, 3010);
        assert(!rr.decision.trigger);
        (void)rhk.handle_raw_keyboard_with_os(mk_raw(0x38, RI_KEY_E0 | RI_KEY_BREAK, VK_MENU), true, false, false, false, false, false, false, 3020);

        // Shell nav detection (Alt+Tab and Win key)
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x38, 0, VK_MENU), true, false, true, false, false, false, false, 4000);
        assert(!rr.is_shell_nav);
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x0F, 0, VK_TAB), true, false, true, false, false, false, false, 4010);
        assert(rr.is_shell_nav);
        (void)rhk.handle_raw_keyboard_with_os(mk_raw(0x0F, RI_KEY_BREAK, VK_TAB), true, false, true, false, false, false, false, 4020);
        (void)rhk.handle_raw_keyboard_with_os(mk_raw(0x38, RI_KEY_BREAK, VK_MENU), true, false, false, false, false, false, false, 4030);

        // Stale missed-KEYUP self-heal after > 1500 ms (e.g. Shift lost across UAC/Lock)
        (void)rhk.handle_raw_keyboard_with_os(mk_raw(0x2A, 0, VK_SHIFT), true, false, false, false, false, true, false, 5000);
        // 2000 ms later os_shift is false -> Shift self-heals and LCtrl+LAlt triggers cleanly
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x1D, 0, VK_CONTROL), true, true, false, false, false, false, false, 7000);
        assert(!rr.decision.trigger);
        rr = rhk.handle_raw_keyboard_with_os(mk_raw(0x38, 0, VK_MENU), true, true, true, false, false, false, false, 7020);
        assert(rr.decision.trigger);

        // Verify live OS RegisterRawInputDevices(RIDEV_INPUTSINK) on an HWND_MESSAGE sink succeeds.
        {
            const HINSTANCE inst = GetModuleHandleW(nullptr);
            WNDCLASSW rwc{};
            rwc.hInstance = inst;
            rwc.lpfnWndProc = DefWindowProcW;
            rwc.lpszClassName = L"BossKeyRawInputTestSink";
            (void)RegisterClassW(&rwc);
            HWND sink = CreateWindowExW(0, rwc.lpszClassName, L"", 0, 0, 0, 0, 0,
                                        HWND_MESSAGE, nullptr, inst, nullptr);
            assert(sink != nullptr);
            RAWINPUTDEVICE rid{};
            rid.usUsagePage = 0x01;
            rid.usUsage = 0x06;
            rid.dwFlags = RIDEV_INPUTSINK;
            rid.hwndTarget = sink;
            assert(RegisterRawInputDevices(&rid, 1, sizeof(rid)) != FALSE);
            rid.dwFlags = RIDEV_REMOVE;
            rid.hwndTarget = nullptr;
            assert(RegisterRawInputDevices(&rid, 1, sizeof(rid)) != FALSE);
            DestroyWindow(sink);
        }

        // Verify opt-in BossPerfLogger writes timing lines only when enabled.
        {
            const auto perf_path = std::filesystem::temp_directory_path() /
                (L"bosskey-perf-test-" + std::to_wstring(GetCurrentProcessId()) + L".log");
            std::error_code ec;
            std::filesystem::remove(perf_path, ec);
            auto& perf = bosskey::win::BossPerfLogger::instance();
            perf.configure(false, perf_path);
            perf.logf("SHOULD_NOT_WRITE");
            assert(!std::filesystem::exists(perf_path, ec));

            perf.configure(true, perf_path);
            perf.mark_activation_start();
            perf.logf("TEST_EVENT val=%d", 42);
            perf.configure(false, {});
            std::ifstream in(perf_path, std::ios::binary);
            std::string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            in.close();
            std::filesystem::remove(perf_path, ec);
            assert(body.find("TEST_EVENT val=42") != std::string::npos);
        }
    }

    // 7. TrayMenuLayout & tray_menu_placement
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

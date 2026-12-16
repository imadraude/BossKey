#pragma once
#ifndef _WIN32
#error "bosskey/windows/boss_cover.hpp is Windows-only"
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "bosskey/boss_key.hpp"
#include "bosskey/windows/live_sysadmin_scene.hpp"
#include "bosskey/windows/boss_perf.hpp"
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_set>
#include <array>
#include <vector>

namespace bosskey::win {

namespace cover_detail {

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

inline bool apply_affinity(HWND hwnd, bool allow_capture) noexcept {
    const DWORD desired = allow_capture ? 0u : 0x11u;
    DWORD actual = 0;
    return hwnd && SetWindowDisplayAffinity(hwnd, desired) &&
           GetWindowDisplayAffinity(hwnd, &actual) && actual == desired;
}

struct MonitorRect {
    RECT rect{};
    bool primary = false;
};

[[nodiscard]] inline RECT target_rect_for_monitor(const MONITORINFO& mi) noexcept {
    const bool primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    if (primary) {
        const int work_w = mi.rcWork.right - mi.rcWork.left;
        const int work_h = mi.rcWork.bottom - mi.rcWork.top;
        if (work_w > 0 && work_h > 0) return mi.rcWork;
    }
    return mi.rcMonitor;
}

// During a display mode switch Explorer can update the tray before rcWork catches up.
// Only reserve a full edge of the primary monitor, never an arbitrary floating window.
[[nodiscard]] inline RECT reserve_tray_edge(const MONITORINFO& mi, const RECT& tray,
                                             bool auto_hide) noexcept {
    RECT work = target_rect_for_monitor(mi);
    const auto& m = mi.rcMonitor;
    if (auto_hide || !(mi.dwFlags & MONITORINFOF_PRIMARY)) return work;
    RECT r{};
    if (!IntersectRect(&r, &m, &tray)) return work;
    const LONG w = r.right - r.left, h = r.bottom - r.top;
    if (w == m.right - m.left && h >= 8 && h <= (m.bottom - m.top) / 4) {
        if (r.top == m.top) work.top = std::max(work.top, r.bottom);
        if (r.bottom == m.bottom) work.bottom = std::min(work.bottom, r.top);
    } else if (h == m.bottom - m.top && w >= 8 && w <= (m.right - m.left) / 4) {
        if (r.left == m.left) work.left = std::max(work.left, r.right);
        if (r.right == m.right) work.right = std::min(work.right, r.left);
    }
    return IsRectEmpty(&work) ? target_rect_for_monitor(mi) : work;
}

[[nodiscard]] inline bool taskbar_auto_hidden() noexcept {
    APPBARDATA data{};
    data.cbSize = sizeof(data);
    return (SHAppBarMessage(ABM_GETSTATE, &data) & ABS_AUTOHIDE) != 0;
}

inline BOOL CALLBACK enum_monitor_proc(HMONITOR monitor, HDC, LPRECT, LPARAM lp) {
    auto* list = reinterpret_cast<std::vector<MonitorRect>*>(lp);
    if (!list) return FALSE;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(monitor, &mi)) {
        RECT target = target_rect_for_monitor(mi);
        if ((mi.dwFlags & MONITORINFOF_PRIMARY) && EqualRect(&target, &mi.rcMonitor)) {
            RECT tray{};
            if (const HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
                bar && GetWindowRect(bar, &tray)) {
                target = reserve_tray_edge(mi, tray, taskbar_auto_hidden());
            }
        }
        const int w = target.right - target.left;
        const int h = target.bottom - target.top;
        if (w > 0 && h > 0) {
            list->push_back(MonitorRect{target, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0});
        }
    }
    return TRUE;
}

[[nodiscard]] inline std::vector<MonitorRect> enumerate_monitor_rects() {
    std::vector<MonitorRect> out;
    (void)EnumDisplayMonitors(nullptr, nullptr, enum_monitor_proc, reinterpret_cast<LPARAM>(&out));
    if (out.empty()) {
        RECT fallback{};
        if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &fallback, 0) ||
            fallback.right <= fallback.left || fallback.bottom <= fallback.top) {
            fallback = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        }
        if (fallback.right > fallback.left && fallback.bottom > fallback.top) {
            out.push_back(MonitorRect{fallback, true});
        }
    }
    std::sort(out.begin(), out.end(), [](const MonitorRect& a, const MonitorRect& b) {
        if (a.primary != b.primary) return a.primary > b.primary;
        if (a.rect.left != b.rect.left) return a.rect.left < b.rect.left;
        return a.rect.top < b.rect.top;
    });
    return out;
}

[[nodiscard]] inline bool is_shell_desktop_or_tray(HWND hwnd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return false;
    wchar_t cls[96]{};
    const int n = GetClassNameW(hwnd, cls, static_cast<int>(std::size(cls)));
    if (n <= 0) return false;
    const std::wstring_view name(cls, static_cast<std::size_t>(n));
    return name == L"Progman" ||
           name == L"WorkerW" ||
           name == L"Shell_TrayWnd" ||
           name == L"Shell_SecondaryTrayWnd" ||
           name == L"NotifyIconOverflowWindow" ||
           name == L"TopLevelWindowForOverflowXamlIsland" ||
           name == L"XamlExplorerHostIslandWindow" ||
           name == L"MultitaskingViewFrame" ||
           name == L"TaskListThumbnailWnd" ||
           name == L"TaskListOverlayWnd";
}

[[nodiscard]] inline bool is_taskbar_window(HWND hwnd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return false;
    wchar_t cls[64]{};
    const int n = GetClassNameW(hwnd, cls, static_cast<int>(std::size(cls)));
    if (n <= 0) return false;
    const std::wstring_view name(cls, static_cast<std::size_t>(n));
    return name == L"Shell_TrayWnd" || name == L"Shell_SecondaryTrayWnd";
}

[[nodiscard]] inline bool is_shell_ui_window(HWND hwnd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return false;
    wchar_t cls[96]{};
    const int n = GetClassNameW(hwnd, cls, static_cast<int>(std::size(cls)));
    bool maybe_xaml_popup = false;
    if (n > 0) {
        const std::wstring_view name(cls, static_cast<std::size_t>(n));
        if (name == L"Shell_TrayWnd" ||
            name == L"Shell_SecondaryTrayWnd" ||
            name == L"NotifyIconOverflowWindow" ||
            name == L"TopLevelWindowForOverflowXamlIsland" ||
            name == L"XamlExplorerHostIslandWindow" ||
            name == L"MultitaskingViewFrame" ||
            name == L"TaskListThumbnailWnd" ||
            name == L"TaskListOverlayWnd" ||
            name == L"UAC Input Indicator" ||
            name == L"UAC_InputIndicatorOverlayWnd" ||
            name == L"ForegroundStaging") {
            return true;
        }
        if (name == L"Xaml_WindowedPopupClass") {
            maybe_xaml_popup = true;
        }
    }
    DWORD pid = 0;
    (void)GetWindowThreadProcessId(hwnd, &pid);
    if (!pid) return false;
    const HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return false;
    wchar_t path[MAX_PATH * 4]{};
    DWORD size = static_cast<DWORD>(std::size(path));
    bool matched = false;
    if (QueryFullProcessImageNameW(proc, 0, path, &size) && size > 0) {
        const std::wstring_view full(path, size);
        const std::size_t slash = full.find_last_of(L"\\/");
        const std::wstring_view file = (slash == std::wstring_view::npos) ? full : full.substr(slash + 1);
        matched = (_wcsicmp(file.data(), L"StartMenuExperienceHost.exe") == 0) ||
                  (_wcsicmp(file.data(), L"SearchHost.exe") == 0) ||
                  (_wcsicmp(file.data(), L"SearchApp.exe") == 0) ||
                  (_wcsicmp(file.data(), L"ShellExperienceHost.exe") == 0) ||
                  (_wcsicmp(file.data(), L"ShellHost.exe") == 0) ||
                  (maybe_xaml_popup && _wcsicmp(file.data(), L"explorer.exe") == 0);
    }
    CloseHandle(proc);
    return matched;
}

[[nodiscard]] inline bool is_cursor_on_shell_ui() noexcept {
    POINT pt{};
    if (!GetCursorPos(&pt)) return false;
    if (const HWND under = WindowFromPoint(pt)) {
        const HWND root = GetAncestor(under, GA_ROOT);
        if (is_shell_ui_window(root ? root : under)) {
            return true;
        }
    }
    if (const HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONULL)) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            const bool inside_monitor = PtInRect(&mi.rcMonitor, pt) != FALSE;
            const bool inside_work = PtInRect(&mi.rcWork, pt) != FALSE;
            if (inside_monitor && !inside_work) {
                return true;
            }
        }
    }
    return false;
}

// A hidden or obscured taskbar can survive an asynchronous fullscreen minimize.
// HWND_TOP keeps the existing topmost band. Never activate Explorer or change its settings.
inline bool reveal_taskbar(HWND bar, HWND cover, bool auto_hide) noexcept {
    if (auto_hide || !bar || !cover || !IsWindowVisible(cover)) return false;
    RECT tray{}, bounds{}, overlap{};
    if (!GetWindowRect(bar, &tray) || !GetWindowRect(cover, &bounds) ||
        IsRectEmpty(&tray) || IntersectRect(&overlap, &tray, &bounds)) return false;
    const HMONITOR monitor = MonitorFromWindow(cover, MONITOR_DEFAULTTONULL);
    if (!monitor || MonitorFromWindow(bar, MONITOR_DEFAULTTONULL) != monitor) return false;
    if (IsWindowVisible(bar)) {
        const POINT center{tray.left + (tray.right - tray.left) / 2,
                           tray.top + (tray.bottom - tray.top) / 2};
        const HWND above = GetAncestor(WindowFromPoint(center), GA_ROOT);
        if (above == bar || (above && is_shell_ui_window(above))) return false;
    }
    return SetWindowPos(bar, HWND_TOP, 0, 0, 0, 0,
                        SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOOWNERZORDER |
                        SWP_ASYNCWINDOWPOS | SWP_SHOWWINDOW) != FALSE;
}

inline void mark_window_fullscreen(HWND hwnd, bool fullscreen) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    Microsoft::WRL::ComPtr<ITaskbarList2> taskbar;
    if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(taskbar.GetAddressOf()))) ||
        !taskbar) {
        return;
    }
    if (SUCCEEDED(taskbar->HrInit())) {
        (void)taskbar->MarkFullscreenWindow(hwnd, fullscreen ? TRUE : FALSE);
    }
}

inline bool present_solid_argb_rect(HWND hwnd, int x, int y, int w, int h, std::uint32_t argb) noexcept {
    if (!hwnd || w <= 0 || h <= 0) return false;
    HDC screen_dc = GetDC(nullptr);
    if (!screen_dc) return false;
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    if (!mem_dc) {
        ReleaseDC(nullptr, screen_dc);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        DeleteDC(mem_dc);
        ReleaseDC(nullptr, screen_dc);
        return false;
    }

    auto* pixels = static_cast<std::uint32_t*>(bits);
    std::fill_n(pixels, static_cast<std::size_t>(w) * static_cast<std::size_t>(h), argb);

    const HGDIOBJ prev = SelectObject(mem_dc, dib);
    POINT pt_dst{x, y};
    SIZE sz{w, h};
    POINT pt_src{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    const BOOL ok = UpdateLayeredWindow(hwnd, screen_dc, &pt_dst, &sz, mem_dc, &pt_src, 0, &blend, ULW_ALPHA);
    SelectObject(mem_dc, prev);
    DeleteObject(dib);
    DeleteDC(mem_dc);
    ReleaseDC(nullptr, screen_dc);
    return ok != FALSE;
}

struct DeleteCoverBitmap {
    void operator()(std::remove_pointer_t<HBITMAP>* bitmap) const noexcept { DeleteObject(bitmap); }
};
using CoverBitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, DeleteCoverBitmap>;

[[nodiscard]] inline bool find_png_encoder_clsid(CLSID& clsid) noexcept {
    UINT num = 0;
    UINT size = 0;
    if (Gdiplus::GetImageEncodersSize(&num, &size) != Gdiplus::Ok || size == 0) return false;
    std::vector<std::uint8_t> buf(size);
    auto* info = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, info) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < num; ++i) {
        if (info[i].MimeType && std::wstring_view(info[i].MimeType) == L"image/png") {
            clsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline CoverBitmap decode_cover_bitmap(
    int w, int h, const std::filesystem::path& image_path) noexcept
{
    if (w <= 0 || h <= 0 || image_path.empty()) return {};

    std::unique_ptr<Gdiplus::Bitmap> source(Gdiplus::Bitmap::FromFile(image_path.c_str(), FALSE));
    if (!source || source->GetLastStatus() != Gdiplus::Ok ||
        source->GetWidth() == 0 || source->GetHeight() == 0) return {};

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    CoverBitmap bitmap(CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    if (!bitmap || !bits) return {};

    Gdiplus::Bitmap target(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
    Gdiplus::Graphics graphics(&target);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    graphics.Clear(Gdiplus::Color(255, 24, 24, 27));
    if (graphics.DrawImage(source.get(), Gdiplus::Rect(0, 0, w, h), 0, 0,
                           static_cast<INT>(source->GetWidth()), static_cast<INT>(source->GetHeight()),
                           Gdiplus::UnitPixel) != Gdiplus::Ok) return {};
    return bitmap;
}

inline bool present_cover_bitmap(HWND hwnd, const RECT& rect, HBITMAP bitmap) noexcept {
    HDC mem_dc = CreateCompatibleDC(nullptr);
    if (!mem_dc) return false;
    const HGDIOBJ previous = SelectObject(mem_dc, bitmap);
    POINT dest{rect.left, rect.top};
    SIZE size{rect.right - rect.left, rect.bottom - rect.top};
    POINT src{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    const BOOL ok = UpdateLayeredWindow(hwnd, nullptr, &dest, &size, mem_dc, &src, 0, &blend, ULW_ALPHA);
    SelectObject(mem_dc, previous);
    DeleteDC(mem_dc);
    return ok != FALSE;
}

[[nodiscard]] inline int next_user_scene_slot(const std::filesystem::path& output_dir) {
    // Even an orphaned secondary image reserves its whole set.
    std::array<bool, 1000> used{};
    std::error_code ec;
    std::filesystem::directory_iterator it(output_dir, ec);
    for (; !ec && it != std::filesystem::directory_iterator{}; it.increment(ec)) {
        const auto name = it->path().filename().wstring();
        constexpr std::wstring_view prefix = L"user_scene_";
        if (_wcsnicmp(name.c_str(), prefix.data(), prefix.size()) != 0 ||
            name.size() < prefix.size() + 6 || _wcsicmp(name.c_str() + name.size() - 4, L".png")) continue;
        const auto first = name.c_str() + prefix.size();
        wchar_t* end = nullptr;
        const long slot = std::wcstol(first, &end, 10);
        if (slot > 0 && slot < 1000 && (end == name.c_str() + name.size() - 4 || *end == L'_'))
            used[static_cast<std::size_t>(slot)] = true;
    }
    if (ec) return 0;
    for (int slot = 1; slot <= 999; ++slot) {
        if (!used[slot]) return slot;
    }
    return 0;
}

[[nodiscard]] inline bool capture_dc_rect_to_png(
    HDC src_dc,
    const RECT& r,
    const std::filesystem::path& target_path)
{
    if (!src_dc || target_path.empty()) return false;
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return false;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    CoverBitmap dib(CreateDIBSection(src_dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    HDC mem_dc = CreateCompatibleDC(src_dc);
    if (!dib || !bits || !mem_dc) {
        if (mem_dc) DeleteDC(mem_dc);
        return false;
    }

    const HGDIOBJ prev = SelectObject(mem_dc, dib.get());
    BOOL blt_ok = BitBlt(mem_dc, 0, 0, w, h, src_dc, r.left, r.top, SRCCOPY | CAPTUREBLT);
    if (!blt_ok) {
        blt_ok = BitBlt(mem_dc, 0, 0, w, h, src_dc, r.left, r.top, SRCCOPY);
    }
    GdiFlush();
    SelectObject(mem_dc, prev);
    DeleteDC(mem_dc);
    if (!blt_ok) return false;

    auto* px = static_cast<std::uint32_t*>(bits);
    const std::size_t total = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    for (std::size_t p = 0; p < total; ++p) {
        px[p] |= 0xFF000000u;
    }

    struct ScopedGdiplus {
        ULONG_PTR token = 0;
        bool ok = false;
        ScopedGdiplus() noexcept {
            Gdiplus::GdiplusStartupInput input;
            ok = (Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
        }
        ~ScopedGdiplus() {
            if (ok) Gdiplus::GdiplusShutdown(token);
        }
    } gdiplus;
    if (!gdiplus.ok) return false;

    CLSID png_clsid{};
    if (!find_png_encoder_clsid(png_clsid)) return false;

    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, static_cast<BYTE*>(bits));
    return bmp.Save(target_path.c_str(), &png_clsid, nullptr) == Gdiplus::Ok;
}

} // namespace cover_detail

struct CapturedWorkspaceScene {
    std::filesystem::path primary_path;
    std::size_t monitor_count = 0;
};

[[nodiscard]] inline std::optional<CapturedWorkspaceScene> capture_workspace_scene(
    const std::filesystem::path& output_dir)
{
    if (output_dir.empty()) return std::nullopt;
    std::error_code ec;
    std::filesystem::create_directories(output_dir, ec);
    if (ec) return std::nullopt;

    const auto monitors = cover_detail::enumerate_monitor_rects();
    if (monitors.empty()) return std::nullopt;

    const int slot = cover_detail::next_user_scene_slot(output_dir);
    if (!slot) return std::nullopt;
    std::filesystem::path primary_path;
    HDC screen_dc = GetDC(nullptr);
    if (!screen_dc) return std::nullopt;

    bool all_saved = true;
    std::vector<std::filesystem::path> saved_files;
    saved_files.reserve(monitors.size());
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        wchar_t fname[48]{};
        if (i == 0) {
            std::swprintf(fname, std::size(fname), L"user_scene_%02d.png", slot);
        } else {
            std::swprintf(fname, std::size(fname), L"user_scene_%02d_%zu.png", slot, i + 1);
        }
        const std::filesystem::path target_path = output_dir / fname;
        if (i == 0) primary_path = target_path;

        // Reserve the destination atomically, including secondary files.
        const HANDLE reserved = CreateFileW(target_path.c_str(), GENERIC_WRITE, 0, nullptr,
                                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (reserved == INVALID_HANDLE_VALUE) {
            all_saved = false;
            break;
        }
        CloseHandle(reserved);
        saved_files.push_back(target_path);
        if (!cover_detail::capture_dc_rect_to_png(screen_dc, monitors[i].rect, target_path)) {
            all_saved = false;
            break;
        }
    }

    ReleaseDC(nullptr, screen_dc);
    if (!all_saved || primary_path.empty()) {
        for (const auto& partial : saved_files) {
            std::filesystem::remove(partial, ec);
        }
        return std::nullopt;
    }
    return CapturedWorkspaceScene{std::move(primary_path), monitors.size()};
}

class BossCoverOverlay {
public:
    BossCoverOverlay() = default;

    void set_rotation_path(const std::filesystem::path& path) {
        rotation_path_ = path;
        rotation_temp_ = path;
        rotation_temp_ += L".tmp";
        boss_key::LiveSceneQueue::Snapshot snapshot{};
        FILE* file = nullptr;
        if (_wfopen_s(&file, path.c_str(), L"rb") == 0) {
            if (std::fread(snapshot.data(), 1, snapshot.size(), file) == snapshot.size() &&
                std::fgetc(file) == EOF) (void)live_queue_.restore(snapshot);
            std::fclose(file);
        }
    }
    ~BossCoverOverlay() { destroy(); }

    BossCoverOverlay(const BossCoverOverlay&) = delete;
    BossCoverOverlay& operator=(const BossCoverOverlay&) = delete;

    [[nodiscard]] bool is_active() const noexcept { return active_; }
    [[nodiscard]] bool is_live() const noexcept { return cover_style_ == boss_key::CoverStyle::live; }
    [[nodiscard]] std::size_t monitor_count() const noexcept { return windows_.size(); }
    [[nodiscard]] HWND primary_hwnd() const noexcept { return windows_.empty() ? nullptr : windows_.front().hwnd; }

    [[nodiscard]] bool has_yielded_window() const noexcept {
        return std::ranges::any_of(windows_, [](const auto& win) { return win.yielded; });
    }

    [[nodiscard]] bool focus_return_pending() const noexcept {
        return focus_return_until_ && GetTickCount64() < focus_return_until_;
    }

    [[nodiscard]] bool owns(HWND hwnd) const noexcept {
        if (!hwnd) return false;
        for (const auto& win : windows_) {
            if (win.hwnd == hwnd) return true;
        }
        return false;
    }

    void set_capture_allowed(bool allow_capture) noexcept {
        allow_capture_ = allow_capture;
        for (auto& win : windows_)
            win.affinity_ok = cover_detail::apply_affinity(win.hwnd, allow_capture);
    }

    [[nodiscard]] bool affinity_error() const noexcept {
        return std::ranges::any_of(windows_, [](const auto& w) { return !w.affinity_ok; });
    }

    [[nodiscard]] bool display_error() const noexcept {
        return rebuild_failed_ || std::ranges::any_of(windows_, [](const auto& w) {
            return w.render_failed;
        });
    }

    bool prepare(HINSTANCE instance,
                 const std::filesystem::path& configured_image,
                 bool allow_capture,
                 boss_key::CoverStyle style = boss_key::CoverStyle::live,
                 boss_key::LiveSceneKind live_scene = boss_key::LiveSceneKind::auto_cycle) {
        if (allow_capture != allow_capture_) set_capture_allowed(allow_capture);
        const auto image = style == boss_key::CoverStyle::custom_image
            ? configured_image : std::filesystem::path{};
        if (image == configured_image_ && live_scene == configured_live_scene_ &&
            windows_intact_for_current_monitors() &&
            (image.empty() || (!is_live() && image_files_ == image_files(image, windows_.size())))) {
            return true;
        }

        configured_image_ = image;
        configured_live_scene_ = live_scene;
        cover_style_ = image.empty() ? boss_key::CoverStyle::live : boss_key::CoverStyle::custom_image;
        if (is_live()) select_live_scene();
        if (rebuild_windows(instance)) return true;
        destroy_windows();
        return false;
    }

    bool show(HINSTANCE instance,
              const std::filesystem::path& configured_image,
              bool allow_capture,
              boss_key::CoverStyle style = boss_key::CoverStyle::live,
              boss_key::LiveSceneKind live_scene = boss_key::LiveSceneKind::auto_cycle) {
        if (active_) {
            if (!covers_visible()) {
                (void)rebuild_windows(instance);
                show_windows();
            }
            return covers_visible();
        }
        if (!prepare(instance, configured_image, allow_capture, style, live_scene)) return false;
        show_windows();
        if (!covers_visible()) {
            (void)rebuild_windows(instance);
            show_windows();
        }
        return covers_visible();
    }

    void hide() noexcept {
        if (!active_) return;
        internal_hide_ = true;
        for (auto& win : windows_) {
            win.yielded = false;
            win.tracking_leave = false;
            if (win.hwnd) {
                KillTimer(win.hwnd, kRaiseTopmost);
                KillTimer(win.hwnd, kLiveAnimTimer);
                if (!win.primary) {
                    cover_detail::mark_window_fullscreen(win.hwnd, false);
                }
                ShowWindow(win.hwnd, SW_HIDE);
            }
        }
        live_timer_interval_ms_ = 0u;
        active_ = false;
        focus_return_until_ = 0;
        internal_hide_ = false;
        advance_live_scenes_while_hidden();
    }

    [[nodiscard]] bool needs_topmost_raise() const noexcept {
        if (!active_ || windows_.empty()) return false;
        for (const auto& win : windows_) {
            if (needs_topmost_raise_for(win)) return true;
        }
        return false;
    }

    // An overlay or popup can precede the foreground app in the Z order.
    // Place the cover relative to the selected app, never to that overlay.
    void sync_zorder_for_allowed(const std::unordered_set<DWORD>& allowed, HWND foreground) noexcept {
        if (!active_) return;
        const bool was_working = has_yielded_window();
        for (auto& win : windows_) {
            if (!win.hwnd || !IsWindow(win.hwnd)) continue;
            if (foreground == win.hwnd && is_live()) {
                if (win.yielded || needs_topmost_raise_for(win)) raise_window_topmost(win);
                win.yielded = false;
                continue;
            }
            HWND lowest = nullptr;
            bool blocked = false;
            if (!allowed.empty()) {
                for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
                    if (owns(w) || !IsWindowVisible(w) || IsIconic(w)) continue;
                    RECT rc{}, overlap{};
                    if (!GetWindowRect(w, &rc) || !IntersectRect(&overlap, &rc, &win.rect) ||
                        rc.right - rc.left <= 10 || rc.bottom - rc.top <= 10) continue;
                    if (cover_detail::is_shell_desktop_or_tray(w) || cover_detail::is_dwm_cloaked(w)) continue;
                    DWORD pid = 0;
                    GetWindowThreadProcessId(w, &pid);
                    if (allowed.contains(pid)) {
                        if (!blocked || w == foreground) lowest = w;
                        if (blocked && w == foreground) break;
                        continue;
                    }
                    const auto style = GetWindowLongPtrW(w, GWL_EXSTYLE);
                    if (style & (WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT)) continue;
                    if (cover_detail::is_shell_ui_window(w)) continue;
                    // Do not expose a buried, inactive app through an unrelated window.
                    if (lowest) break;
                    blocked = true;
                }
            }
            if (lowest) {
                const bool topmost = (GetWindowLongPtrW(win.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
                if (topmost && !win.primary) cover_detail::mark_window_fullscreen(win.hwnd, false);
                const auto place = [&](HWND after) {
                    return SetWindowPos(win.hwnd, after, win.rect.left, win.rect.top,
                        win.rect.right - win.rect.left, win.rect.bottom - win.rect.top,
                        SWP_SHOWWINDOW | SWP_NOACTIVATE) != FALSE;
                };
                if ((!topmost || place(HWND_NOTOPMOST)) &&
                    (GetWindow(lowest, GW_HWNDNEXT) == win.hwnd || place(lowest))) {
                    win.yielded = true;
                    continue;
                }
            }
            const bool was_yielded = win.yielded;
            win.yielded = false;
            if (was_yielded || needs_topmost_raise_for(win)) raise_window_topmost(win);
        }
        if (has_yielded_window() || owns(foreground)) focus_return_until_ = 0;
        else if (was_working) focus_return_until_ = GetTickCount64() + 1800;
    }

    void raise_topmost() noexcept {
        if (!active_) return;
        for (auto& win : windows_) {
            win.yielded = false;
            raise_window_topmost(win);
        }
    }

    void ensure_monitor_geometry(HINSTANCE instance) {
        if (!active_) return;
        if (!windows_intact_for_current_monitors() || !covers_visible() ||
            (display_error() && GetTickCount64() - last_rebuild_ms_ >= 3000)) {
            on_display_change(instance);
        }
    }

    void on_display_change(HINSTANCE instance) {
        if (windows_.empty()) return;
        rebuild_failed_ = !rebuild_windows(instance);
    }

    void destroy() noexcept {
        destroy_windows();
        if (gdiplus_started_) {
            Gdiplus::GdiplusShutdown(gdiplus_token_);
            gdiplus_token_ = 0;
            gdiplus_started_ = false;
        }
    }

private:
    static constexpr UINT_PTR kRaiseTopmost = 2;
    static constexpr UINT_PTR kLiveAnimTimer = 3;

    struct WindowEntry {
        HWND hwnd = nullptr;
        RECT rect{};
        bool primary = false;
        bool yielded = false;
        bool is_live = false;
        bool tracking_leave = false;
        bool affinity_ok = true;
        bool render_failed = false;
        std::unique_ptr<LiveSceneSession> live;
    };

    [[nodiscard]] WindowEntry* find_window(HWND hwnd) noexcept {
        for (auto& win : windows_) {
            if (win.hwnd == hwnd) return &win;
        }
        return nullptr;
    }

    void save_rotation() const noexcept {
        if (rotation_path_.empty()) return;
        const auto snapshot = live_queue_.snapshot();
        FILE* file = nullptr;
        if (_wfopen_s(&file, rotation_temp_.c_str(), L"wb") == 0) {
            const bool written = std::fwrite(snapshot.data(), 1, snapshot.size(), file) == snapshot.size();
            if (std::fclose(file) == 0 && written) {
                (void)MoveFileExW(rotation_temp_.c_str(), rotation_path_.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
        }
    }

    void select_live_scene() {
        current_live_scene_ = configured_live_scene_ == boss_key::LiveSceneKind::auto_cycle
            ? live_queue_.peek()
            : configured_live_scene_;
        live_variant_ = live_queue_.variant(current_live_scene_);
    }

    void advance_live_scenes_while_hidden() noexcept {
        if (active_ || !is_live()) return;
        try {
            // Prewarming is speculative. Consume the entry only after a real activation.
            if (configured_live_scene_ == boss_key::LiveSceneKind::auto_cycle) (void)live_queue_.next();
            for (std::size_t i = 0; i < windows_.size(); ++i) {
                if (windows_[i].live) live_queue_.record(boss_key::companion_live_scene(current_live_scene_, i));
            }
            save_rotation();
            select_live_scene();
            for (std::size_t i = 0; i < windows_.size(); ++i) {
                if (windows_[i].live) {
                    const auto mon_scene = boss_key::companion_live_scene(current_live_scene_, i);
                    windows_[i].live->set_scene(mon_scene, live_variant_ + static_cast<int>(i), live_queue_.layout(mon_scene));
                }
            }
        } catch (...) {
            // Keep existing live sessions if updating fails.
        }
    }

    void raise_window_topmost(const WindowEntry& win) const noexcept {
        if (!win.hwnd || !IsWindow(win.hwnd)) return;
        RECT cur{};
        const bool same_rect = IsWindowVisible(win.hwnd) && GetWindowRect(win.hwnd, &cur) &&
            EqualRect(&cur, &win.rect);
        const UINT flags = SWP_NOACTIVATE |
            (same_rect ? (SWP_NOMOVE | SWP_NOSIZE) : SWP_SHOWWINDOW);
        SetWindowPos(win.hwnd, HWND_TOPMOST,
                     win.rect.left, win.rect.top,
                     win.rect.right - win.rect.left,
                     win.rect.bottom - win.rect.top,
                     flags);
        if (!win.primary && !same_rect) {
            cover_detail::mark_window_fullscreen(win.hwnd, true);
        }
    }

    [[nodiscard]] bool needs_topmost_raise_for(const WindowEntry& win) const noexcept {
        if (!win.hwnd || !IsWindow(win.hwnd) || !IsWindowVisible(win.hwnd)) return true;
        if (win.yielded) return false;
        if ((GetWindowLongPtrW(win.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0) return true;
        const DWORD self_pid = GetCurrentProcessId();
        for (HWND above = GetWindow(win.hwnd, GW_HWNDPREV); above; above = GetWindow(above, GW_HWNDPREV)) {
            if (!IsWindowVisible(above)) continue;
            // Ignore click-through transparent overlays (NVIDIA Overlay, Discord/Steam HUD, RTSS)
            // so BossKey does not fight them for HWND_TOPMOST on every watchdog tick.
            const LONG_PTR above_ex = GetWindowLongPtrW(above, GWL_EXSTYLE);
            if ((above_ex & (WS_EX_TRANSPARENT | WS_EX_LAYERED)) == (WS_EX_TRANSPARENT | WS_EX_LAYERED)) {
                continue;
            }
            DWORD pid = 0;
            (void)GetWindowThreadProcessId(above, &pid);
            if (pid == self_pid) continue;
            if (win.primary && cover_detail::is_shell_ui_window(above)) continue;
            RECT rc{};
            RECT overlap{};
            if (GetWindowRect(above, &rc) && IntersectRect(&overlap, &rc, &win.rect) &&
                (rc.right - rc.left) > 4 && (rc.bottom - rc.top) > 4) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool is_yielded_hwnd(HWND hwnd) const noexcept {
        for (const auto& win : windows_) {
            if (win.hwnd == hwnd) return win.yielded;
        }
        return false;
    }

    [[nodiscard]] bool windows_intact_for_current_monitors() const {
        if (windows_.empty()) return false;
        const auto monitors = cover_detail::enumerate_monitor_rects();
        if (monitors.size() != windows_.size()) return false;
        for (std::size_t i = 0; i < monitors.size(); ++i) {
            if (!windows_[i].hwnd || !IsWindow(windows_[i].hwnd)) return false;
            const RECT& a = monitors[i].rect;
            const RECT& b = windows_[i].rect;
            RECT actual{};
            if (!EqualRect(&a, &b) || monitors[i].primary != windows_[i].primary ||
                (active_ && (!GetWindowRect(windows_[i].hwnd, &actual) || !EqualRect(&actual, &b)))) {
                return false;
            }
        }
        return true;
    }

    struct ImageFile {
        std::filesystem::path path;
        std::filesystem::file_time_type modified;
        std::uintmax_t size;
        bool operator==(const ImageFile&) const = default;
    };

    static std::vector<ImageFile> image_files(const std::filesystem::path& base, std::size_t count) {
        std::vector<ImageFile> files;
        for (std::size_t i = 0; i < count; ++i) {
            const auto file = boss_key::monitor_cover_image(base, i);
            std::error_code ec;
            const auto modified = std::filesystem::last_write_time(file, ec);
            if (ec) return {};
            const auto size = std::filesystem::file_size(file, ec);
            if (ec) return {};
            files.push_back({file, modified, size});
        }
        return files;
    }

    bool rebuild_windows(HINSTANCE instance) {
        last_rebuild_ms_ = GetTickCount64();
        std::vector<WindowEntry> replacement;
        const auto previous_style = cover_style_;
        bool use_live = configured_image_.empty();
        if (!use_live && !build_image_windows(instance, replacement)) {
            select_live_scene();
            use_live = true;
        }
        if (use_live && !build_live_windows(instance, replacement)) return false;
        if (use_live) image_files_.clear();
        cover_style_ = use_live ? boss_key::CoverStyle::live : boss_key::CoverStyle::custom_image;
        const bool was_active = active_;
        std::vector<WindowEntry> old_windows;
        old_windows.swap(windows_);
        windows_.swap(replacement);
        // Show the newly built covers before destroying the old ones to avoid any exposure gap.
        if (was_active) {
            show_windows();
            if (!covers_visible()) {
                // Preserve the last usable covers if Windows rejected a replacement.
                windows_.swap(old_windows);
                cover_style_ = previous_style;
                image_files_.clear();
                internal_hide_ = true;
                destroy_set(old_windows);
                internal_hide_ = false;
                show_windows();
                return false;
            }
        }
        rebuild_failed_ = false;
        internal_hide_ = true;
        for (auto& win : old_windows) {
            if (win.live) win.live->destroy();
            if (win.hwnd) {
                KillTimer(win.hwnd, kRaiseTopmost);
                KillTimer(win.hwnd, kLiveAnimTimer);
                if (was_active && !win.primary) {
                    cover_detail::mark_window_fullscreen(win.hwnd, false);
                }
                DestroyWindow(win.hwnd);
            }
        }
        internal_hide_ = false;
        return true;
    }

    bool build_live_windows(HINSTANCE instance, std::vector<WindowEntry>& windows) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.hInstance = instance;
        wc.lpfnWndProc = &wnd_proc;
        wc.lpszClassName = L"StandaloneBossCover";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }

        const auto monitors = cover_detail::enumerate_monitor_rects();
        if (monitors.empty()) return false;

        for (std::size_t i = 0; i < monitors.size(); ++i) {
            const RECT& r = monitors[i].rect;
            const int w = r.right - r.left;
            const int h = r.bottom - r.top;
            HWND hwnd = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                wc.lpszClassName, L"Workspace", WS_POPUP,
                r.left, r.top, w, h,
                nullptr, nullptr, instance, this);
            if (!hwnd) {
                destroy_set(windows);
                return false;
            }
            auto session = std::make_unique<LiveSceneSession>();
            const auto mon_scene = boss_key::companion_live_scene(current_live_scene_, i);
            if (!session->initialize(hwnd, w, h, mon_scene, i, live_variant_ + static_cast<int>(i), live_queue_.layout(mon_scene))) {
                // Keep an opaque GDI surface even without Direct2D or DirectWrite.
                session.reset();
            }
            WindowEntry entry;
            entry.hwnd = hwnd;
            entry.affinity_ok = allow_capture_ || cover_detail::apply_affinity(hwnd, false);
            entry.render_failed = !session;
            entry.rect = r;
            entry.primary = monitors[i].primary;
            entry.is_live = true;
            entry.live = std::move(session);
            windows.push_back(std::move(entry));
        }
        return !windows.empty();
    }

    bool build_image_windows(HINSTANCE instance, std::vector<WindowEntry>& windows) {
        if (!ensure_gdiplus()) return false;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = instance;
        wc.lpfnWndProc = &wnd_proc;
        wc.lpszClassName = L"StandaloneBossCover";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }

        const auto monitors = cover_detail::enumerate_monitor_rects();
        auto files = image_files(configured_image_, monitors.size());
        if (files.empty()) return false;
        for (std::size_t i = 0; i < monitors.size(); ++i) {
            const auto& monitor = monitors[i];
            const RECT& rect = monitor.rect;
            const int w = rect.right - rect.left;
            const int h = rect.bottom - rect.top;
            const auto& image = files[i].path;
            auto bitmap = cover_detail::decode_cover_bitmap(w, h, image);
            if (!bitmap && image != configured_image_) {
                bitmap = cover_detail::decode_cover_bitmap(w, h, configured_image_);
            }
            if (!bitmap) {
                destroy_set(windows);
                return false;
            }

            HWND hwnd = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
                wc.lpszClassName, L"Workspace", WS_POPUP,
                rect.left, rect.top, w, h,
                nullptr, nullptr, instance, this);
            if (!hwnd) {
                destroy_set(windows);
                return false;
            }

            if (!cover_detail::present_cover_bitmap(hwnd, rect, bitmap.get())) {
                DestroyWindow(hwnd);
                destroy_set(windows);
                return false;
            }

            WindowEntry entry;
            entry.hwnd = hwnd;
            entry.affinity_ok = allow_capture_ || cover_detail::apply_affinity(hwnd, false);
            entry.rect = rect;
            entry.primary = monitor.primary;
            windows.push_back(std::move(entry));
        }
        image_files_ = std::move(files);
        return !windows.empty();
    }

    static void destroy_set(std::vector<WindowEntry>& windows) noexcept {
        for (auto& win : windows) {
            if (win.live) win.live->destroy();
            if (win.hwnd) DestroyWindow(win.hwnd);
        }
        windows.clear();
    }

    void show_windows() noexcept {
        active_ = true;
        raise_topmost();
        if (cover_style_ == boss_key::CoverStyle::live) {
            last_live_tick_ms_ = GetTickCount64();
            for (auto& win : windows_) {
                if (win.hwnd && win.is_live) {
                    InvalidateRect(win.hwnd, nullptr, FALSE);
                    UpdateWindow(win.hwnd);
                }
            }
            if (const HWND primary = primary_hwnd()) {
                live_timer_interval_ms_ = 0u;
                sync_live_timer_cadence();
            }
        }
    }

    void sync_live_timer_cadence() noexcept {
        if (!active_ || cover_style_ != boss_key::CoverStyle::live) return;
        const HWND primary = primary_hwnd();
        if (!primary) return;
        bool smooth = false;
        for (const auto& win : windows_) {
            if (win.hwnd && win.is_live && win.live && !win.yielded && IsWindowVisible(win.hwnd)) {
                if (win.live->needs_smooth_animation()) {
                    smooth = true;
                    break;
                }
            }
        }
        const UINT desired = smooth ? 33u : 100u;
        if (desired != live_timer_interval_ms_) {
            live_timer_interval_ms_ = desired;
            SetTimer(primary, kLiveAnimTimer, desired, nullptr);
        }
    }

    [[nodiscard]] bool covers_visible() const noexcept {
        return !windows_.empty() && std::ranges::all_of(windows_, [](const auto& win) {
            return win.hwnd && IsWindow(win.hwnd) && IsWindowVisible(win.hwnd) &&
                   (win.yielded || (GetWindowLongPtrW(win.hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
        });
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* self = reinterpret_cast<BossCoverOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_MOUSEACTIVATE && self && self->active_ && self->is_yielded_hwnd(hwnd)) {
            // Do not bury an active user-launched work app when clicking the decoy backdrop.
            return MA_NOACTIVATE;
        }
        if (msg == WM_CLOSE) {
            // Never let Alt+F4 or external WM_CLOSE dismiss an active decoy cover.
            return 0;
        }
        if (msg == WM_SYSCOMMAND) {
            const UINT cmd = static_cast<UINT>(wp & 0xFFF0u);
            if (cmd == SC_CLOSE || cmd == SC_MINIMIZE || cmd == SC_MAXIMIZE ||
                cmd == SC_MOVE || cmd == SC_SIZE) {
                return 0;
            }
        }
        if (msg == WM_WINDOWPOSCHANGING && self && self->active_ && !self->internal_hide_) {
            if (auto* pos = reinterpret_cast<WINDOWPOS*>(lp)) {
                pos->flags &= ~SWP_HIDEWINDOW;
            }
        }
        if (msg == WM_SHOWWINDOW && wp == FALSE && self && self->active_ && !self->internal_hide_) {
            SetTimer(hwnd, kRaiseTopmost, USER_TIMER_MINIMUM, nullptr);
            return 0;
        }
        if (msg == WM_TIMER && wp == kRaiseTopmost) {
            KillTimer(hwnd, kRaiseTopmost);
            if (self && self->active_) self->raise_topmost();
            return 0;
        }
        if (msg == WM_TIMER && wp == kLiveAnimTimer) {
            if (self && self->active_ && self->cover_style_ == boss_key::CoverStyle::live) {
                const ULONGLONG now = GetTickCount64();
                const ULONGLONG raw_gap = (self->last_live_tick_ms_ != 0 && now >= self->last_live_tick_ms_)
                    ? (now - self->last_live_tick_ms_)
                    : 50u;
                if (raw_gap > 170u && BossPerfLogger::instance().enabled() &&
                    BossPerfLogger::instance().ms_since_activation() < 30000.0) {
                    BossPerfLogger::instance().logf("UI_TIMER_GAP gap=%llums",
                                                    static_cast<unsigned long long>(raw_gap));
                }
                const float dt = (self->last_live_tick_ms_ != 0 && now >= self->last_live_tick_ms_)
                    ? std::clamp(static_cast<float>(raw_gap) / 1000.0f, 0.005f, 0.25f)
                    : 0.050f;
                self->last_live_tick_ms_ = now;
                for (auto& win : self->windows_) {
                    if (win.hwnd && win.is_live && win.live && !win.yielded && IsWindowVisible(win.hwnd)) {
                        if (win.live->tick(dt)) {
                            InvalidateRect(win.hwnd, nullptr, FALSE);
                        }
                    }
                }
                self->sync_live_timer_cadence();
            }
            return 0;
        }
        if (msg == WM_ERASEBKGND && self) {
            if (auto* win = self->find_window(hwnd); win && win->is_live) {
                return 1;
            }
        }
        if (msg == WM_PAINT && self) {
            if (auto* win = self->find_window(hwnd); win && win->is_live) {
                PAINTSTRUCT ps{};
                const HDC dc = BeginPaint(hwnd, &ps);
                const bool log_perf = BossPerfLogger::instance().enabled() &&
                    BossPerfLogger::instance().ms_since_activation() < 30000.0;
                const double tp0 = log_perf ? qpc_now_ms() : 0.0;
                win->render_failed = !win->live || !win->live->paint();
                if (win->render_failed && dc)
                    FillRect(dc, &ps.rcPaint, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
                if (log_perf) {
                    const double pdt = qpc_now_ms() - tp0;
                    if (pdt > 40.0) {
                        BossPerfLogger::instance().logf("PAINT_SLOW dt=%.1fms", pdt);
                    }
                }
                EndPaint(hwnd, &ps);
                return 0;
            }
        }
        if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT && self && self->active_) {
            if (auto* win = self->find_window(hwnd); win && win->is_live && win->live && !win->yielded) {
                LPCWSTR cursor_id = IDC_ARROW;
                switch (win->live->cursor_kind()) {
                case live_detail::CursorKind::hand:     cursor_id = IDC_HAND; break;
                case live_detail::CursorKind::ibeam:    cursor_id = IDC_IBEAM; break;
                case live_detail::CursorKind::size_ns:  cursor_id = IDC_SIZENS; break;
                case live_detail::CursorKind::size_all: cursor_id = IDC_SIZEALL; break;
                case live_detail::CursorKind::arrow:
                default:                                cursor_id = IDC_ARROW; break;
                }
                SetCursor(LoadCursorW(nullptr, cursor_id));
                return TRUE;
            }
        }
        if (msg == WM_MOUSEMOVE && self && self->active_) {
            if (auto* win = self->find_window(hwnd); win && win->is_live && win->live && !win->yielded) {
                if (!win->tracking_leave) {
                    TRACKMOUSEEVENT tme{};
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    if (TrackMouseEvent(&tme)) win->tracking_leave = true;
                }
                if (win->live->on_mouse_move(GET_X_LPARAM(lp), GET_Y_LPARAM(lp))) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
        }
        if (msg == WM_MOUSELEAVE && self) {
            if (auto* win = self->find_window(hwnd); win) {
                win->tracking_leave = false;
                if (win->is_live && win->live && win->live->on_mouse_leave()) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
        }
        if ((msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE) && self) {
            if (auto* win = self->find_window(hwnd); win && win->live) {
                win->live->end_drag();
                if (msg != WM_CAPTURECHANGED && GetCapture() == hwnd) ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        if (msg == WM_RBUTTONDOWN && self && self->active_) {
            if (auto* win = self->find_window(hwnd); win && win->live && !win->yielded) {
                SetFocus(hwnd);
                win->live->on_right_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                self->sync_live_timer_cadence();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (msg == WM_LBUTTONDOWN && self && self->active_) {
            if (auto* win = self->find_window(hwnd); win && win->is_live && win->live && !win->yielded) {
                if (GetForegroundWindow() != hwnd) {
                    (void)SetForegroundWindow(hwnd);
                }
                SetFocus(hwnd);
                win->live->set_mouse_pressed(true);
                win->live->on_left_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                if (win->live->dragging()) SetCapture(hwnd);
                self->sync_live_timer_cadence();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (msg == WM_LBUTTONDBLCLK && self && self->active_) {
            if (auto* win = self->find_window(hwnd); win && win->is_live && win->live && !win->yielded) {
                if (GetForegroundWindow() != hwnd) {
                    (void)SetForegroundWindow(hwnd);
                }
                SetFocus(hwnd);
                win->live->on_double_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                self->sync_live_timer_cadence();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (msg == WM_MOUSEWHEEL && self && self->active_) {
            if (auto* win = self->find_window(hwnd); win && win->is_live && win->live && !win->yielded) {
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(hwnd, &pt);
                const int notches = GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
                win->live->on_mouse_wheel(pt.x, pt.y, notches == 0 ? (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1) : notches);
                self->sync_live_timer_cadence();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (msg == WM_KEYDOWN && self && self->active_) {
            if (auto* win = self->find_window(hwnd); win && win->is_live && win->live && !win->yielded) {
                win->live->on_key_down(wp);
                self->sync_live_timer_cadence();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (msg == WM_CHAR && self && self->active_) {
            if (auto* win = self->find_window(hwnd); win && win->is_live && win->live && !win->yielded) {
                win->live->on_char(static_cast<wchar_t>(wp));
                self->sync_live_timer_cadence();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        // Our foreground WinEvent hook skips this process. Handle Alt+Tab and
        // automatic reactivation here, before the first key can be discarded.
        if (msg == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE && !HIWORD(wp) &&
            self && self->active_ && !self->internal_hide_) {
            if (auto* win = self->find_window(hwnd); win && win->live) {
                win->yielded = false;
                self->focus_return_until_ = 0;
                SetFocus(hwnd);
                return 0;
            }
        }
        if (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) {
            if (self && self->active_ && !self->internal_hide_ && hwnd != self->primary_hwnd() &&
                cover_detail::is_taskbar_window(reinterpret_cast<HWND>(lp))) {
                SetTimer(hwnd, kRaiseTopmost, USER_TIMER_MINIMUM, nullptr);
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    bool ensure_gdiplus() noexcept {
        if (gdiplus_started_) return true;
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&gdiplus_token_, &input, nullptr) != Gdiplus::Ok) {
            return false;
        }
        gdiplus_started_ = true;
        return true;
    }

    void destroy_windows() noexcept {
        internal_hide_ = true;
        for (auto& win : windows_) {
            if (win.live) win.live->destroy();
            if (win.hwnd) {
                KillTimer(win.hwnd, kRaiseTopmost);
                KillTimer(win.hwnd, kLiveAnimTimer);
                if (active_ && !win.primary) {
                    cover_detail::mark_window_fullscreen(win.hwnd, false);
                }
                DestroyWindow(win.hwnd);
            }
        }
        windows_.clear();
        active_ = false;
        focus_return_until_ = 0;
        internal_hide_ = false;
    }

    std::vector<WindowEntry> windows_;
    std::filesystem::path configured_image_;
    std::vector<ImageFile> image_files_;
    boss_key::CoverStyle cover_style_ = boss_key::CoverStyle::live;
    boss_key::LiveSceneKind configured_live_scene_ = boss_key::LiveSceneKind::auto_cycle;
    boss_key::LiveSceneKind current_live_scene_ = boss_key::LiveSceneKind::tmux_sre;
    std::filesystem::path rotation_path_, rotation_temp_;
    boss_key::LiveSceneQueue live_queue_;
    int live_variant_ = 0;
    ULONGLONG last_live_tick_ms_ = 0;
    UINT live_timer_interval_ms_ = 0u;
    bool active_ = false;
    bool internal_hide_ = false;
    bool rebuild_failed_ = false;
    ULONGLONG focus_return_until_ = 0;
    ULONGLONG last_rebuild_ms_ = 0;
    bool allow_capture_ = false;
    ULONG_PTR gdiplus_token_ = 0;
    bool gdiplus_started_ = false;
};

// Tiny 3x3 crimson-rose corner pixel indicating panic mode is active.
class BossStealthIndicator {
public:
    BossStealthIndicator() = default;
    ~BossStealthIndicator() { destroy(); }

    BossStealthIndicator(const BossStealthIndicator&) = delete;
    BossStealthIndicator& operator=(const BossStealthIndicator&) = delete;

    [[nodiscard]] bool visible() const noexcept { return visible_; }
    [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }

    void set_capture_allowed(bool allow_capture) noexcept {
        allow_capture_ = allow_capture;
        if (hwnd_) affinity_ok_ = cover_detail::apply_affinity(hwnd_, allow_capture);
    }

    [[nodiscard]] bool affinity_error() const noexcept {
        return visible_ && !affinity_ok_;
    }

    void show(HINSTANCE instance, bool allow_capture) {
        const bool affinity_changed = (allow_capture_ != allow_capture);
        allow_capture_ = allow_capture;
        RECT mon{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (primary && GetMonitorInfoW(primary, &mi)) {
            mon = mi.rcMonitor;
        }
        const int x = std::max<LONG>(mon.left, mon.right - 4);
        const int y = std::max<LONG>(mon.top, mon.bottom - 4);

        if (!hwnd_) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.hInstance = instance;
            wc.lpfnWndProc = DefWindowProcW;
            wc.lpszClassName = L"StandaloneBossIndicator";
            if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
                return;
            }
            hwnd_ = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED,
                wc.lpszClassName, L"", WS_POPUP, x, y, 3, 3,
                nullptr, nullptr, instance, nullptr);
            if (!hwnd_) return;
            affinity_ok_ = allow_capture_ || cover_detail::apply_affinity(hwnd_, false);
            // #E11D48 (225, 29, 72) in ARGB
            (void)cover_detail::present_solid_argb_rect(hwnd_, x, y, 3, 3, 0xFFE11D48u);
        } else if (affinity_changed) {
            affinity_ok_ = cover_detail::apply_affinity(hwnd_, allow_capture_);
        }

        SetWindowPos(hwnd_, HWND_TOPMOST, x, y, 3, 3, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        visible_ = true;
    }

    void raise_topmost() noexcept {
        if (!visible_ || !hwnd_) return;
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    void hide() noexcept {
        if (hwnd_) {
            ShowWindow(hwnd_, SW_HIDE);
        }
        visible_ = false;
    }

    void destroy() noexcept {
        if (hwnd_) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        visible_ = false;
    }

private:
    HWND hwnd_ = nullptr;
    bool visible_ = false;
    bool affinity_ok_ = true;
    bool allow_capture_ = false;
};

} // namespace bosskey::win

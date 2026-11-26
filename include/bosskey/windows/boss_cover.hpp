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
#include "bosskey/windows/d2d_canvas.hpp"
#include "bosskey/windows/ui_theme.hpp"
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace bosskey::win {

[[nodiscard]] inline std::filesystem::path resolve_bundled_boss_cover(const std::filesystem::path& exe_path) {
    if (exe_path.empty()) return {};
    const std::filesystem::path exe_dir = exe_path.parent_path();
    std::error_code ec;

    const std::filesystem::path local_candidates[] = {
        exe_dir / "boss_covers" / "boss_cover.png",
        exe_dir / "boss_covers" / "cover_01.png",
        exe_dir / "resources" / "boss_covers" / "boss_cover.png",
        exe_dir / "resources" / "boss_covers" / "cover_01.png",
        exe_dir / "images" / "boss_cover.png",
        exe_dir / "images" / "cover_01.png",
    };
    for (const auto& candidate : local_candidates) {
        if (std::filesystem::is_regular_file(candidate, ec)) {
            return candidate;
        }
    }

    return {};
}

[[nodiscard]] inline std::filesystem::path resolve_cover_image_for_monitor(
    const std::filesystem::path& configured_path,
    const std::filesystem::path& exe_path,
    int monitor_index,
    int minute)
{
    std::error_code ec;
    std::filesystem::path base_image;
    if (!configured_path.empty() && std::filesystem::is_regular_file(configured_path, ec)) {
        base_image = configured_path;
    } else {
        base_image = resolve_bundled_boss_cover(exe_path);
    }
    if (base_image.empty()) return {};

    for (const auto& candidate : bosskey::boss_key::build_cover_candidates(base_image, monitor_index, minute)) {
        if (std::filesystem::is_regular_file(candidate, ec)) {
            return candidate;
        }
    }
    return {};
}

namespace cover_detail {

struct MonitorWorkRect {
    RECT work{};
    bool primary = false;
};

inline BOOL CALLBACK enum_monitor_proc(HMONITOR monitor, HDC, LPRECT, LPARAM lp) {
    auto* list = reinterpret_cast<std::vector<MonitorWorkRect>*>(lp);
    if (!list) return FALSE;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(monitor, &mi)) {
        const int w = mi.rcWork.right - mi.rcWork.left;
        const int h = mi.rcWork.bottom - mi.rcWork.top;
        if (w > 0 && h > 0) {
            list->push_back(MonitorWorkRect{mi.rcWork, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0});
        }
    }
    return TRUE;
}

[[nodiscard]] inline std::vector<MonitorWorkRect> enumerate_work_areas() {
    std::vector<MonitorWorkRect> out;
    (void)EnumDisplayMonitors(nullptr, nullptr, enum_monitor_proc, reinterpret_cast<LPARAM>(&out));
    if (out.empty()) {
        RECT fallback{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        if (fallback.right > 0 && fallback.bottom > 0) {
            out.push_back(MonitorWorkRect{fallback, true});
        }
    }
    std::sort(out.begin(), out.end(), [](const MonitorWorkRect& a, const MonitorWorkRect& b) {
        if (a.primary != b.primary) return a.primary > b.primary;
        if (a.work.left != b.work.left) return a.work.left < b.work.left;
        return a.work.top < b.work.top;
    });
    return out;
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

inline bool present_image_to_layered_window(HWND hwnd, int x, int y, int w, int h,
                                            const std::filesystem::path& image_path) noexcept {
    if (!hwnd || w <= 0 || h <= 0 || image_path.empty()) return false;

    std::unique_ptr<Gdiplus::Bitmap> bitmap(Gdiplus::Bitmap::FromFile(image_path.c_str(), FALSE));
    if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok ||
        bitmap->GetWidth() == 0 || bitmap->GetHeight() == 0) {
        return false;
    }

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

    const HGDIOBJ prev = SelectObject(mem_dc, dib);
    {
        Gdiplus::Graphics gfx(mem_dc);
        gfx.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        gfx.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        gfx.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        gfx.Clear(Gdiplus::Color(255, 24, 24, 27));
        (void)gfx.DrawImage(bitmap.get(), Gdiplus::Rect(0, 0, w, h),
                            0, 0, static_cast<INT>(bitmap->GetWidth()),
                            static_cast<INT>(bitmap->GetHeight()),
                            Gdiplus::UnitPixel);
    }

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

inline bool present_fallback_workstation(HWND hwnd, int x, int y, int w, int h) noexcept {
    if (!hwnd || w <= 0 || h <= 0) return false;
    D2DLayeredCanvas canvas;
    if (!canvas.initialize(hwnd, w, h, static_cast<float>(w)) || !canvas.begin()) {
        return present_solid_argb_rect(hwnd, x, y, w, h, 0xFF17191Cu);
    }

    const float fw = static_cast<float>(w);
    const float fh = static_cast<float>(h);
    canvas.round_card(0.0f, 0.0f, fw, fh, 0.0f, theme::kBgBase, 1.0f, theme::kBgBase, 0.0f, 0.0f);
    // Subtle dark IDE/report workspace skeleton so fallback never looks blank or suspicious.
    const float sidebar_w = std::min(240.0f, fw * 0.16f);
    canvas.round_card(0.0f, 0.0f, sidebar_w, fh, 0.0f, theme::kBgWindow, 1.0f, theme::kBorderSubtle, 0.8f, 1.0f);
    canvas.round_card(sidebar_w, 0.0f, fw - sidebar_w, 36.0f, 0.0f, theme::kBgSurface, 1.0f, theme::kBorderSubtle, 0.8f, 1.0f);
    canvas.text_sized(L"analytics_reconciliation.sql — Production Workspace",
                      sidebar_w + 18.0f, 0.0f, fw - sidebar_w - 36.0f, 36.0f,
                      12.0f, theme::kTextSecondary, false, false, 0.9f);
    for (int row = 0; row < 12; ++row) {
        const float ry = 60.0f + static_cast<float>(row) * 28.0f;
        if (ry + 16.0f >= fh) break;
        const float rw = 110.0f + static_cast<float>((row * 37) % 90);
        canvas.round_card(16.0f, ry, std::min(rw, sidebar_w - 32.0f), 10.0f, 4.0f,
                          theme::kBgCard, 0.85f, theme::kBorderSubtle, 0.0f, 0.0f);
    }
    const float panel_x = sidebar_w + 24.0f;
    const float panel_w = std::max(100.0f, fw - panel_x - 24.0f);
    canvas.round_card(panel_x, 56.0f, panel_w, std::max(80.0f, fh - 80.0f), 8.0f,
                      theme::kBgWindow, 1.0f, theme::kBorderSubtle, 0.8f, 1.0f);
    return canvas.finish(x, y, 255);
}

} // namespace cover_detail

class BossCoverOverlay {
public:
    BossCoverOverlay() = default;
    ~BossCoverOverlay() { destroy(); }

    BossCoverOverlay(const BossCoverOverlay&) = delete;
    BossCoverOverlay& operator=(const BossCoverOverlay&) = delete;

    [[nodiscard]] bool is_active() const noexcept { return active_; }
    [[nodiscard]] std::size_t monitor_count() const noexcept { return windows_.size(); }

    [[nodiscard]] bool owns(HWND hwnd) const noexcept {
        if (!hwnd) return false;
        for (const auto& win : windows_) {
            if (win.hwnd == hwnd) return true;
        }
        return false;
    }

    void set_capture_allowed(bool allow_capture) noexcept {
        allow_capture_ = allow_capture;
        const DWORD affinity = allow_capture ? 0u : 0x11u;
        for (const auto& win : windows_) {
            if (win.hwnd) (void)SetWindowDisplayAffinity(win.hwnd, affinity);
        }
    }

    bool prepare(HINSTANCE instance,
                 const std::filesystem::path& configured_image,
                 const std::filesystem::path& exe_path,
                 bool allow_capture,
                 int minute,
                 bool load_images = true) {
        allow_capture_ = allow_capture;
        last_configured_ = configured_image;
        last_exe_path_ = exe_path;
        prepared_minute_ = minute;

        const auto monitors = cover_detail::enumerate_work_areas();
        if (monitors.empty()) return false;

        std::wstring layout_key = configured_image.wstring();
        struct Plan {
            RECT rect{};
            std::filesystem::path image;
        };
        std::vector<Plan> plans;
        plans.reserve(monitors.size());

        for (std::size_t i = 0; i < monitors.size(); ++i) {
            const auto& r = monitors[i].work;
            const auto img = load_images ? resolve_cover_image_for_monitor(
                configured_image, exe_path, static_cast<int>(i), minute) : std::filesystem::path{};
            layout_key += L"|";
            layout_key += std::to_wstring(i) + L":" +
                          std::to_wstring(r.left) + L"," + std::to_wstring(r.top) + L"," +
                          std::to_wstring(r.right - r.left) + L"x" + std::to_wstring(r.bottom - r.top) +
                          L":" + img.wstring();
            plans.push_back(Plan{r, img});
        }

        if (!windows_.empty() && layout_key_ == layout_key) {
            return true;
        }

        const bool was_active = active_;
        destroy_windows();

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = instance;
        wc.lpfnWndProc = &wnd_proc;
        wc.lpszClassName = L"StandaloneBossCover";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }

        for (const auto& plan : plans) {
            const int w = plan.rect.right - plan.rect.left;
            const int h = plan.rect.bottom - plan.rect.top;
            HWND hwnd = CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
                wc.lpszClassName, L"Workspace", WS_POPUP,
                plan.rect.left, plan.rect.top, w, h,
                nullptr, nullptr, instance, this);
            if (!hwnd) {
                destroy_windows();
                return false;
            }
            if (!allow_capture_) {
                (void)SetWindowDisplayAffinity(hwnd, 0x11);
            }

            bool rendered = false;
            if (!plan.image.empty() && ensure_gdiplus()) {
                rendered = cover_detail::present_image_to_layered_window(
                    hwnd, plan.rect.left, plan.rect.top, w, h, plan.image);
            }
            if (!rendered) {
                rendered = cover_detail::present_fallback_workstation(
                    hwnd, plan.rect.left, plan.rect.top, w, h);
            }
            if (!rendered) {
                DestroyWindow(hwnd);
                destroy_windows();
                return false;
            }

            windows_.push_back(WindowEntry{hwnd, plan.rect, plan.image});
        }

        layout_key_ = std::move(layout_key);
        if (was_active) {
            show_windows();
        }
        return !windows_.empty();
    }

    bool show(HINSTANCE instance,
              const std::filesystem::path& configured_image,
              const std::filesystem::path& exe_path,
              bool allow_capture,
              int minute) {
        if (active_) return true;
        const bool cold = windows_.empty();
        if (cold && !prepare(instance, configured_image, exe_path, allow_capture, minute, false)) {
            return false;
        }
        if (allow_capture_ != allow_capture) set_capture_allowed(allow_capture);
        show_windows();

        // Display the cached surface before resolving or decoding a new rotation image.
        if (cold || configured_image != last_configured_ || exe_path != last_exe_path_ ||
            bosskey::boss_key::rotation_slot(minute) != bosskey::boss_key::rotation_slot(prepared_minute_)) {
            last_configured_ = configured_image;
            last_exe_path_ = exe_path;
            prepared_minute_ = minute;
            if (!SetTimer(windows_.front().hwnd, kRefreshImages, USER_TIMER_MINIMUM, nullptr)) refresh_images();
        }
        return true;
    }

    void hide() noexcept {
        if (!active_) return;
        for (const auto& win : windows_) {
            if (win.hwnd) {
                KillTimer(win.hwnd, kRefreshImages);
                ShowWindow(win.hwnd, SW_HIDE);
            }
        }
        active_ = false;
    }

    void on_display_change(HINSTANCE instance) {
        if (windows_.empty()) return;
        layout_key_.clear();
        (void)prepare(instance, last_configured_, last_exe_path_, allow_capture_, prepared_minute_);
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
    static constexpr UINT_PTR kRefreshImages = 1;

    void refresh_images() {
        layout_key_.clear();
        for (std::size_t i = 0; i < windows_.size(); ++i) {
            auto& win = windows_[i];
            auto image = resolve_cover_image_for_monitor(
                last_configured_, last_exe_path_, static_cast<int>(i), prepared_minute_);
            if (image == win.image) continue;

            const auto [left, top, right, bottom] = win.rect;
            const int width = right - left;
            const int height = bottom - top;
            const bool updated = (!image.empty() && ensure_gdiplus() &&
                cover_detail::present_image_to_layered_window(win.hwnd, left, top, width, height, image)) ||
                cover_detail::present_fallback_workstation(win.hwnd, left, top, width, height);
            if (updated) win.image = std::move(image);
        }
    }

    void show_windows() noexcept {
        // Raise the cover now, while allowing newly activated windows above it.
        for (const auto& win : windows_) {
            SetWindowPos(win.hwnd, HWND_TOP,
                         win.rect.left, win.rect.top,
                         win.rect.right - win.rect.left,
                         win.rect.bottom - win.rect.top,
                         SWP_SHOWWINDOW | SWP_NOACTIVATE);
        }
        active_ = true;
    }

    struct WindowEntry {
        HWND hwnd = nullptr;
        RECT rect{};
        std::filesystem::path image;
    };

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        if (msg == WM_TIMER && wp == kRefreshImages) {
            KillTimer(hwnd, kRefreshImages);
            auto* self = reinterpret_cast<BossCoverOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (self) self->refresh_images();
            return 0;
        }
        if (msg == WM_MOUSEACTIVATE) {
            return MA_NOACTIVATE;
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
        for (const auto& win : windows_) {
            if (win.hwnd) DestroyWindow(win.hwnd);
        }
        windows_.clear();
        active_ = false;
        layout_key_.clear();
    }

    std::vector<WindowEntry> windows_;
    std::wstring layout_key_;
    std::filesystem::path last_configured_;
    std::filesystem::path last_exe_path_;
    int prepared_minute_ = 0;
    bool active_ = false;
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
        if (hwnd_) {
            (void)SetWindowDisplayAffinity(hwnd_, allow_capture ? 0u : 0x11u);
        }
    }

    void show(HINSTANCE instance, bool allow_capture) {
        allow_capture_ = allow_capture;
        RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (primary && GetMonitorInfoW(primary, &mi)) {
            work = mi.rcWork;
        }
        const int x = std::max<LONG>(work.left, work.right - 4);
        const int y = std::max<LONG>(work.top, work.bottom - 4);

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
            if (!allow_capture_) {
                (void)SetWindowDisplayAffinity(hwnd_, 0x11);
            }
            // #E11D48 (225, 29, 72) in ARGB
            (void)cover_detail::present_solid_argb_rect(hwnd_, x, y, 3, 3, 0xFFE11D48u);
        }

        SetWindowPos(hwnd_, HWND_TOPMOST, x, y, 3, 3, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        visible_ = true;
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
    bool allow_capture_ = false;
};

} // namespace bosskey::win

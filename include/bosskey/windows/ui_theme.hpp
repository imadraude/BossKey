#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <bit>
#include <cstdint>

namespace bosskey::win::theme {

// Boss Key palette used across all windows, popups, forms, and menus.
inline constexpr std::uint32_t kBgBase          = 0x141619;
inline constexpr std::uint32_t kBgWindow        = 0x17191C;
inline constexpr std::uint32_t kBgSurface       = 0x1B1E23;
inline constexpr std::uint32_t kBgCard          = 0x22262D;
inline constexpr std::uint32_t kBgCardHover     = 0x2B3039;
inline constexpr std::uint32_t kBgCardActive    = 0x322E26;
inline constexpr std::uint32_t kBgInput         = 0x1D2026;
inline constexpr std::uint32_t kBgInputFocus    = 0x242830;

inline constexpr std::uint32_t kBorderSubtle    = 0x32363F;
inline constexpr std::uint32_t kBorderDefault   = 0x3D424D;
inline constexpr std::uint32_t kBorderStrong    = 0x4E5461;
inline constexpr std::uint32_t kBorderFocus     = 0xE0B96C;

inline constexpr std::uint32_t kTextPrimary     = 0xF3EFE6;
inline constexpr std::uint32_t kTextSecondary   = 0xD8D0C0;
inline constexpr std::uint32_t kTextMuted       = 0x969CA6;
inline constexpr std::uint32_t kTextSubtle      = 0x737984;

inline constexpr std::uint32_t kAccentGold      = 0xE0B96C;
inline constexpr std::uint32_t kAccentGoldSoft  = 0x3A3224;
inline constexpr std::uint32_t kAccentMint      = 0x8BCDA5;
inline constexpr std::uint32_t kAccentMintSoft  = 0x21362B;
inline constexpr std::uint32_t kAccentBlue      = 0x8AB4F8;
inline constexpr std::uint32_t kAccentBlueSoft  = 0x233044;
inline constexpr std::uint32_t kAccentAmber     = 0xE6BD74;
inline constexpr std::uint32_t kAccentAmberSoft = 0x3A301F;
inline constexpr std::uint32_t kAccentCoral     = 0xEA9292;
inline constexpr std::uint32_t kAccentCoralSoft = 0x3C2325;

[[nodiscard]] constexpr D2D1_COLOR_F d2d_rgba(std::uint32_t rgb, float alpha = 1.0f) noexcept {
    return D2D1_COLOR_F{
        static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(rgb & 0xFFu) / 255.0f,
        alpha};
}

[[nodiscard]] constexpr COLORREF win32_rgb(std::uint32_t rgb) noexcept {
    return RGB(
        static_cast<BYTE>((rgb >> 16) & 0xFFu),
        static_cast<BYTE>((rgb >> 8) & 0xFFu),
        static_cast<BYTE>(rgb & 0xFFu));
}

namespace detail {

using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
using DwmEnableBlurBehindWindowFn = HRESULT(WINAPI*)(HWND, const DWM_BLURBEHIND*);

inline HMODULE dwm_module() noexcept {
    static const HMODULE mod = LoadLibraryW(L"dwmapi.dll");
    return mod;
}

} // namespace detail

// Applies unified Windows 10/11 dark mode, rounded corners and subtle border without
// enabling DWM blur-behind composition on HWNDs that host Direct2D or GDI child controls.
inline void apply_dark_frame(
    HWND hwnd,
    std::uint32_t border_rgb = kBorderDefault,
    bool round_small = false) noexcept
{
    if (!hwnd || !IsWindow(hwnd)) return;

    if (const HMODULE dwm = detail::dwm_module()) {
        static const auto set_attr = std::bit_cast<detail::DwmSetWindowAttributeFn>(
            GetProcAddress(dwm, "DwmSetWindowAttribute"));
        if (set_attr) {
            BOOL dark = TRUE;
            (void)set_attr(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
            (void)set_attr(hwnd, 19 /* legacy dark mode fallback */, &dark, sizeof(dark));

            DWORD corner = round_small ? 3u /* DWMWCP_ROUNDSMALL */ : 2u /* DWMWCP_ROUND */;
            (void)set_attr(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));

            COLORREF border = win32_rgb(border_rgb);
            (void)set_attr(hwnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
        }
    }
}

// Applies DWM blur clipped strictly to a rounded rectangle region.
// Results are cached so WM_MOUSEMOVE redraws incur zero DWM/GDI calls.
inline void set_layered_blur_region(HWND hwnd, bool enable, int left = 0, int top = 0,
                                    int right = 0, int bottom = 0, int corner_px = 40) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    struct BlurRegionState {
        HWND hwnd = nullptr;
        bool enable = false;
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        int corner_px = 0;
        bool operator==(const BlurRegionState&) const noexcept = default;
    };
    static thread_local BlurRegionState last_state{};
    const BlurRegionState next{
        hwnd,
        enable,
        enable ? left : 0,
        enable ? top : 0,
        enable ? right : 0,
        enable ? bottom : 0,
        enable ? corner_px : 0
    };
    if (last_state == next) return;
    last_state = next;

    if (const HMODULE dwm = detail::dwm_module()) {
        static const auto blur_fn = std::bit_cast<detail::DwmEnableBlurBehindWindowFn>(
            GetProcAddress(dwm, "DwmEnableBlurBehindWindow"));
        if (!blur_fn) return;
        DWM_BLURBEHIND bb{};
        bb.dwFlags = DWM_BB_ENABLE;
        bb.fEnable = enable ? TRUE : FALSE;
        HRGN rgn = nullptr;
        if (enable && right > left && bottom > top) {
            rgn = CreateRoundRectRgn(left, top, right, bottom, corner_px, corner_px);
            if (rgn) {
                bb.dwFlags |= DWM_BB_BLURREGION;
                bb.hRgnBlur = rgn;
            }
        }
        (void)blur_fn(hwnd, &bb);
        if (rgn) DeleteObject(rgn);
    }
}

} // namespace bosskey::win::theme

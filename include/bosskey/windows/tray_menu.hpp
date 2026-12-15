#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "bosskey/windows/d2d_canvas.hpp"
#include "bosskey/windows/ui_theme.hpp"
#include "bosskey/windows/win_utils.hpp"
#include <windows.h>
#include <windowsx.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace bosskey::ui::win {

struct TrayMenuItem {
    enum class Kind { action, check, radio, separator };

    Kind kind = Kind::action;
    int id = 0;
    std::wstring label;
    bool checked = false;
    bool enabled = true;
    bool destructive = false;

    [[nodiscard]] static TrayMenuItem action(int id, std::wstring label,
                                             bool enabled = true,
                                             bool destructive = false) {
        return TrayMenuItem{Kind::action, id, std::move(label), false, enabled, destructive};
    }

    [[nodiscard]] static TrayMenuItem check(int id, std::wstring label,
                                            bool checked, bool enabled = true) {
        return TrayMenuItem{Kind::check, id, std::move(label), checked, enabled, false};
    }

    [[nodiscard]] static TrayMenuItem radio(int id, std::wstring label,
                                            bool checked, bool enabled = true) {
        return TrayMenuItem{Kind::radio, id, std::move(label), checked, enabled, false};
    }

    [[nodiscard]] static TrayMenuItem separator() {
        return TrayMenuItem{Kind::separator, 0, {}, false, false, false};
    }
};

struct TrayMenuLayout {
    static constexpr float kPadX = 4.0f;
    static constexpr float kPadTop = 3.0f;
    static constexpr float kPadBottom = 6.0f;
    static constexpr float kCardPadY = 6.0f;
    static constexpr float kRowMarginX = 5.0f;
    static constexpr float kRowHeight = 30.0f;
    static constexpr float kSeparatorHeight = 9.0f;
    static constexpr float kCornerRadius = 10.0f;
    static constexpr float kRowRadius = 6.0f;
    static constexpr float kGutterWidth = 34.0f;
    static constexpr float kRightTextPad = 18.0f;
    static constexpr float kMinCardWidth = 292.0f;
    static constexpr float kMaxCardWidth = 420.0f;
    static constexpr float kFontSize = 12.5f;

    struct RowSlot {
        float top = 0.0f;
        float bottom = 0.0f;
        bool selectable = false;
    };

    float card_x = kPadX;
    float card_y = kPadTop;
    float card_w = kMinCardWidth;
    float card_h = 0.0f;
    float logical_w = kMinCardWidth + 2.0f * kPadX;
    float logical_h = 0.0f;
    std::vector<RowSlot> slots;

    [[nodiscard]] static TrayMenuLayout compute(const std::vector<TrayMenuItem>& items,
                                                float max_label_width = 0.0f) {
        TrayMenuLayout layout;
        layout.card_w = std::clamp(max_label_width + kGutterWidth + kRightTextPad,
                                   kMinCardWidth, kMaxCardWidth);
        layout.logical_w = layout.card_w + 2.0f * kPadX;
        layout.slots.reserve(items.size());

        float y = layout.card_y + kCardPadY;
        for (const auto& item : items) {
            const float h = (item.kind == TrayMenuItem::Kind::separator) ? kSeparatorHeight : kRowHeight;
            const bool selectable = (item.kind != TrayMenuItem::Kind::separator) && item.enabled;
            layout.slots.push_back(RowSlot{y, y + h, selectable});
            y += h;
        }
        layout.card_h = (y - layout.card_y) + kCardPadY;
        layout.logical_h = layout.card_h + kPadTop + kPadBottom;
        return layout;
    }

    [[nodiscard]] int hit_test(float lx, float ly) const noexcept {
        if (lx < card_x + kRowMarginX || lx > card_x + card_w - kRowMarginX) {
            return -1;
        }
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (ly >= slots[i].top && ly < slots[i].bottom) {
                return slots[i].selectable ? static_cast<int>(i) : -1;
            }
        }
        return -1;
    }

    [[nodiscard]] int first_selectable() const noexcept {
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (slots[i].selectable) return static_cast<int>(i);
        }
        return -1;
    }

    [[nodiscard]] int last_selectable() const noexcept {
        for (std::size_t i = slots.size(); i > 0; --i) {
            if (slots[i - 1].selectable) return static_cast<int>(i - 1);
        }
        return -1;
    }

    [[nodiscard]] int step_selection(int current, int delta) const noexcept {
        if (slots.empty() || delta == 0) return -1;
        if (current < 0 || current >= static_cast<int>(slots.size())) {
            return delta > 0 ? first_selectable() : last_selectable();
        }
        const int count = static_cast<int>(slots.size());
        const int dir = delta > 0 ? 1 : -1;
        for (int step = 1; step <= count; ++step) {
            const int idx = ((current + dir * step) % count + count) % count;
            if (slots[static_cast<std::size_t>(idx)].selectable) {
                return idx;
            }
        }
        return -1;
    }
};

[[nodiscard]] inline POINT tray_menu_placement(POINT cursor, const RECT& work_area,
                                               int px_w, int px_h,
                                               int pad_x = 4, int pad_top = 3,
                                               int pad_bottom = 6) noexcept {
    constexpr int kEdgeMargin = 4;
    const int min_x = work_area.left + kEdgeMargin;
    const int min_y = work_area.top + kEdgeMargin;
    const int max_x = std::max(min_x, static_cast<int>(work_area.right) - px_w - kEdgeMargin);
    const int max_y = std::max(min_y, static_cast<int>(work_area.bottom) - px_h - kEdgeMargin);

    int x = (cursor.x - pad_x + px_w <= work_area.right - kEdgeMargin)
        ? (cursor.x - pad_x)
        : (cursor.x - px_w + pad_x);
    int y = (cursor.y - pad_top + px_h <= work_area.bottom - kEdgeMargin)
        ? (cursor.y - pad_top)
        : (cursor.y - px_h + pad_bottom);

    x = std::clamp(x, min_x, max_x);
    y = std::clamp(y, min_y, max_y);
    return POINT{x, y};
}

inline void render_tray_menu(bosskey::win::D2DLayeredCanvas& canvas,
                             const std::vector<TrayMenuItem>& items,
                             const TrayMenuLayout& layout,
                             int selected_index,
                             int pressed_index) {
    namespace theme = bosskey::win::theme;

    canvas.glass_card(layout.card_x, layout.card_y, layout.card_w, layout.card_h,
                      TrayMenuLayout::kCornerRadius, theme::kBgSurface, 0.95f,
                      theme::kBorderDefault, 0.92f, 1.15f, 0.08f);

    const std::size_t count = std::min(items.size(), layout.slots.size());
    for (std::size_t i = 0; i < count; ++i) {
        const auto& item = items[i];
        const auto& slot = layout.slots[i];
        const float row_h = slot.bottom - slot.top;

        if (item.kind == TrayMenuItem::Kind::separator) {
            const float mid_y = std::floor((slot.top + slot.bottom) * 0.5f) + 0.5f;
            canvas.line(layout.card_x + 12.0f, mid_y, layout.card_x + layout.card_w - 12.0f, mid_y,
                        theme::kBorderSubtle, 0.70f, 1.0f);
            continue;
        }

        const bool hovered = (static_cast<int>(i) == selected_index) && item.enabled;
        const bool pressed = hovered && (static_cast<int>(i) == pressed_index);

        if (hovered) {
            const float rx = layout.card_x + TrayMenuLayout::kRowMarginX;
            const float rw = layout.card_w - 2.0f * TrayMenuLayout::kRowMarginX;
            const std::uint32_t pill_fill = item.destructive
                ? theme::kAccentCoralSoft
                : (pressed ? theme::kBgCardActive : theme::kBgCardHover);
            const std::uint32_t pill_border = item.destructive
                ? theme::kAccentCoral
                : (pressed ? theme::kAccentGold : theme::kBorderStrong);
            canvas.round_card(rx, slot.top + 1.0f, rw, row_h - 2.0f,
                              TrayMenuLayout::kRowRadius, pill_fill, 0.96f,
                              pill_border, 0.55f, 1.0f);
            const std::uint32_t pip_rgb = item.destructive ? theme::kAccentCoral : theme::kAccentGold;
            canvas.round_card(rx + 3.0f, slot.top + 7.0f, 2.5f, row_h - 14.0f,
                              1.25f, pip_rgb, 0.95f, pip_rgb, 0.0f, 0.0f);
        }

        const float cx = layout.card_x + 21.0f;
        const float cy = (slot.top + slot.bottom) * 0.5f;
        if (item.kind == TrayMenuItem::Kind::check) {
            if (item.checked) {
                const std::uint32_t chk_rgb = item.enabled ? theme::kAccentGold : theme::kTextSubtle;
                canvas.round_card(cx - 5.5f, cy - 5.5f, 11.0f, 11.0f, 3.0f,
                                  theme::kAccentGoldSoft, 0.95f, chk_rgb, 0.90f, 1.0f);
                canvas.icon(L"M5,12 L10,17 20,6", cx - 4.0f, cy - 4.0f, 8.0f, chk_rgb);
            } else {
                canvas.round_card(cx - 5.5f, cy - 5.5f, 11.0f, 11.0f, 3.0f,
                                  theme::kBgWindow, 0.45f, theme::kBorderStrong, 0.85f, 1.0f);
            }
        } else if (item.kind == TrayMenuItem::Kind::radio) {
            if (item.checked) {
                const std::uint32_t rad_rgb = item.enabled ? theme::kAccentGold : theme::kTextSubtle;
                canvas.circle(cx, cy, 4.8f, theme::kBgCard, rad_rgb, 0.95f, 1.25f);
                canvas.circle(cx, cy, 2.1f, rad_rgb, rad_rgb, 1.0f, 0.0f);
            } else {
                canvas.circle(cx, cy, 4.8f, theme::kBgWindow, theme::kBorderStrong, 0.45f, 1.0f);
            }
        }

        const std::uint32_t text_rgb = !item.enabled
            ? theme::kTextSubtle
            : (item.destructive && hovered ? theme::kAccentCoral
               : (item.checked || hovered ? theme::kTextPrimary : theme::kTextSecondary));
        canvas.text_sized(item.label,
                          layout.card_x + TrayMenuLayout::kGutterWidth, slot.top,
                          layout.card_w - TrayMenuLayout::kGutterWidth - TrayMenuLayout::kRightTextPad,
                          row_h, TrayMenuLayout::kFontSize, text_rgb, item.checked, false, 1.0f);
    }
}

class TrayMenu {
public:
    [[nodiscard]] static float measure_max_label_width(const std::vector<TrayMenuItem>& items) noexcept {
        Microsoft::WRL::ComPtr<IDWriteFactory> dwrite;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt;
        float max_w = 0.0f;
        if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                          reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()))) &&
            SUCCEEDED(dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                               DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                               TrayMenuLayout::kFontSize, L"uk-UA", fmt.GetAddressOf()))) {
            for (const auto& item : items) {
                if (item.kind == TrayMenuItem::Kind::separator || item.label.empty()) continue;
                Microsoft::WRL::ComPtr<IDWriteTextLayout> tl;
                if (SUCCEEDED(dwrite->CreateTextLayout(item.label.c_str(),
                                                       static_cast<UINT32>(item.label.size()),
                                                       fmt.Get(), 1000.0f, TrayMenuLayout::kRowHeight,
                                                       tl.GetAddressOf()))) {
                    DWRITE_TEXT_METRICS m{};
                    if (SUCCEEDED(tl->GetMetrics(&m))) {
                        max_w = std::max(max_w, m.widthIncludingTrailingWhitespace);
                    }
                }
            }
            return max_w;
        }
        for (const auto& item : items) {
            if (item.kind != TrayMenuItem::Kind::separator) {
                max_w = std::max(max_w, static_cast<float>(item.label.size()) * 7.5f);
            }
        }
        return max_w;
    }

    static void dismiss_active() noexcept {
        if (active_popup_ && IsWindow(active_popup_)) {
            PostMessageW(active_popup_, WM_CLOSE, 0, 0);
        }
    }

    [[nodiscard]] static int track(HINSTANCE instance, HWND owner, POINT cursor,
                                   const std::vector<TrayMenuItem>& items,
                                   bool allow_capture,
                                   HWND restore_focus = nullptr,
                                   const std::function<bool(int)>& should_restore = {}) {
        const float max_label_w = measure_max_label_width(items);
        const TrayMenuLayout layout = TrayMenuLayout::compute(items, max_label_w);

        const HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(monitor, &mi)) {
            mi.rcWork = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        }

        const UINT dpi = bosskey::win::query_monitor_dpi(monitor);
        const float scale = static_cast<float>(dpi) / 96.0f;

        const int px_w = std::max(64, static_cast<int>(std::ceil(layout.logical_w * scale)));
        const int px_h = std::max(32, static_cast<int>(std::ceil(layout.logical_h * scale)));
        const int pad_x = static_cast<int>(std::lround(TrayMenuLayout::kPadX * scale));
        const int pad_top = static_cast<int>(std::lround(TrayMenuLayout::kPadTop * scale));
        const int pad_bottom = static_cast<int>(std::lround(TrayMenuLayout::kPadBottom * scale));
        const POINT pos = tray_menu_placement(cursor, mi.rcWork, px_w, px_h, pad_x, pad_top, pad_bottom);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = instance;
        wc.lpfnWndProc = &window_proc;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"StandaloneTrayMenu";
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return 0;
        }

        State state{items, layout, scale, pos};
        const HWND popup = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            wc.lpszClassName, L"Меню BossKey", WS_POPUP,
            pos.x, pos.y, px_w, px_h,
            nullptr, nullptr, instance, &state);
        if (!popup) return 0;

        (void)SetWindowDisplayAffinity(popup, allow_capture ? 0u : 0x11u);
        if (!state.canvas.initialize(popup, px_w, px_h, layout.logical_w) || !state.render(true)) {
            DestroyWindow(popup);
            return 0;
        }

        const int blur_l = static_cast<int>(std::lround(layout.card_x * scale));
        const int blur_t = static_cast<int>(std::lround(layout.card_y * scale));
        const int blur_r = static_cast<int>(std::lround((layout.card_x + layout.card_w) * scale));
        const int blur_b = static_cast<int>(std::lround((layout.card_y + layout.card_h) * scale));
        const int blur_cr = static_cast<int>(std::lround(TrayMenuLayout::kCornerRadius * scale));
        bosskey::win::theme::set_layered_blur_region(popup, true, blur_l, blur_t, blur_r, blur_b,
                                                    std::max(8, blur_cr * 2));

        active_popup_ = popup;
        if (owner && IsWindow(owner) && IsWindowVisible(owner)) (void)SetForegroundWindow(owner);
        ShowWindow(popup, SW_SHOW);
        (void)SetForegroundWindow(popup);

        MSG msg{};
        while (!state.done) {
            const BOOL gm = GetMessageW(&msg, nullptr, 0, 0);
            if (gm <= 0) {
                if (gm == 0) {
                    PostQuitMessage(static_cast<int>(msg.wParam));
                }
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (active_popup_ == popup) {
            active_popup_ = nullptr;
        }

        const bool still_foreground = (GetForegroundWindow() == popup);
        if (still_foreground && restore_focus && IsWindow(restore_focus) && IsWindowVisible(restore_focus) &&
            (!should_restore || should_restore(state.result_id))) {
            (void)SetForegroundWindow(restore_focus);
        }

        bosskey::win::theme::set_layered_blur_region(popup, false);
        state.canvas.reset();
        DestroyWindow(popup);
        return state.result_id;
    }

private:
    inline static thread_local HWND active_popup_ = nullptr;

    struct State {
        State(const std::vector<TrayMenuItem>& items_ref,
              const TrayMenuLayout& layout_ref,
              float dpi_scale,
              POINT window_pos) noexcept
            : items(items_ref), layout(layout_ref), scale(dpi_scale), pos(window_pos) {}

        const std::vector<TrayMenuItem>& items;
        const TrayMenuLayout& layout;
        float scale = 1.0f;
        POINT pos{};
        bosskey::win::D2DLayeredCanvas canvas;
        HWND hwnd = nullptr;
        int selected = -1;
        int pressed = -1;
        int result_id = 0;
        bool tracking_leave = false;
        bool activated = false;
        bool done = false;

        bool render(bool present) {
            if (!canvas.begin()) return false;
            render_tray_menu(canvas, items, layout, selected, pressed);
            return canvas.finish(pos.x, pos.y, 255, present);
        }

        void set_selected(int idx) {
            if (selected == idx) return;
            selected = idx;
            (void)render(true);
        }
    };

    static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* self = static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return TRUE;
        }
        auto* self = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                self->done = true;
            } else {
                self->activated = true;
            }
            return 0;
        case WM_KILLFOCUS:
            self->done = true;
            return 0;
        case WM_MOUSEMOVE: {
            if (!self->tracking_leave) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                if (TrackMouseEvent(&tme)) self->tracking_leave = true;
            }
            const float lx = static_cast<float>(GET_X_LPARAM(lp)) / self->scale;
            const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / self->scale;
            self->set_selected(self->layout.hit_test(lx, ly));
            return 0;
        }
        case WM_MOUSELEAVE:
            self->tracking_leave = false;
            self->pressed = -1;
            self->set_selected(-1);
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN: {
            const float lx = static_cast<float>(GET_X_LPARAM(lp)) / self->scale;
            const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / self->scale;
            const int hit = self->layout.hit_test(lx, ly);
            self->pressed = hit;
            self->set_selected(hit);
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP: {
            const float lx = static_cast<float>(GET_X_LPARAM(lp)) / self->scale;
            const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / self->scale;
            const int hit = self->layout.hit_test(lx, ly);
            const int pressed = std::exchange(self->pressed, -1);
            if (hit >= 0 && pressed >= 0 && hit == pressed &&
                self->items[static_cast<std::size_t>(hit)].enabled) {
                self->result_id = self->items[static_cast<std::size_t>(hit)].id;
                self->done = true;
            } else {
                (void)self->render(true);
            }
            return 0;
        }
        case WM_KEYDOWN:
            switch (wp) {
            case VK_ESCAPE:
                self->result_id = 0;
                self->done = true;
                return 0;
            case VK_DOWN:
                self->set_selected(self->layout.step_selection(self->selected, 1));
                return 0;
            case VK_UP:
                self->set_selected(self->layout.step_selection(self->selected, -1));
                return 0;
            case VK_HOME:
                self->set_selected(self->layout.first_selectable());
                return 0;
            case VK_END:
                self->set_selected(self->layout.last_selectable());
                return 0;
            case VK_RETURN:
            case VK_SPACE:
                if (self->selected >= 0 &&
                    self->selected < static_cast<int>(self->items.size()) &&
                    self->items[static_cast<std::size_t>(self->selected)].enabled) {
                    self->result_id = self->items[static_cast<std::size_t>(self->selected)].id;
                    self->done = true;
                }
                return 0;
            default:
                return 0;
            }
        case WM_CLOSE:
        case WM_DESTROY:
            self->done = true;
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
    }
};

} // namespace bosskey::ui::win

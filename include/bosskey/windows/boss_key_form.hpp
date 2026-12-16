#pragma once
#ifndef _WIN32
#error "bosskey/windows/boss_key_form.hpp is Windows-only"
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "bosskey/boss_key.hpp"
#include "bosskey/windows/form_utils.hpp"
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bosskey::ui::win {

namespace boss_form_detail {

struct HitZone {
    int id = 0;
    D2D1_RECT_F rect{};
    bool enabled = true;
};

struct PickerCandidate {
    enum class Kind { running, preset, custom };
    Kind kind = Kind::preset;
    std::string process;
    std::string title;
    std::string selector;
    bool checked = false;
};

} // namespace boss_form_detail

// Direct2D + RichEdit settings and window-picker form for Boss Key.
class BossKeySettingsForm {
public:
    enum class Page { settings, picker };
    enum class PickerFilter { all, running, presets };

    static constexpr float kBaseW = 588.0f;
    static constexpr float kBaseH = 674.0f;

    // Keep the entire fixed layout and its hit targets inside the work area.
    [[nodiscard]] static UINT fitted_dpi(UINT dpi, int width, int height) noexcept {
        const auto fit = std::min(static_cast<float>(width - 24) / kBaseW,
                                  static_cast<float>(height - 24) / kBaseH);
        return std::min(dpi, static_cast<UINT>(std::max(1.0f, 96.0f * fit)));
    }

    BossKeySettingsForm() = default;
    ~BossKeySettingsForm();

    BossKeySettingsForm(const BossKeySettingsForm&) = delete;
    BossKeySettingsForm& operator=(const BossKeySettingsForm&) = delete;

    [[nodiscard]] bool is_visible() const noexcept {
        return hwnd_ != nullptr && IsWindowVisible(hwnd_) != FALSE;
    }

    [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }

    [[nodiscard]] bool owns(HWND hwnd) const noexcept {
        if (!hwnd || !hwnd_) return false;
        return hwnd == hwnd_ || hwnd == edit_apps_ || hwnd == edit_image_ || hwnd == edit_search_;
    }

    void set_capture_allowed(bool allow_capture) noexcept;
    [[nodiscard]] bool capture_error() const noexcept { return !affinity_ok_; }

    void set_callbacks(std::function<void(const bosskey::boss_key::BossKeyConfig&)> on_saved,
                       std::function<void()> on_force_restore) {
        on_saved_ = std::move(on_saved);
        on_force_restore_ = std::move(on_force_restore);
    }

    void show(HWND anchor,
              std::filesystem::path settings_path,
              std::filesystem::path exe_path,
              bool allow_capture);
    void hide(bool restore_focus = false);
    void destroy() noexcept;

private:
    enum ControlId : int {
        kIdClose = 1,
        kIdModeHybrid = 10,
        kIdModeApp = 11,
        kIdModeImage = 12,
        kIdModeOff = 13,
        kIdPickApps = 20,
        kIdBrowseImg = 21,
        kIdResetImg = 22,
        kIdCaptureScreen = 23,
        kIdStyleLive = 24,
        kIdStyleImage = 25,
        kIdLiveScenePrev = 26,
        kIdLiveSceneNext = 27,
        kIdLiveSceneAuto = 28,
        kIdChkMuteAudio = 30,
        kIdChkPauseMedia = 31,
        kIdChkIndicator = 32,
        kIdPauseOff = 33,
        kIdPauseEsc = 34,
        kIdPauseFreeze = 35,
        kIdSave = 40,
        kIdForceRestore = 41,
        kIdCancel = 42,
        kIdPickerClearSearch = 50,
        kIdPickerFilterAll = 51,
        kIdPickerFilterRunning = 52,
        kIdPickerFilterPresets = 53,
        kIdPickerRefresh = 54,
        kIdPickerApply = 55,
        kIdPickerBack = 56,
        kIdPickerRowBase = 1000,
        kIdEditApps = 2001,
        kIdEditImage = 2002,
        kIdEditSearch = 2003,
    };

    static constexpr const wchar_t* kWindowClass = L"StandaloneBossKeySettings";
    static constexpr int kPickerVisibleRows = 12;
    static constexpr UINT_PTR kCaptureTimerId = 101;

    void reload_from_ini();
    void ensure_window();
    HWND create_rich_edit(int ctrl_id);
    void apply_edit_font(HWND edit);
    static void set_edit_text(HWND edit, const std::wstring& text);
    [[nodiscard]] static std::wstring get_edit_text(HWND edit);
    void position_window(HWND anchor);
    void fit_window(HMONITOR mon, UINT monitor_dpi, const RECT* suggested_rect);
    void layout_edits();
    void sync_controls_to_page();
    void open_picker_page();
    void refresh_picker_candidates();
    [[nodiscard]] bool is_selector_selected(std::string_view selector) const;
    void rebuild_filtered_candidates();
    void toggle_picker_row(int visible_row);
    void apply_picker_selection();
    void capture_current_screen();
    void save_and_close();
    void handle_click(int id);
    void ensure_d2d();
    [[nodiscard]] ID2D1SolidColorBrush* get_brush(std::uint32_t rgb, float alpha = 1.0f) noexcept;
    void request_redraw() noexcept;
    void paint();
    int hit_test_dip(float lx, float ly) const noexcept;
    static LRESULT CALLBACK edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    HMODULE rich_edit_module_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND previous_foreground_ = nullptr;
    DWORD previous_foreground_pid_ = 0;
    HWND edit_apps_ = nullptr;
    HWND edit_image_ = nullptr;
    HWND edit_search_ = nullptr;
    UINT dpi_ = 96;
    float dip_w_ = kBaseW;
    float dip_h_ = kBaseH;
    int phys_w_ = 588;
    int phys_h_ = 674;
    bool allow_capture_ = false;
    bool affinity_ok_ = true;
    Page page_ = Page::settings;
    PickerFilter picker_filter_ = PickerFilter::all;
    int hovered_id_ = 0;
    int pressed_id_ = 0;
    int picker_scroll_ = 0;

    std::filesystem::path settings_path_;
    std::filesystem::path exe_path_;
    std::wstring capture_status_;
    bool capture_status_error_ = false;
    bosskey::boss_key::BossKeyConfig draft_;
    std::vector<std::string> selected_selectors_;
    std::vector<boss_form_detail::PickerCandidate> all_candidates_;
    std::vector<std::size_t> filtered_indices_;
    std::vector<boss_form_detail::HitZone> zones_;

    std::function<void(const bosskey::boss_key::BossKeyConfig&)> on_saved_;
    std::function<void()> on_force_restore_;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2d_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> target_;
    std::unordered_map<std::uint32_t, Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>> brushes_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_sub_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_section_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_hint_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt_btn_;
};

} // namespace bosskey::ui::win

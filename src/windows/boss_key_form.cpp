#include "bosskey/windows/boss_key_form.hpp"

#include "bosskey/ini_document.hpp"
#include "bosskey/windows/boss_audio.hpp"
#include "bosskey/windows/boss_cover.hpp"
#include "bosskey/windows/boss_windows.hpp"
#include "bosskey/windows/ui_theme.hpp"
#include <windowsx.h>
#include <richedit.h>
#include <shobjidl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace bosskey::ui::win {

namespace boss_form_detail {

inline constexpr CLSID kClsidFileOpenDialog = {
    0xDC1C5A9C, 0xE88A, 0x4DDE, {0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7}
};
inline constexpr IID kIidIFileOpenDialog = {
    0xD57C7288, 0xD4AD, 0x4768, {0xBE, 0x02, 0x9D, 0x96, 0x95, 0x32, 0xD9, 0x60}
};

[[nodiscard]] bool rect_contains(const D2D1_RECT_F& r, float x, float y) noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

[[nodiscard]] std::wstring pick_image_file_dialog(HWND owner, const std::filesystem::path& initial_dir) {
    bosskey::win::detail::ScopedComInit com;
    if (!com.ok()) return {};

    Microsoft::WRL::ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(kClsidFileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                kIidIFileOpenDialog, reinterpret_cast<void**>(dlg.GetAddressOf()))) ||
        !dlg) {
        return {};
    }

    DWORD options = 0;
    if (SUCCEEDED(dlg->GetOptions(&options))) {
        (void)dlg->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }
    const COMDLG_FILTERSPEC filters[] = {
        {L"Зображення (*.png;*.jpg;*.jpeg;*.bmp)", L"*.png;*.jpg;*.jpeg;*.bmp"},
        {L"Усі файли (*.*)", L"*.*"}
    };
    (void)dlg->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
    (void)dlg->SetTitle(L"Виберіть зображення для робочої сцени");

    if (!initial_dir.empty()) {
        std::error_code ec;
        if (std::filesystem::is_directory(initial_dir, ec)) {
            Microsoft::WRL::ComPtr<IShellItem> folder;
            if (SUCCEEDED(SHCreateItemFromParsingName(initial_dir.c_str(), nullptr,
                                                     IID_PPV_ARGS(folder.GetAddressOf()))) &&
                folder) {
                (void)dlg->SetFolder(folder.Get());
            }
        }
    }

    if (FAILED(dlg->Show(owner))) {
        return {};
    }

    Microsoft::WRL::ComPtr<IShellItem> item;
    if (FAILED(dlg->GetResult(item.GetAddressOf())) || !item) {
        return {};
    }
    PWSTR psz_path = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &psz_path)) || !psz_path) {
        return {};
    }
    std::wstring selected(psz_path);
    CoTaskMemFree(psz_path);
    return selected;
}

} // namespace boss_form_detail

BossKeySettingsForm::~BossKeySettingsForm() {
    destroy();
}

void BossKeySettingsForm::set_capture_allowed(bool allow_capture) noexcept {
    allow_capture_ = allow_capture;
    if (hwnd_) {
        (void)SetWindowDisplayAffinity(hwnd_, allow_capture ? 0u : 0x11u);
    }
}

void BossKeySettingsForm::show(HWND anchor,
                               std::filesystem::path settings_path,
                               std::filesystem::path exe_path,
                               bool allow_capture) {
    settings_path_ = std::move(settings_path);
    exe_path_ = std::move(exe_path);
    allow_capture_ = allow_capture;
    previous_foreground_ = anchor;
    previous_foreground_pid_ = 0;
    if (anchor && IsWindow(anchor)) {
        (void)GetWindowThreadProcessId(anchor, &previous_foreground_pid_);
    }

    ensure_window();
    if (!hwnd_) return;

    set_capture_allowed(allow_capture_);
    reload_from_ini();
    capture_status_.clear();
    capture_status_error_ = false;
    page_ = Page::settings;
    hovered_id_ = 0;
    pressed_id_ = 0;

    position_window(anchor);
    sync_controls_to_page();
    ShowWindow(hwnd_, SW_SHOW);
    (void)form_utils::activate_window_foreground(hwnd_, anchor);
    request_redraw();
}

void BossKeySettingsForm::hide(bool restore_focus) {
    if (!hwnd_) return;
    KillTimer(hwnd_, kCaptureTimerId);
    const bool had_focus = owns(GetForegroundWindow());
    if (GetCapture() == hwnd_) {
        ReleaseCapture();
    }
    pressed_id_ = 0;
    ShowWindow(hwnd_, SW_HIDE);
    if (restore_focus && had_focus && previous_foreground_ && IsWindow(previous_foreground_)) {
        DWORD pid = 0;
        if (GetWindowThreadProcessId(previous_foreground_, &pid) != 0 &&
            (previous_foreground_pid_ == 0 || pid == previous_foreground_pid_)) {
            form_utils::restore_window_foreground(previous_foreground_);
        }
    }
}

void BossKeySettingsForm::destroy() noexcept {
    if (hwnd_) {
        KillTimer(hwnd_, kCaptureTimerId);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    edit_apps_ = nullptr;
    edit_image_ = nullptr;
    edit_search_ = nullptr;
    brushes_.clear();
    target_.Reset();
    fmt_title_.Reset();
    fmt_sub_.Reset();
    fmt_section_.Reset();
    fmt_label_.Reset();
    fmt_hint_.Reset();
    fmt_btn_.Reset();
    dwrite_.Reset();
    d2d_.Reset();
    if (rich_edit_module_) {
        FreeLibrary(rich_edit_module_);
        rich_edit_module_ = nullptr;
    }
}

void BossKeySettingsForm::reload_from_ini() {
    bosskey::IniDocument ini;
    (void)ini.load(settings_path_);
    draft_.load_from_ini(ini);
    set_edit_text(edit_apps_, form_utils::to_wide(draft_.cover_app));
    set_edit_text(edit_image_, form_utils::to_wide(draft_.cover_image_path));
}

void BossKeySettingsForm::ensure_window() {
    if (hwnd_) return;
    if (!rich_edit_module_) {
        rich_edit_module_ = LoadLibraryW(L"Msftedit.dll");
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    if (!GetClassInfoExW(GetModuleHandleW(nullptr), kWindowClass, &wc)) {
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &BossKeySettingsForm::wnd_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kWindowClass;
        RegisterClassExW(&wc);
    }

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_APPWINDOW,
        kWindowClass,
        L"Налаштування BossKey",
        WS_POPUP | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 588, 674,
        nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) return;

    bosskey::win::theme::apply_dark_frame(hwnd_, bosskey::win::theme::kBorderDefault);
    dpi_ = form_utils::query_monitor_dpi(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), hwnd_);
    edit_apps_ = create_rich_edit(kIdEditApps);
    edit_image_ = create_rich_edit(kIdEditImage);
    edit_search_ = create_rich_edit(kIdEditSearch);
    ensure_d2d();
}

HWND BossKeySettingsForm::create_rich_edit(int ctrl_id) {
    HWND h = CreateWindowExW(
        0, MSFTEDIT_CLASS, L"",
        WS_CHILD | ES_AUTOHSCROLL | ES_LEFT,
        0, 0, 100, 24,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ctrl_id)),
        GetModuleHandleW(nullptr), nullptr);
    if (h) {
        SendMessageW(h, EM_SETTEXTMODE, TM_PLAINTEXT, 0);
        SendMessageW(h, EM_SETTYPOGRAPHYOPTIONS, TO_ADVANCEDTYPOGRAPHY, TO_ADVANCEDTYPOGRAPHY);
        apply_edit_font(h);
        SendMessageW(h, EM_SETEVENTMASK, 0, ENM_CHANGE);
        SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(4, 4));
        SetPropW(h, L"BossKeySelf", reinterpret_cast<HANDLE>(this));
        SetPropW(h, L"BossKeyOrigProc",
                 reinterpret_cast<HANDLE>(SetWindowLongPtrW(h, GWLP_WNDPROC,
                     reinterpret_cast<LONG_PTR>(&BossKeySettingsForm::edit_subclass_proc))));
    }
    return h;
}

void BossKeySettingsForm::apply_edit_font(HWND edit) {
    if (!edit) return;
    SendMessageW(edit, EM_SETBKGNDCOLOR, 0, bosskey::win::theme::win32_rgb(bosskey::win::theme::kBgInput));
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR | CFM_BACKCOLOR | CFM_FACE | CFM_SIZE;
    cf.crTextColor = bosskey::win::theme::win32_rgb(bosskey::win::theme::kTextPrimary);
    cf.crBackColor = bosskey::win::theme::win32_rgb(bosskey::win::theme::kBgInput);
    cf.yHeight = 190;
    wcscpy_s(cf.szFaceName, L"Segoe UI");
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&cf));
}

void BossKeySettingsForm::set_edit_text(HWND edit, const std::wstring& text) {
    if (!edit) return;
    SetWindowTextW(edit, text.c_str());
}

std::wstring BossKeySettingsForm::get_edit_text(HWND edit) {
    if (!edit) return {};
    const int len = GetWindowTextLengthW(edit);
    if (len <= 0) return {};
    std::wstring out(static_cast<std::size_t>(len) + 1, L'\0');
    const int actual = GetWindowTextW(edit, out.data(), len + 1);
    if (actual <= 0) return {};
    out.resize(static_cast<std::size_t>(actual));
    return out;
}

void BossKeySettingsForm::position_window(HWND anchor) {
    HMONITOR mon = (anchor && IsWindow(anchor))
        ? MonitorFromWindow(anchor, MONITOR_DEFAULTTONEAREST)
        : MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
    dpi_ = form_utils::query_monitor_dpi(mon, hwnd_);
    const float scale = static_cast<float>(dpi_) / 96.0f;

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT work{0, 0, 1920, 1040};
    if (GetMonitorInfoW(mon, &mi)) work = mi.rcWork;

    const int work_w = std::max<int>(520, work.right - work.left);
    const int work_h = std::max<int>(500, work.bottom - work.top);
    const int px_w = std::min(static_cast<int>(std::lround(kBaseW * scale)), work_w - 24);
    const int px_h = std::min(static_cast<int>(std::lround(kBaseH * scale)), work_h - 24);

    dip_w_ = static_cast<float>(px_w) / scale;
    dip_h_ = static_cast<float>(px_h) / scale;
    phys_w_ = px_w;
    phys_h_ = px_h;

    const int x = work.left + (work_w - px_w) / 2;
    const int y = work.top + (work_h - px_h) / 2;
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, px_w, px_h, SWP_NOACTIVATE);
    if (target_) {
        (void)target_->Resize(D2D1::SizeU(static_cast<UINT32>(px_w), static_cast<UINT32>(px_h)));
        target_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
    }
    layout_edits();
}

void BossKeySettingsForm::on_dpi_changed(UINT new_dpi, const RECT* suggested_rect) {
    if (!hwnd_ || new_dpi == 0) return;
    dpi_ = new_dpi;
    const float scale = static_cast<float>(dpi_) / 96.0f;

    const int px_w = std::max(320, static_cast<int>(std::lround(kBaseW * scale)));
    const int px_h = std::max(300, static_cast<int>(std::lround(kBaseH * scale)));
    dip_w_ = static_cast<float>(px_w) / scale;
    dip_h_ = static_cast<float>(px_h) / scale;
    phys_w_ = px_w;
    phys_h_ = px_h;

    int x = 0;
    int y = 0;
    if (suggested_rect) {
        x = suggested_rect->left;
        y = suggested_rect->top;
    } else {
        RECT cur{};
        GetWindowRect(hwnd_, &cur);
        x = cur.left;
        y = cur.top;
    }

    SetWindowPos(hwnd_, nullptr, x, y, px_w, px_h, SWP_NOZORDER | SWP_NOACTIVATE);
    if (target_) {
        (void)target_->Resize(D2D1::SizeU(static_cast<UINT32>(px_w), static_cast<UINT32>(px_h)));
        target_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
    }
    layout_edits();
    apply_edit_font(edit_apps_);
    apply_edit_font(edit_image_);
    apply_edit_font(edit_search_);
    request_redraw();
}

void BossKeySettingsForm::layout_edits() {
    const float scale = static_cast<float>(dpi_) / 96.0f;
    auto place = [&](HWND h, float lx, float ly, float lw, float lh, bool show) {
        if (!h) return;
        MoveWindow(h,
                   static_cast<int>(std::lround(lx * scale)),
                   static_cast<int>(std::lround(ly * scale)),
                   static_cast<int>(std::lround(lw * scale)),
                   static_cast<int>(std::lround(lh * scale)),
                   TRUE);
        ShowWindow(h, show ? SW_SHOW : SW_HIDE);
    };
    const float margin = 22.0f;
    const float content_w = dip_w_ - margin * 2.0f;
    const bool is_settings = (page_ == Page::settings);
    const bool show_img_edit = is_settings && (draft_.cover_style == bosskey::boss_key::CoverStyle::custom_image);
    place(edit_apps_, margin + 8.0f, 223.0f, content_w - 138.0f, 20.0f, is_settings);
    place(edit_image_, margin + 8.0f, 351.0f, content_w - 294.0f, 20.0f, show_img_edit);
    place(edit_search_, margin + 8.0f, 77.0f, content_w - 52.0f, 20.0f, !is_settings);
}

void BossKeySettingsForm::sync_controls_to_page() {
    layout_edits();
    if (page_ == Page::settings && edit_apps_) {
        SetFocus(edit_apps_);
    } else if (page_ == Page::picker && edit_search_) {
        SetFocus(edit_search_);
    }
}

void BossKeySettingsForm::open_picker_page() {
    draft_.cover_app = form_utils::to_utf8(get_edit_text(edit_apps_));
    selected_selectors_.clear();
    for (const auto& item : bosskey::boss_key::parse_cover_apps(draft_.cover_app)) {
        if (const auto proc = bosskey::boss_key::extract_process_name(item); !proc.empty()) {
            const std::string normalized = "ahk_exe " + proc;
            selected_selectors_[bosskey::boss_key::ascii_lower(normalized)] = normalized;
            selected_selectors_[bosskey::boss_key::ascii_lower(proc)] = normalized;
        } else {
            selected_selectors_[bosskey::boss_key::ascii_lower(item)] = item;
        }
    }
    picker_filter_ = PickerFilter::all;
    picker_scroll_ = 0;
    set_edit_text(edit_search_, L"");
    refresh_picker_candidates();
    page_ = Page::picker;
    hovered_id_ = 0;
    pressed_id_ = 0;
    sync_controls_to_page();
    request_redraw();
}

void BossKeySettingsForm::refresh_picker_candidates() {
    all_candidates_.clear();
    std::unordered_map<std::string, bool> seen_proc;

    for (const auto& running : bosskey::win::enumerate_cover_candidates()) {
        const std::string proc_l = bosskey::boss_key::ascii_lower(running.process);
        seen_proc[proc_l] = true;
        const bool checked = is_selector_selected(running.selector, running.process);
        all_candidates_.push_back(boss_form_detail::PickerCandidate{
            boss_form_detail::PickerCandidate::Kind::running,
            running.process,
            running.title,
            running.selector,
            checked
        });
    }

    for (const auto& preset : bosskey::boss_key::boss_window_presets()) {
        const std::string proc_l = bosskey::boss_key::ascii_lower(preset.process);
        if (seen_proc.contains(proc_l)) continue;
        const std::string sel(preset.selector);
        const std::string proc(preset.process);
        all_candidates_.push_back(boss_form_detail::PickerCandidate{
            boss_form_detail::PickerCandidate::Kind::preset,
            proc,
            std::string(preset.title),
            sel,
            is_selector_selected(sel, proc)
        });
    }

    for (const auto& [norm, orig] : selected_selectors_) {
        bool matched = false;
        for (const auto& c : all_candidates_) {
            if (bosskey::boss_key::ascii_lower(c.selector) == norm ||
                bosskey::boss_key::ascii_lower(c.process) == norm) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            all_candidates_.push_back(boss_form_detail::PickerCandidate{
                boss_form_detail::PickerCandidate::Kind::custom,
                orig,
                "(Збережений селектор)",
                orig,
                true
            });
        }
    }
    rebuild_filtered_candidates();
}

bool BossKeySettingsForm::is_selector_selected(std::string_view selector, std::string_view process) const {
    return selected_selectors_.contains(bosskey::boss_key::ascii_lower(selector)) ||
           selected_selectors_.contains(bosskey::boss_key::ascii_lower(process));
}

void BossKeySettingsForm::rebuild_filtered_candidates() {
    filtered_indices_.clear();
    const std::wstring query_w = get_edit_text(edit_search_);

    for (std::size_t i = 0; i < all_candidates_.size(); ++i) {
        const auto& c = all_candidates_[i];
        if (picker_filter_ == PickerFilter::running &&
            c.kind != boss_form_detail::PickerCandidate::Kind::running) {
            continue;
        }
        if (picker_filter_ == PickerFilter::presets &&
            c.kind != boss_form_detail::PickerCandidate::Kind::preset) {
            continue;
        }
        if (!query_w.empty()) {
            const bool hit = bosskey::win::icontains_unicode(form_utils::to_wide(c.process), query_w) ||
                             bosskey::win::icontains_unicode(form_utils::to_wide(c.title), query_w) ||
                             bosskey::win::icontains_unicode(form_utils::to_wide(c.selector), query_w);
            if (!hit) continue;
        }
        filtered_indices_.push_back(i);
    }
    const int max_scroll = std::max(0, static_cast<int>(filtered_indices_.size()) - kPickerVisibleRows);
    picker_scroll_ = std::clamp(picker_scroll_, 0, max_scroll);
}

void BossKeySettingsForm::toggle_picker_row(int visible_row) {
    const int idx_pos = picker_scroll_ + visible_row;
    if (idx_pos < 0 || idx_pos >= static_cast<int>(filtered_indices_.size())) return;
    auto& item = all_candidates_[filtered_indices_[static_cast<std::size_t>(idx_pos)]];
    const bool new_checked = !item.checked;
    const auto item_kind = item.kind;
    item.checked = new_checked;
    const std::string norm_sel = bosskey::boss_key::ascii_lower(item.selector);
    const std::string norm_proc = bosskey::boss_key::ascii_lower(item.process);
    if (item_kind != boss_form_detail::PickerCandidate::Kind::custom) {
        for (auto& cand : all_candidates_) {
            if (cand.kind != boss_form_detail::PickerCandidate::Kind::custom &&
                bosskey::boss_key::ascii_lower(cand.selector) == norm_sel) {
                cand.checked = new_checked;
            }
        }
    }
    if (new_checked) {
        selected_selectors_[norm_sel] = item.selector;
    } else {
        selected_selectors_.erase(norm_sel);
        selected_selectors_.erase(norm_proc);
    }
    request_redraw();
}

void BossKeySettingsForm::apply_picker_selection() {
    std::vector<std::string> ordered;
    for (const auto& c : all_candidates_) {
        if (c.checked) {
            ordered.push_back(c.selector);
        }
    }
    for (const auto& [norm, orig] : selected_selectors_) {
        (void)norm;
        ordered.push_back(orig);
    }
    draft_.cover_app = bosskey::boss_key::format_cover_apps(ordered);
    set_edit_text(edit_apps_, form_utils::to_wide(draft_.cover_app));
    page_ = Page::settings;
    sync_controls_to_page();
    request_redraw();
}

void BossKeySettingsForm::capture_current_screen() {
    const std::filesystem::path capture_dir = !settings_path_.empty()
        ? (settings_path_.parent_path() / L"boss_user_covers")
        : (exe_path_.parent_path() / L"boss_user_covers");
    const auto res = bosskey::win::capture_workspace_scene(capture_dir);
    if (res) {
        draft_.cover_image_path = form_utils::to_utf8(res->primary_path.wstring());
        set_edit_text(edit_image_, res->primary_path.wstring());
        capture_status_ = L"Знімок збережено. Моніторів: " + std::to_wstring(res->monitor_count) +
                          L". Файл: " + res->primary_path.filename().wstring();
        capture_status_error_ = false;
    } else {
        capture_status_ = L"Не вдалося зберегти знімок екрана.";
        capture_status_error_ = true;
    }
    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        (void)form_utils::activate_window_foreground(hwnd_, previous_foreground_);
        request_redraw();
    }
}

void BossKeySettingsForm::save_and_close() {
    draft_.cover_app = form_utils::to_utf8(get_edit_text(edit_apps_));
    draft_.cover_image_path = form_utils::to_utf8(get_edit_text(edit_image_));
    if (bosskey::boss_key::trim_ascii(draft_.cover_image_path).empty()) {
        draft_.cover_style = bosskey::boss_key::CoverStyle::live;
    }
    if (bosskey::boss_key::trim_ascii(draft_.cover_app).empty()) {
        draft_.cover_app = std::string(bosskey::boss_key::kDefaultCoverApps);
    }
    if (!settings_path_.empty() &&
        !bosskey::update_ini_file_preserving(settings_path_, draft_.to_ini_updates())) {
        MessageBoxW(hwnd_,
                    L"Не вдалося зберегти boss_key.ini.\n"
                    L"Перевірте, чи можна записувати файли в папку BossKey.",
                    L"BossKey", MB_OK | MB_ICONWARNING);
        return;
    }
    if (on_saved_) {
        on_saved_(draft_);
    }
    hide(true);
}

void BossKeySettingsForm::handle_click(int id) {
    if (id == kIdClose || id == kIdCancel) {
        hide(true);
        return;
    }
    if (id == kIdModeHybrid) { draft_.cover_mode = bosskey::boss_key::CoverMode::hybrid; request_redraw(); return; }
    if (id == kIdModeApp) { draft_.cover_mode = bosskey::boss_key::CoverMode::app_only; request_redraw(); return; }
    if (id == kIdModeImage) { draft_.cover_mode = bosskey::boss_key::CoverMode::image_only; request_redraw(); return; }
    if (id == kIdModeOff) { draft_.cover_mode = bosskey::boss_key::CoverMode::disabled; request_redraw(); return; }
    if (id == kIdStyleLive) {
        draft_.cover_style = bosskey::boss_key::CoverStyle::live;
        layout_edits();
        request_redraw();
        return;
    }
    if (id == kIdStyleImage) {
        draft_.cover_style = bosskey::boss_key::CoverStyle::custom_image;
        layout_edits();
        request_redraw();
        return;
    }
    if (id == kIdLiveScenePrev) {
        const int total = bosskey::boss_key::kLiveSceneCount + 1;
        const int cur = static_cast<int>(draft_.live_scene);
        draft_.live_scene = bosskey::boss_key::parse_live_scene((cur + total - 1) % total);
        request_redraw();
        return;
    }
    if (id == kIdLiveSceneNext) {
        const int total = bosskey::boss_key::kLiveSceneCount + 1;
        const int cur = static_cast<int>(draft_.live_scene);
        draft_.live_scene = bosskey::boss_key::parse_live_scene((cur + 1) % total);
        request_redraw();
        return;
    }
    if (id == kIdLiveSceneAuto) {
        draft_.live_scene = bosskey::boss_key::LiveSceneKind::auto_cycle;
        request_redraw();
        return;
    }
    if (id == kIdChkMuteAudio) { draft_.mute_audio = !draft_.mute_audio; request_redraw(); return; }
    if (id == kIdChkPauseMedia) { draft_.pause_media = !draft_.pause_media; request_redraw(); return; }
    if (id == kIdChkIndicator) { draft_.show_indicator = !draft_.show_indicator; request_redraw(); return; }
    if (id == kIdPauseOff) { draft_.game_pause_mode = bosskey::boss_key::GamePauseMode::disabled; request_redraw(); return; }
    if (id == kIdPauseEsc) { draft_.game_pause_mode = bosskey::boss_key::GamePauseMode::send_escape; request_redraw(); return; }
    if (id == kIdPauseFreeze) { draft_.game_pause_mode = bosskey::boss_key::GamePauseMode::freeze_process; request_redraw(); return; }
    if (id == kIdPickApps) { open_picker_page(); return; }
    if (id == kIdCaptureScreen) {
        if (hwnd_) {
            ShowWindow(hwnd_, SW_HIDE);
            SetTimer(hwnd_, kCaptureTimerId, 350, nullptr);
        }
        return;
    }
    if (id == kIdBrowseImg) {
        const std::filesystem::path current_image(get_edit_text(edit_image_));
        const std::wstring chosen = boss_form_detail::pick_image_file_dialog(hwnd_, current_image.parent_path());
        if (!chosen.empty()) {
            draft_.cover_image_path = form_utils::to_utf8(chosen);
            set_edit_text(edit_image_, chosen);
            capture_status_.clear();
            capture_status_error_ = false;
            request_redraw();
        }
        return;
    }
    if (id == kIdResetImg) {
        draft_.cover_image_path.clear();
        set_edit_text(edit_image_, L"");
        capture_status_.clear();
        capture_status_error_ = false;
        request_redraw();
        return;
    }
    if (id == kIdSave) { save_and_close(); return; }
    if (id == kIdForceRestore) {
        hide(false);
        if (on_force_restore_) on_force_restore_();
        return;
    }
    if (id == kIdPickerClearSearch) {
        set_edit_text(edit_search_, L"");
        rebuild_filtered_candidates();
        request_redraw();
        return;
    }
    if (id == kIdPickerFilterAll) { picker_filter_ = PickerFilter::all; picker_scroll_ = 0; rebuild_filtered_candidates(); request_redraw(); return; }
    if (id == kIdPickerFilterRunning) { picker_filter_ = PickerFilter::running; picker_scroll_ = 0; rebuild_filtered_candidates(); request_redraw(); return; }
    if (id == kIdPickerFilterPresets) { picker_filter_ = PickerFilter::presets; picker_scroll_ = 0; rebuild_filtered_candidates(); request_redraw(); return; }
    if (id == kIdPickerRefresh) { refresh_picker_candidates(); request_redraw(); return; }
    if (id == kIdPickerApply) { apply_picker_selection(); return; }
    if (id == kIdPickerBack) {
        page_ = Page::settings;
        sync_controls_to_page();
        request_redraw();
        return;
    }
    if (id >= kIdPickerRowBase && id < kIdPickerRowBase + kPickerVisibleRows) {
        toggle_picker_row(id - kIdPickerRowBase);
    }
}

int BossKeySettingsForm::hit_test_dip(float lx, float ly) const noexcept {
    for (auto it = zones_.rbegin(); it != zones_.rend(); ++it) {
        if (it->enabled && boss_form_detail::rect_contains(it->rect, lx, ly)) {
            return it->id;
        }
    }
    return 0;
}

LRESULT CALLBACK BossKeySettingsForm::edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<BossKeySettingsForm*>(GetPropW(hwnd, L"BossKeySelf"));
    const auto orig = reinterpret_cast<WNDPROC>(GetPropW(hwnd, L"BossKeyOrigProc"));
    if (msg == WM_NCDESTROY) {
        RemovePropW(hwnd, L"BossKeySelf");
        RemovePropW(hwnd, L"BossKeyOrigProc");
        return orig ? CallWindowProcW(orig, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (msg == WM_KEYDOWN && self) {
        if (wp == VK_ESCAPE) {
            if (self->page_ == Page::picker) {
                self->page_ = Page::settings;
                self->sync_controls_to_page();
                self->request_redraw();
            } else {
                self->hide(true);
            }
            return 0;
        }
        if (wp == VK_RETURN) {
            if (self->page_ == Page::settings) {
                self->save_and_close();
            } else {
                self->apply_picker_selection();
            }
            return 0;
        }
    }
    return orig ? CallWindowProcW(orig, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK BossKeySettingsForm::wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
        auto* self = static_cast<BossKeySettingsForm*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return TRUE;
    }
    auto* self = reinterpret_cast<BossKeySettingsForm*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE && LOWORD(wp) == kIdEditSearch && self->page_ == Page::picker) {
            self->rebuild_filtered_candidates();
            self->request_redraw();
        } else if (HIWORD(wp) == EN_CHANGE && LOWORD(wp) == kIdEditImage && self->page_ == Page::settings) {
            self->request_redraw();
        }
        return 0;
    case WM_NCHITTEST: {
        const LRESULT ht = DefWindowProcW(hwnd, msg, wp, lp);
        if (ht == HTCLIENT) {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            const float scale = static_cast<float>(self->dpi_) / 96.0f;
            const float lx = static_cast<float>(pt.x) / scale;
            const float ly = static_cast<float>(pt.y) / scale;
            if (ly < 58.0f && self->hit_test_dip(lx, ly) == 0) {
                return HTCAPTION;
            }
        }
        return ht;
    }
    case WM_MOUSEMOVE: {
        const float scale = static_cast<float>(self->dpi_) / 96.0f;
        const int hit = self->hit_test_dip(static_cast<float>(GET_X_LPARAM(lp)) / scale,
                                           static_cast<float>(GET_Y_LPARAM(lp)) / scale);
        if (hit != self->hovered_id_) {
            self->hovered_id_ = hit;
            self->request_redraw();
        }
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (self->hovered_id_ != 0) {
            self->hovered_id_ = 0;
            self->request_redraw();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        const float scale = static_cast<float>(self->dpi_) / 96.0f;
        self->pressed_id_ = self->hit_test_dip(static_cast<float>(GET_X_LPARAM(lp)) / scale,
                                               static_cast<float>(GET_Y_LPARAM(lp)) / scale);
        if (self->pressed_id_ != 0) {
            SetCapture(hwnd);
        }
        self->request_redraw();
        return 0;
    }
    case WM_LBUTTONUP: {
        const int pressed = self->pressed_id_;
        self->pressed_id_ = 0;
        if (GetCapture() == hwnd) ReleaseCapture();
        const float scale = static_cast<float>(self->dpi_) / 96.0f;
        const int hit = self->hit_test_dip(static_cast<float>(GET_X_LPARAM(lp)) / scale,
                                           static_cast<float>(GET_Y_LPARAM(lp)) / scale);
        self->request_redraw();
        if (pressed != 0 && hit == pressed) {
            self->handle_click(pressed);
        }
        return 0;
    }
    case WM_ACTIVATE: {
        constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
        if (LOWORD(wp) == WA_INACTIVE) {
            if (!self->owns(reinterpret_cast<HWND>(lp))) {
                SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, flags);
            }
        } else {
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, flags);
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        if (msg == WM_CANCELMODE && GetCapture() == hwnd) {
            ReleaseCapture();
        }
        if (self->pressed_id_ != 0) {
            self->pressed_id_ = 0;
            self->request_redraw();
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (self->page_ == Page::picker) {
            const int delta = GET_WHEEL_DELTA_WPARAM(wp);
            const int step = delta > 0 ? -1 : 1;
            const int max_scroll = std::max(0, static_cast<int>(self->filtered_indices_.size()) - kPickerVisibleRows);
            const int next = std::clamp(self->picker_scroll_ + step, 0, max_scroll);
            if (next != self->picker_scroll_) {
                self->picker_scroll_ = next;
                self->request_redraw();
            }
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            if (self->page_ == Page::picker) {
                self->page_ = Page::settings;
                self->sync_controls_to_page();
                self->request_redraw();
            } else {
                self->hide(true);
            }
            return 0;
        }
        if (wp == VK_RETURN) {
            if (self->page_ == Page::settings) {
                self->save_and_close();
            } else {
                self->apply_picker_selection();
            }
            return 0;
        }
        break;
    case WM_DPICHANGED:
        self->on_dpi_changed(HIWORD(wp), reinterpret_cast<const RECT*>(lp));
        return 0;
    case WM_CLOSE:
        self->hide(true);
        return 0;
    case WM_TIMER:
        if (wp == kCaptureTimerId) {
            KillTimer(hwnd, kCaptureTimerId);
            self->capture_current_screen();
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        self->paint();
        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace bosskey::ui::win

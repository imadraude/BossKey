#include "bosskey/windows/boss_key_form.hpp"

#include "bosskey/windows/live_sysadmin_scene.hpp"
#include "bosskey/windows/ui_theme.hpp"
#include <algorithm>
#include <utility>

namespace bosskey::ui::win {

void BossKeySettingsForm::ensure_d2d() {
    if (!d2d_) {
        (void)D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf());
    }
    if (!dwrite_) {
        (void)DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                  reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf()));
    }
    if (dwrite_ && !fmt_title_) {
        auto mk = [&](DWRITE_FONT_WEIGHT w, float sz,
                      DWRITE_TEXT_ALIGNMENT align,
                      Microsoft::WRL::ComPtr<IDWriteTextFormat>& out,
                      bool wrap = false) {
            if (SUCCEEDED(dwrite_->CreateTextFormat(L"Segoe UI", nullptr, w,
                    DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sz, L"uk-UA",
                    out.GetAddressOf()))) {
                out->SetTextAlignment(align);
                out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                out->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
                if (!wrap) {
                    Microsoft::WRL::ComPtr<IDWriteInlineObject> ell;
                    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(out.Get(), ell.GetAddressOf()))) {
                        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                        out->SetTrimming(&trim, ell.Get());
                    }
                }
            }
        };
        mk(DWRITE_FONT_WEIGHT_SEMI_BOLD, 16.0f, DWRITE_TEXT_ALIGNMENT_LEADING, fmt_title_);
        mk(DWRITE_FONT_WEIGHT_NORMAL, 11.0f, DWRITE_TEXT_ALIGNMENT_LEADING, fmt_sub_);
        mk(DWRITE_FONT_WEIGHT_SEMI_BOLD, 10.5f, DWRITE_TEXT_ALIGNMENT_LEADING, fmt_section_);
        mk(DWRITE_FONT_WEIGHT_NORMAL, 12.0f, DWRITE_TEXT_ALIGNMENT_LEADING, fmt_label_);
        mk(DWRITE_FONT_WEIGHT_NORMAL, 10.5f, DWRITE_TEXT_ALIGNMENT_LEADING, fmt_hint_);
        mk(DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.0f, DWRITE_TEXT_ALIGNMENT_CENTER, fmt_btn_);
    }
    if (d2d_ && hwnd_ && !target_) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        const UINT w = static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left));
        const UINT h = static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top));
        const auto sw_props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            static_cast<float>(dpi_), static_cast<float>(dpi_));
        const auto hwnd_props = D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(w, h));
        if (FAILED(d2d_->CreateHwndRenderTarget(sw_props, hwnd_props, target_.GetAddressOf()))) {
            const auto fallback_props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                static_cast<float>(dpi_), static_cast<float>(dpi_));
            (void)d2d_->CreateHwndRenderTarget(fallback_props, hwnd_props, target_.GetAddressOf());
        }
        if (target_) {
            target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        }
    }
}

void BossKeySettingsForm::request_redraw() noexcept {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

ID2D1SolidColorBrush* BossKeySettingsForm::get_brush(std::uint32_t rgb, float alpha) noexcept {
    if (!target_) return nullptr;
    const std::uint32_t key =
        (static_cast<std::uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f) << 24) |
        (rgb & 0xFFFFFFu);
    if (const auto it = brushes_.find(key); it != brushes_.end()) {
        return it->second.Get();
    }
    if (brushes_.size() > 256) {
        brushes_.clear();
    }
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;
    if (FAILED(target_->CreateSolidColorBrush(bosskey::win::theme::d2d_rgba(rgb, alpha), b.GetAddressOf()))) {
        return nullptr;
    }
    auto* raw = b.Get();
    brushes_.emplace(key, std::move(b));
    return raw;
}

void BossKeySettingsForm::paint() {
    ensure_d2d();
    if (!target_) return;

    namespace theme = bosskey::win::theme;
    zones_.clear();

    auto draw_card = [&](float x, float y, float w, float h, float r,
                         std::uint32_t fill, std::uint32_t border, float stroke_w = 1.0f) {
        const D2D1_ROUNDED_RECT rr{D2D1::RectF(x, y, x + w, y + h), r, r};
        if (auto* fb = get_brush(fill)) target_->FillRoundedRectangle(rr, fb);
        if (stroke_w > 0.0f) {
            if (auto* sb = get_brush(border)) target_->DrawRoundedRectangle(rr, sb, stroke_w);
        }
    };
    auto draw_text = [&](std::wstring_view s, IDWriteTextFormat* fmt, float x, float y,
                         float w, float h, std::uint32_t rgb) {
        if (!fmt || s.empty()) return;
        if (auto* tb = get_brush(rgb)) {
            target_->DrawTextW(s.data(), static_cast<UINT32>(s.size()), fmt,
                               D2D1::RectF(x, y, x + w, y + h), tb);
        }
    };
    auto draw_btn = [&](int id, float x, float y, float w, float h, std::wstring_view label,
                        std::uint32_t fill, std::uint32_t border, std::uint32_t text_rgb) {
        const bool hov = (hovered_id_ == id);
        const bool prs = (pressed_id_ == id);
        const std::uint32_t f = prs ? theme::kBgCardActive : (hov ? theme::kBgCardHover : fill);
        const std::uint32_t b = hov ? theme::kBorderStrong : border;
        draw_card(x, y, w, h, 7.0f, f, b, 1.0f);
        draw_text(label, fmt_btn_.Get(), x + 4.0f, y, w - 8.0f, h, text_rgb);
        zones_.push_back(boss_form_detail::HitZone{id, D2D1::RectF(x, y, x + w, y + h), true});
    };

    target_->BeginDraw();
    target_->Clear(theme::d2d_rgba(theme::kBgWindow));

    const float m = 22.0f;
    const float cw = dip_w_ - m * 2.0f;

    // Header
    draw_card(0.0f, 0.0f, dip_w_, 58.0f, 0.0f, theme::kBgSurface, theme::kBorderSubtle, 1.0f);
    draw_text(page_ == Page::settings ? L"Налаштування BossKey" : L"Робочі програми",
              fmt_title_.Get(), m, 10.0f, cw - 40.0f, 22.0f, theme::kTextPrimary);
    draw_text(page_ == Page::settings
                  ? L"Ліві Ctrl + Alt або праві Ctrl + Alt"
                  : L"Позначте програми, чиї вікна можна показати замість прихованих.",
              fmt_sub_.Get(), m, 33.0f, cw - 40.0f, 16.0f, theme::kTextMuted);
    draw_btn(kIdClose, dip_w_ - 44.0f, 15.0f, 28.0f, 28.0f, L"✕",
             theme::kBgCard, theme::kBorderSubtle, theme::kTextSecondary);

    if (page_ == Page::settings) {
        draw_text(L"Що показувати", fmt_section_.Get(), m, 70.0f, cw, 16.0f, theme::kAccentGold);
        struct ModeOpt {
            int id;
            bosskey::boss_key::CoverMode mode;
            const wchar_t* title;
            const wchar_t* desc;
        };
        const ModeOpt opts[] = {
            {kIdModeHybrid, bosskey::boss_key::CoverMode::hybrid, L"Вікно або сцена", L"Сцена, якщо вікно недоступне"},
            {kIdModeApp, bosskey::boss_key::CoverMode::app_only, L"Лише робоче вікно", L"Відкрите вікно зі списку"},
            {kIdModeImage, bosskey::boss_key::CoverMode::image_only, L"Лише сцена", L"На весь екран на кожному моніторі"},
            {kIdModeOff, bosskey::boss_key::CoverMode::disabled, L"Без прикриття", L"Ховає вікна активної програми"},
        };
        const float card_w = (cw - 10.0f) * 0.5f;
        for (int i = 0; i < 4; ++i) {
            const float col = static_cast<float>(i % 2);
            const float row = static_cast<float>(i / 2);
            const float rx = m + col * (card_w + 10.0f);
            const float ry = 90.0f + row * 50.0f;
            const bool sel = (draft_.cover_mode == opts[i].mode);
            const bool hov = (hovered_id_ == opts[i].id);
            draw_card(rx, ry, card_w, 44.0f, 8.0f,
                      sel ? theme::kAccentGoldSoft : (hov ? theme::kBgCardHover : theme::kBgCard),
                      sel ? theme::kAccentGold : (hov ? theme::kBorderStrong : theme::kBorderDefault),
                      sel ? 1.3f : 1.0f);
            const D2D1_ELLIPSE outer{D2D1::Point2F(rx + 18.0f, ry + 22.0f), 6.0f, 6.0f};
            if (auto* sb = get_brush(sel ? theme::kAccentGold : theme::kBorderStrong)) {
                target_->DrawEllipse(outer, sb, 1.3f);
            }
            if (sel) {
                if (auto* fb = get_brush(theme::kAccentGold)) {
                    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rx + 18.0f, ry + 22.0f), 3.0f, 3.0f), fb);
                }
            }
            draw_text(opts[i].title, fmt_label_.Get(), rx + 32.0f, ry + 6.0f, card_w - 40.0f, 16.0f,
                      sel ? theme::kTextPrimary : theme::kTextSecondary);
            draw_text(opts[i].desc, fmt_hint_.Get(), rx + 32.0f, ry + 23.0f, card_w - 40.0f, 15.0f,
                      theme::kTextMuted);
            zones_.push_back(boss_form_detail::HitZone{opts[i].id, D2D1::RectF(rx, ry, rx + card_w, ry + 44.0f), true});
        }

        // Cover Apps
        draw_text(L"Робочі програми в порядку пріоритету", fmt_section_.Get(), m, 198.0f, cw, 16.0f, theme::kAccentGold);
        draw_card(m, 218.0f, cw - 122.0f, 30.0f, 6.0f, theme::kBgInput, theme::kBorderDefault, 1.0f);
        draw_btn(kIdPickApps, m + cw - 114.0f, 218.0f, 114.0f, 30.0f, L"Обрати вікна…",
                 theme::kAccentBlueSoft, theme::kAccentBlue, theme::kTextPrimary);

        // Cover Style & Scene / Image
        draw_text(L"Робоча сцена", fmt_section_.Get(), m, 260.0f, cw, 16.0f, theme::kAccentGold);
        const bool is_live_style = (draft_.cover_style == bosskey::boss_key::CoverStyle::live);
        const float style_w = (cw - 10.0f) * 0.5f;
        auto draw_style_card = [&](int id, float sx, bool sel, const wchar_t* title, const wchar_t* desc) {
            const bool hov = (hovered_id_ == id);
            draw_card(sx, 280.0f, style_w, 36.0f, 7.0f,
                      sel ? theme::kAccentMintSoft : (hov ? theme::kBgCardHover : theme::kBgCard),
                      sel ? theme::kAccentMint : (hov ? theme::kBorderStrong : theme::kBorderDefault),
                      sel ? 1.3f : 1.0f);
            draw_text(title, fmt_label_.Get(), sx + 10.0f, 283.0f, style_w - 20.0f, 16.0f,
                      sel ? theme::kTextPrimary : theme::kTextSecondary);
            draw_text(desc, fmt_hint_.Get(), sx + 10.0f, 299.0f, style_w - 20.0f, 14.0f,
                      sel ? theme::kAccentMint : theme::kTextMuted);
            zones_.push_back(boss_form_detail::HitZone{id, D2D1::RectF(sx, 280.0f, sx + style_w, 316.0f), true});
        };
        draw_style_card(kIdStyleLive, m, is_live_style,
                        L"Інтерактивні сцени", L"Консолі й панелі моніторингу");
        draw_style_card(kIdStyleImage, m + style_w + 10.0f, !is_live_style,
                        L"Власне зображення", L"Файл або знімок екрана");

        if (is_live_style) {
            draw_text(bosskey::win::live_scene_short_desc(draft_.live_scene),
                      fmt_hint_.Get(), m, 324.0f, cw, 16.0f, theme::kAccentMint);
            const float sy = 346.0f;
            draw_btn(kIdLiveScenePrev, m, sy, 34.0f, 30.0f, L"◀",
                     theme::kBgCard, theme::kBorderDefault, theme::kTextPrimary);
            const float mid_w = cw - 148.0f;
            const bool mid_hov = (hovered_id_ == kIdLiveSceneNext);
            draw_card(m + 40.0f, sy, mid_w, 30.0f, 6.0f,
                      mid_hov ? theme::kBgCardHover : theme::kBgInput,
                      mid_hov ? theme::kAccentMint : theme::kBorderDefault, 1.0f);
            draw_text(bosskey::win::live_scene_display_name(draft_.live_scene),
                      fmt_label_.Get(), m + 50.0f, sy, mid_w - 20.0f, 30.0f, theme::kTextPrimary);
            zones_.push_back(boss_form_detail::HitZone{
                kIdLiveSceneNext, D2D1::RectF(m + 40.0f, sy, m + 40.0f + mid_w, sy + 30.0f), true});
            draw_btn(kIdLiveSceneNext, m + 46.0f + mid_w, sy, 34.0f, 30.0f, L"▶",
                     theme::kBgCard, theme::kBorderDefault, theme::kTextPrimary);
            const bool is_auto = (draft_.live_scene == bosskey::boss_key::LiveSceneKind::auto_cycle);
            draw_btn(kIdLiveSceneAuto, m + cw - 62.0f, sy, 62.0f, 30.0f, L"Авто",
                     is_auto ? theme::kAccentMintSoft : theme::kBgCard,
                     is_auto ? theme::kAccentMint : theme::kBorderDefault,
                     is_auto ? theme::kTextPrimary : theme::kTextSecondary);
        } else {
            const bool has_image = !get_edit_text(edit_image_).empty();
            if (!capture_status_.empty()) {
                draw_text(capture_status_, fmt_hint_.Get(), m, 324.0f, cw, 16.0f,
                          capture_status_error_ ? theme::kAccentCoral : theme::kAccentMint);
            } else {
                draw_text(has_image
                              ? L"Для другого монітора додайте _2 до назви файлу перед розширенням."
                              : L"Виберіть файл або зробіть знімок. Інакше відкриється інтерактивна сцена.",
                          fmt_hint_.Get(), m, 324.0f, cw, 16.0f,
                          has_image ? theme::kTextMuted : theme::kAccentMint);
            }
            draw_card(m, 346.0f, cw - 278.0f, 30.0f, 6.0f, theme::kBgInput, theme::kBorderDefault, 1.0f);
            draw_btn(kIdCaptureScreen, m + cw - 270.0f, 346.0f, 98.0f, 30.0f, L"Зняти екран",
                     theme::kAccentMintSoft, theme::kAccentMint, theme::kTextPrimary);
            draw_btn(kIdBrowseImg, m + cw - 166.0f, 346.0f, 74.0f, 30.0f, L"Файл…",
                     theme::kBgCard, theme::kBorderDefault, theme::kTextPrimary);
            draw_btn(kIdResetImg, m + cw - 86.0f, 346.0f, 86.0f, 30.0f, L"Очистити",
                     theme::kBgCard, theme::kBorderDefault, theme::kTextSecondary);
        }

        // Checkboxes
        draw_text(L"Під час маскування", fmt_section_.Get(), m, 396.0f, cw, 16.0f, theme::kAccentGold);
        struct CheckOpt {
            int id;
            bool checked;
            const wchar_t* label;
        };
        const CheckOpt chks[] = {
            {kIdChkMuteAudio, draft_.mute_audio, L"Вимикати звук і мікрофони"},
            {kIdChkPauseMedia, draft_.pause_media, L"Ставити музику й відео на паузу"},
            {kIdChkIndicator, draft_.show_indicator, L"Показувати індикатор 3 × 3 пікселі в правому нижньому куті"},
        };
        for (int i = 0; i < static_cast<int>(std::size(chks)); ++i) {
            const float cy = 418.0f + static_cast<float>(i) * 32.0f;
            const bool hov = (hovered_id_ == chks[i].id);
            draw_card(m, cy, cw, 28.0f, 6.0f,
                      hov ? theme::kBgCardHover : theme::kBgSurface,
                      hov ? theme::kBorderDefault : theme::kBorderSubtle, 1.0f);
            draw_card(m + 10.0f, cy + 7.0f, 14.0f, 14.0f, 3.0f,
                      chks[i].checked ? theme::kAccentGoldSoft : theme::kBgInput,
                      chks[i].checked ? theme::kAccentGold : theme::kBorderStrong, 1.0f);
            if (chks[i].checked) {
                if (auto* pb = get_brush(theme::kAccentGold)) {
                    target_->DrawLine(D2D1::Point2F(m + 13.0f, cy + 14.0f), D2D1::Point2F(m + 16.0f, cy + 17.0f), pb, 1.6f);
                    target_->DrawLine(D2D1::Point2F(m + 16.0f, cy + 17.0f), D2D1::Point2F(m + 21.0f, cy + 11.0f), pb, 1.6f);
                }
            }
            draw_text(chks[i].label, fmt_label_.Get(), m + 32.0f, cy, cw - 40.0f, 28.0f, theme::kTextPrimary);
            zones_.push_back(boss_form_detail::HitZone{chks[i].id, D2D1::RectF(m, cy, m + cw, cy + 28.0f), true});
        }

        // Game Pause Mode selector (Disabled / Esc key / Hard freeze)
        const float gp_y = 514.0f;
        draw_card(m, gp_y, cw, 48.0f, 6.0f, theme::kBgSurface, theme::kBorderSubtle, 1.0f);
        draw_text(L"Пауза гри", fmt_label_.Get(), m + 10.0f, gp_y + 3.0f, 90.0f, 24.0f, theme::kTextPrimary);
        const float seg_x0 = m + 102.0f;
        const float seg_gap = 6.0f;
        const float seg_w = (cw - 108.0f - seg_gap * 2.0f) / 3.0f;
        struct PauseOpt {
            int id;
            bosskey::boss_key::GamePauseMode mode;
            const wchar_t* label;
            const wchar_t* hint;
            std::uint32_t soft_rgb;
            std::uint32_t accent_rgb;
        };
        const PauseOpt pause_opts[] = {
            {kIdPauseOff, bosskey::boss_key::GamePauseMode::disabled, L"Вимкнено",
             L"Гра продовжує працювати у фоні.",
             theme::kBgCardActive, theme::kBorderStrong},
            {kIdPauseEsc, bosskey::boss_key::GamePauseMode::send_escape, L"Клавіша Esc",
             L"Надсилає Esc перед приховуванням. Для ігор, де Esc відкриває меню паузи.",
             theme::kAccentMintSoft, theme::kAccentMint},
            {kIdPauseFreeze, bosskey::boss_key::GamePauseMode::freeze_process, L"Заморозка",
             L"Призупиняє процес гри, доки не повернете її вікна.",
             theme::kAccentGoldSoft, theme::kAccentGold},
        };
        const wchar_t* active_pause_hint = pause_opts[0].hint;
        std::uint32_t active_hint_rgb = theme::kTextMuted;
        for (int i = 0; i < 3; ++i) {
            const float sx = seg_x0 + static_cast<float>(i) * (seg_w + seg_gap);
            const bool sel = (draft_.game_pause_mode == pause_opts[i].mode);
            if (sel) {
                active_pause_hint = pause_opts[i].hint;
                active_hint_rgb = (pause_opts[i].mode == bosskey::boss_key::GamePauseMode::disabled)
                    ? theme::kTextMuted
                    : pause_opts[i].accent_rgb;
            }
            draw_btn(pause_opts[i].id, sx, gp_y + 4.0f, seg_w, 22.0f, pause_opts[i].label,
                     sel ? pause_opts[i].soft_rgb : theme::kBgCard,
                     sel ? pause_opts[i].accent_rgb : theme::kBorderDefault,
                     sel ? theme::kTextPrimary : theme::kTextSecondary);
        }
        draw_text(active_pause_hint, fmt_hint_.Get(), m + 10.0f, gp_y + 30.0f, cw - 20.0f, 15.0f,
                  active_hint_rgb);

        // Footer buttons
        const float btn_y = dip_h_ - 90.0f;
        const float half_w = (cw - 10.0f) * 0.5f;
        draw_btn(kIdSave, m, btn_y, half_w, 34.0f, L"Зберегти (Enter)",
                 theme::kAccentGoldSoft, theme::kAccentGold, theme::kTextPrimary);
        draw_btn(kIdCancel, m + half_w + 10.0f, btn_y, half_w, 34.0f, L"Скасувати (Esc)",
                 theme::kBgCard, theme::kBorderDefault, theme::kTextSecondary);
        draw_btn(kIdForceRestore, m, btn_y + 42.0f, cw, 30.0f, L"Відновити вікна та звук",
                 theme::kAccentBlueSoft, theme::kAccentBlue, theme::kTextPrimary);
    } else {
        // Picker Page
        draw_card(m, 72.0f, cw - 36.0f, 30.0f, 6.0f, theme::kBgInput, theme::kBorderDefault, 1.0f);
        draw_btn(kIdPickerClearSearch, m + cw - 30.0f, 72.0f, 30.0f, 30.0f, L"✕",
                 theme::kBgCard, theme::kBorderDefault, theme::kTextSecondary);

        const float fw = (cw - 18.0f) * 0.25f;
        auto filter_btn = [&](int id, float x, std::wstring_view lbl, bool active) {
            draw_btn(id, x, 110.0f, fw, 28.0f, lbl,
                     active ? theme::kAccentGoldSoft : theme::kBgCard,
                     active ? theme::kAccentGold : theme::kBorderDefault,
                     active ? theme::kTextPrimary : theme::kTextSecondary);
        };
        filter_btn(kIdPickerFilterAll, m, L"Усі", picker_filter_ == PickerFilter::all);
        filter_btn(kIdPickerFilterRunning, m + fw + 6.0f, L"Запущені", picker_filter_ == PickerFilter::running);
        filter_btn(kIdPickerFilterPresets, m + (fw + 6.0f) * 2.0f, L"Готовий список", picker_filter_ == PickerFilter::presets);
        draw_btn(kIdPickerRefresh, m + (fw + 6.0f) * 3.0f, 110.0f, fw, 28.0f, L"Оновити",
                 theme::kAccentBlueSoft, theme::kAccentBlue, theme::kTextPrimary);

        const float list_y = 148.0f;
        const float list_h = static_cast<float>(kPickerVisibleRows) * 34.0f + 8.0f;
        draw_card(m, list_y, cw, list_h, 8.0f, theme::kBgSurface, theme::kBorderDefault, 1.0f);

        for (int r = 0; r < kPickerVisibleRows; ++r) {
            const int idx_pos = picker_scroll_ + r;
            if (idx_pos >= static_cast<int>(filtered_indices_.size())) break;
            const auto& item = all_candidates_[filtered_indices_[static_cast<std::size_t>(idx_pos)]];
            const float ry = list_y + 4.0f + static_cast<float>(r) * 34.0f;
            const int row_id = kIdPickerRowBase + r;
            const bool hov = (hovered_id_ == row_id);
            if (hov || item.checked) {
                draw_card(m + 4.0f, ry + 1.0f, cw - 8.0f, 32.0f, 6.0f,
                          item.checked ? theme::kAccentGoldSoft : theme::kBgCardHover,
                          item.checked ? theme::kAccentGold : theme::kBorderSubtle,
                          item.checked ? 0.8f : 0.0f);
            }
            draw_card(m + 12.0f, ry + 10.0f, 14.0f, 14.0f, 3.0f,
                      item.checked ? theme::kAccentGoldSoft : theme::kBgInput,
                      item.checked ? theme::kAccentGold : theme::kBorderStrong, 1.0f);
            if (item.checked) {
                if (auto* pb = get_brush(theme::kAccentGold)) {
                    target_->DrawLine(D2D1::Point2F(m + 15.0f, ry + 17.0f), D2D1::Point2F(m + 18.0f, ry + 20.0f), pb, 1.6f);
                    target_->DrawLine(D2D1::Point2F(m + 18.0f, ry + 20.0f), D2D1::Point2F(m + 23.0f, ry + 14.0f), pb, 1.6f);
                }
            }
            const std::wstring badge = (item.kind == boss_form_detail::PickerCandidate::Kind::running) ? L"Працює"
                : ((item.kind == boss_form_detail::PickerCandidate::Kind::preset) ? L"Пресет" : L"Вручну");
            const std::uint32_t badge_rgb = (item.kind == boss_form_detail::PickerCandidate::Kind::running)
                ? theme::kAccentMint
                : ((item.kind == boss_form_detail::PickerCandidate::Kind::preset) ? theme::kAccentBlue : theme::kAccentAmber);
            draw_text(badge, fmt_hint_.Get(), m + 34.0f, ry, 58.0f, 34.0f, badge_rgb);
            draw_text(form_utils::to_wide(item.process), fmt_label_.Get(), m + 96.0f, ry, 136.0f, 34.0f, theme::kTextPrimary);
            draw_text(form_utils::to_wide(item.title), fmt_hint_.Get(), m + 236.0f, ry, cw - 246.0f, 34.0f, theme::kTextSecondary);
            zones_.push_back(boss_form_detail::HitZone{row_id, D2D1::RectF(m + 4.0f, ry, m + cw - 4.0f, ry + 34.0f), true});
        }

        if (filtered_indices_.empty()) {
            draw_text(L"За цим фільтром немає програм.", fmt_label_.Get(),
                      m + 16.0f, list_y + list_h * 0.5f - 12.0f, cw - 32.0f, 24.0f, theme::kTextMuted);
        }

        const float btn_y = dip_h_ - 54.0f;
        const float half_w = (cw - 10.0f) * 0.5f;
        draw_btn(kIdPickerApply, m, btn_y, half_w, 34.0f, L"Застосувати вибір",
                 theme::kAccentGoldSoft, theme::kAccentGold, theme::kTextPrimary);
        draw_btn(kIdPickerBack, m + half_w + 10.0f, btn_y, half_w, 34.0f, L"Назад (Esc)",
                 theme::kBgCard, theme::kBorderDefault, theme::kTextSecondary);
    }

    if (target_->EndDraw() == D2DERR_RECREATE_TARGET) {
        brushes_.clear();
        target_.Reset();
        request_redraw();
    }
}

} // namespace bosskey::ui::win

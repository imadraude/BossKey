#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dxgiformat.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <tuple>

namespace bosskey::win {
using Microsoft::WRL::ComPtr;

inline D2D1_COLOR_F d2d_color(std::uint32_t rgb, float alpha = 1.0f) noexcept {
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
        static_cast<float>(rgb & 0xFF) / 255.0f,
        alpha);
}

// Lightweight SVG path parser for 24x24 vector icons.
class D2DSvgPathReader {
public:
    D2DSvgPathReader(std::wstring src, ID2D1GeometrySink* target)
        : text_(std::move(src)), sink_(target) {}

    bool parse() noexcept {
        std::size_t steps = 0;
        while (++steps < 2048) {
            skip_space();
            if (pos_ >= text_.size()) break;
            if (std::iswalpha(text_[pos_])) {
                cmd_ = text_[pos_++];
                if (cmd_ == L'Z' || cmd_ == L'z') {
                    if (in_figure_) {
                        sink_->EndFigure(D2D1_FIGURE_END_CLOSED);
                        in_figure_ = false;
                        current_ = start_;
                    }
                    cmd_ = 0;
                    continue;
                }
            }
            if (!cmd_ || !number_ahead()) return false;
            switch (cmd_) {
            case L'M': {
                const auto p = read_point();
                begin_fig(p);
                cmd_ = L'L';
                break;
            }
            case L'L': {
                const auto p = read_point();
                sink_->AddLine(p);
                current_ = p;
                break;
            }
            case L'Q': {
                const auto ctrl = read_point();
                const auto end = read_point();
                sink_->AddQuadraticBezier(D2D1::QuadraticBezierSegment(ctrl, end));
                current_ = end;
                break;
            }
            case L'C': {
                const auto a = read_point();
                const auto b = read_point();
                const auto end = read_point();
                sink_->AddBezier(D2D1::BezierSegment(a, b, end));
                current_ = end;
                break;
            }
            case L'A': {
                const float rx = read_number();
                const float ry = read_number();
                const float rot = read_number();
                const float large = read_number();
                const float sweep = read_number();
                const auto end = read_point();
                sink_->AddArc(D2D1::ArcSegment(
                    end, D2D1::SizeF(rx, ry), rot,
                    sweep != 0.0f ? D2D1_SWEEP_DIRECTION_CLOCKWISE
                                  : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                    large != 0.0f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
                current_ = end;
                break;
            }
            default:
                return false;
            }
        }
        if (in_figure_) {
            sink_->EndFigure(D2D1_FIGURE_END_OPEN);
        }
        return steps < 2048;
    }

private:
    void skip_space() noexcept {
        while (pos_ < text_.size() && (std::iswspace(text_[pos_]) || text_[pos_] == L',')) {
            ++pos_;
        }
    }

    bool number_ahead() noexcept {
        skip_space();
        return pos_ < text_.size() &&
               (std::iswdigit(text_[pos_]) || text_[pos_] == L'-' ||
                text_[pos_] == L'+' || text_[pos_] == L'.');
    }

    float read_number() noexcept {
        skip_space();
        if (!number_ahead()) return 0.0f;
        wchar_t* end = nullptr;
        const float val = std::wcstof(text_.c_str() + pos_, &end);
        if (end == text_.c_str() + pos_ || !std::isfinite(val)) return 0.0f;
        pos_ = static_cast<std::size_t>(end - text_.c_str());
        return val;
    }

    D2D1_POINT_2F read_point() noexcept {
        const float x = read_number();
        const float y = read_number();
        return D2D1::Point2F(x, y);
    }

    void begin_fig(D2D1_POINT_2F p) noexcept {
        if (in_figure_) sink_->EndFigure(D2D1_FIGURE_END_OPEN);
        sink_->BeginFigure(p, D2D1_FIGURE_BEGIN_HOLLOW);
        start_ = current_ = p;
        in_figure_ = true;
    }

    std::wstring text_;
    std::size_t pos_ = 0;
    D2D1_POINT_2F current_{};
    D2D1_POINT_2F start_{};
    wchar_t cmd_ = 0;
    bool in_figure_ = false;
    ID2D1GeometrySink* sink_ = nullptr;
};

// Per-pixel alpha Direct2D + DirectWrite surface backed by a 32-bit premultiplied ARGB DIB Section
// and presented via UpdateLayeredWindow(..., ULW_ALPHA).
class D2DLayeredCanvas {
public:
    D2DLayeredCanvas() = default;
    ~D2DLayeredCanvas() { reset(); }

    void reset() noexcept {
        if (drawing_ && target_) {
            (void)target_->EndDraw();
            drawing_ = false;
        }
        icons_.clear();
        texts_.clear();
        brushes_.clear();
        fmt_normal_.Reset();
        fmt_semibold_.Reset();
        target_.Reset();
        dwrite_.Reset();
        factory_.Reset();
        if (dc_) {
            if (prev_bmp_) SelectObject(dc_, prev_bmp_);
            if (bitmap_) DeleteObject(bitmap_);
            DeleteDC(dc_);
        }
        dc_ = nullptr;
        bitmap_ = nullptr;
        prev_bmp_ = nullptr;
        bits_ = nullptr;
    }

    bool initialize(HWND hwnd, int width, int height, float LogicalRef = 760.0f,
                    ID2D1Factory* external_factory = nullptr,
                    IDWriteFactory* external_dwrite = nullptr) noexcept {
        if (hwnd_ == hwnd && width_ == width && height_ == height && target_) {
            return true;
        }
        reset();
        hwnd_ = hwnd;
        width_ = std::max(64, width);
        height_ = std::max(32, height);
        scale_ = (LogicalRef > 0.0f) ? (static_cast<float>(width_) / LogicalRef) : 1.0f;

        if (external_factory) {
            factory_ = external_factory;
        } else if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()))) {
            return false;
        }
        if (external_dwrite) {
            dwrite_ = external_dwrite;
        } else if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                              reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
            return false;
        }

        dc_ = CreateCompatibleDC(nullptr);
        if (!dc_) return false;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = width_;
        bmi.bmiHeader.biHeight = -height_; // top-down DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        bitmap_ = CreateDIBSection(dc_, &bmi, DIB_RGB_COLORS, &bits_, nullptr, 0);
        if (!bitmap_ || !bits_) {
            reset();
            return false;
        }
        prev_bmp_ = SelectObject(dc_, bitmap_);

        const auto props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);
        if (FAILED(factory_->CreateDCRenderTarget(&props, target_.GetAddressOf()))) {
            reset();
            return false;
        }
        const RECT bind_rc{0, 0, width_, height_};
        if (FAILED(target_->BindDC(dc_, &bind_rc))) {
            reset();
            return false;
        }
        target_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

        (void)dwrite_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                        13.0f, L"uk-UA", fmt_normal_.GetAddressOf());
        (void)dwrite_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                        13.0f, L"uk-UA", fmt_semibold_.GetAddressOf());
        if (fmt_normal_) {
            fmt_normal_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmt_normal_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmt_normal_->SetWordWrapping(DWRITE_WORD_WRAPPING_WHOLE_WORD);
        }
        if (fmt_semibold_) {
            fmt_semibold_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmt_semibold_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmt_semibold_->SetWordWrapping(DWRITE_WORD_WRAPPING_WHOLE_WORD);
        }
        return true;
    }

    [[nodiscard]] D2D1::Matrix3x2F current_base_transform() const noexcept {
        return D2D1::Matrix3x2F::Scale(scale_, scale_);
    }

    bool begin() noexcept {
        if (!target_) return false;
        if (brushes_.size() > 512) brushes_.clear();
        target_->BeginDraw();
        drawing_ = true;
        target_->SetTransform(current_base_transform());
        target_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        return true;
    }

    bool present(int screen_x, int screen_y, BYTE master_alpha = 255) noexcept {
        if (!hwnd_ || !dc_ || drawing_) return false;
        POINT dst{screen_x, screen_y};
        POINT src{0, 0};
        SIZE extent{width_, height_};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, master_alpha, AC_SRC_ALPHA};
        return UpdateLayeredWindow(hwnd_, nullptr, &dst, &extent, dc_, &src, 0, &blend, ULW_ALPHA) != FALSE;
    }

    bool finish(int screen_x, int screen_y, BYTE master_alpha = 255, bool present_window = true) noexcept {
        if (!drawing_ || !target_) return false;
        drawing_ = false;
        if (FAILED(target_->EndDraw())) {
            reset();
            return false;
        }
        if (!present_window) return true;
        return present(screen_x, screen_y, master_alpha);
    }

    ID2D1SolidColorBrush* brush(std::uint32_t rgb, float alpha = 1.0f) noexcept {
        if (!target_) return nullptr;
        const std::uint32_t key = (static_cast<std::uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f) << 24) |
                                  (rgb & 0xFFFFFFu);
        if (const auto it = brushes_.find(key); it != brushes_.end()) {
            return it->second.Get();
        }
        ComPtr<ID2D1SolidColorBrush> b;
        if (FAILED(target_->CreateSolidColorBrush(d2d_color(rgb, alpha), b.GetAddressOf()))) {
            return nullptr;
        }
        auto* raw = b.Get();
        brushes_.emplace(key, std::move(b));
        return raw;
    }

    void circle(float cx, float cy, float radius, std::uint32_t fill_rgb,
                std::uint32_t stroke_rgb, float fill_alpha = 0.90f, float stroke_w = 1.3f,
                float stroke_alpha = 1.0f) noexcept {
        if (!target_) return;
        const auto el = D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius);
        if (fill_alpha > 0.0f) {
            if (auto* fb = brush(fill_rgb, fill_alpha)) target_->FillEllipse(el, fb);
        }
        if (stroke_alpha > 0.0f && stroke_w > 0.0f) {
            if (auto* sb = brush(stroke_rgb, stroke_alpha)) target_->DrawEllipse(el, sb, stroke_w);
        }
    }

    void round_card(float x, float y, float w, float h, float radius,
                    std::uint32_t fill_rgb, float fill_alpha,
                    std::uint32_t stroke_rgb, float stroke_alpha = 1.0f,
                    float stroke_w = 1.0f) noexcept {
        if (!target_) return;
        const auto rr = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), radius, radius);
        if (fill_alpha > 0.0f) {
            if (auto* fb = brush(fill_rgb, fill_alpha)) target_->FillRoundedRectangle(rr, fb);
        }
        if (stroke_alpha > 0.0f && stroke_w > 0.0f) {
            if (auto* sb = brush(stroke_rgb, stroke_alpha)) target_->DrawRoundedRectangle(rr, sb, stroke_w);
        }
    }

    void glass_card(float x, float y, float w, float h, float radius,
                    std::uint32_t fill_rgb, float fill_alpha,
                    std::uint32_t border_rgb, float border_alpha = 0.85f,
                    float border_w = 1.2f, float top_shine_alpha = 0.10f) noexcept {
        if (!target_) return;
        const float shadow_alpha = 0.28f * std::clamp(fill_alpha / 0.86f, 0.0f, 1.0f);
        if (shadow_alpha > 0.005f) {
            const auto shadow_rr = D2D1::RoundedRect(
                D2D1::RectF(x + 1.0f, y + 3.0f, x + w + 1.0f, y + h + 4.0f), radius, radius);
            if (auto* sb = brush(0x000000, shadow_alpha)) {
                target_->FillRoundedRectangle(shadow_rr, sb);
            }
        }
        round_card(x, y, w, h, radius, fill_rgb, fill_alpha, border_rgb, border_alpha, border_w);
        if (top_shine_alpha > 0.0f && w > radius * 2.0f + 8.0f) {
            if (auto* hb = brush(0xFFFFFF, top_shine_alpha)) {
                const float inset = std::max(radius * 0.55f, 6.0f);
                target_->DrawLine(
                    D2D1::Point2F(x + inset, y + 1.0f),
                    D2D1::Point2F(x + w - inset, y + 1.0f),
                    hb, 1.0f);
            }
        }
    }

    void line(float x1, float y1, float x2, float y2,
              std::uint32_t rgb, float alpha = 1.0f, float stroke_w = 1.6f) noexcept {
        if (!target_) return;
        if (auto* b = brush(rgb, alpha)) {
            target_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), b, stroke_w);
        }
    }

    void text_sized(const std::wstring& value, float x, float y, float w, float h,
                    float font_size, std::uint32_t rgb, bool strong = false,
                    bool centered = false, float alpha = 1.0f) noexcept {
        if (!target_ || value.empty()) return;
        const auto layout = centered
            ? cached_text_layout(value, w, h, font_size, strong, false, false)
            : cached_text_layout(value, w, h, font_size, strong, true, true);
        if (!layout) return;
        if (auto* b = brush(rgb, alpha)) {
            target_->DrawTextLayout(D2D1::Point2F(x, y), layout.Get(), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

    void icon(const std::wstring& svg_path, float x, float y, float extent, std::uint32_t rgb,
              float alpha = 1.0f) noexcept {
        if (!target_ || !factory_ || alpha <= 0.0f) return;
        const std::wstring& src = svg_path.empty()
            ? L"M5,2 L16,2 21,7 21,23 5,23 Z M16,2 L16,7 21,7"
            : svg_path;
        ComPtr<ID2D1PathGeometry> geom;
        if (const auto it = icons_.find(src); it != icons_.end()) {
            geom = it->second;
        } else {
            if (FAILED(factory_->CreatePathGeometry(geom.GetAddressOf()))) return;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(geom->Open(sink.GetAddressOf()))) return;
            D2DSvgPathReader reader(src, sink.Get());
            if (!reader.parse() || FAILED(sink->Close())) return;
            icons_.emplace(src, geom);
        }
        const auto saved = current_base_transform();
        const float factor = extent / 24.0f;
        target_->SetTransform(
            D2D1::Matrix3x2F::Scale(factor, factor) *
            D2D1::Matrix3x2F::Translation(x, y) * saved);
        if (auto* b = brush(rgb, alpha)) {
            target_->DrawGeometry(geom.Get(), b, 1.65f / factor);
        }
        target_->SetTransform(saved);
    }

    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int height() const noexcept { return height_; }
    [[nodiscard]] float scale() const noexcept { return scale_; }
    [[nodiscard]] ID2D1DCRenderTarget* render_target() const noexcept { return target_.Get(); }

private:
    ComPtr<IDWriteTextLayout> cached_text_layout(const std::wstring& value, float w, float h,
                                                 float font_size, bool strong,
                                                 bool leading, bool single_line) noexcept {
        if (value.empty() || !dwrite_) return {};
        IDWriteTextFormat* base_fmt = strong ? fmt_semibold_.Get() : fmt_normal_.Get();
        if (!base_fmt) return {};
        const auto key = std::make_tuple(
            value, static_cast<int>(std::lround(w * 10.0f)),
            static_cast<int>(std::lround(h * 10.0f)),
            static_cast<int>(std::lround(font_size * 10.0f)),
            (strong ? 1 : 0) | (leading ? 4 : 0) | (single_line ? 8 : 0));
        ComPtr<IDWriteTextLayout> layout;
        if (const auto it = texts_.find(key); it != texts_.end()) {
            layout = it->second;
        } else {
            if (FAILED(dwrite_->CreateTextLayout(
                    value.c_str(), static_cast<UINT32>(value.size()),
                    base_fmt, w, h, layout.GetAddressOf()))) {
                return {};
            }
            if (leading) {
                layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                layout->SetParagraphAlignment(single_line ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                                                          : DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
                layout->SetWordWrapping(single_line ? DWRITE_WORD_WRAPPING_NO_WRAP
                                                    : DWRITE_WORD_WRAPPING_WRAP);
                ComPtr<IDWriteInlineObject> ellipsis;
                if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(base_fmt, ellipsis.GetAddressOf()))) {
                    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                    layout->SetTrimming(&trimming, ellipsis.Get());
                }
            }
            const DWRITE_TEXT_RANGE rng{0, static_cast<UINT32>(value.size())};
            (void)layout->SetFontSize(font_size, rng);
            if (texts_.size() > 1024) texts_.clear();
            texts_.emplace(key, layout);
        }
        return layout;
    }

    HWND hwnd_ = nullptr;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ prev_bmp_ = nullptr;
    void* bits_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    float scale_ = 1.0f;
    bool drawing_ = false;

    ComPtr<ID2D1Factory> factory_;
    ComPtr<ID2D1DCRenderTarget> target_;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<IDWriteTextFormat> fmt_normal_;
    ComPtr<IDWriteTextFormat> fmt_semibold_;
    std::map<std::uint32_t, ComPtr<ID2D1SolidColorBrush>> brushes_;
    std::map<std::wstring, ComPtr<ID2D1PathGeometry>> icons_;
    std::map<std::tuple<std::wstring, int, int, int, int>, ComPtr<IDWriteTextLayout>> texts_;
};

} // namespace bosskey::win

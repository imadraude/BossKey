#include "bosskey/windows/workspaces.hpp"

#include "bosskey/windows/form_utils.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwctype>

namespace bosskey::win {

const wchar_t* live_scene_display_name(boss_key::LiveSceneKind kind) noexcept {
    if (const auto* ws = workspaces::lookup(kind)) return ws->name;
    switch (kind) {
    case boss_key::LiveSceneKind::auto_cycle:        return L"Авто (чергування сцен)";
    case boss_key::LiveSceneKind::tmux_sre:          return L"tmux, btop і k9s";
    case boss_key::LiveSceneKind::wireshark_dpi:     return L"Wireshark 4.4";
    case boss_key::LiveSceneKind::noc_grafana:       return L"Grafana і Prometheus";
    case boss_key::LiveSceneKind::proxmox_ceph:      return L"Proxmox VE 8.3, Ceph і ZFS";
    case boss_key::LiveSceneKind::siem_soc:          return L"Wazuh, Suricata і nftables";
    case boss_key::LiveSceneKind::bgp_topology:      return L"Маршрутизація BGP та OSPF";
    case boss_key::LiveSceneKind::postgres_kafka:    return L"PostgreSQL 16 і Kafka 3.8";
    case boss_key::LiveSceneKind::perf_flamegraph:   return L"Linux perf і strace";
    case boss_key::LiveSceneKind::argocd_gitops:     return L"Argo CD і Kubernetes";
    case boss_key::LiveSceneKind::ceph_nvme_san:     return L"Ceph CRUSH і NVMe-oF";
    case boss_key::LiveSceneKind::dns_anycast:       return L"Anycast DNS і DNSSEC";
    case boss_key::LiveSceneKind::terraform_ansible: return L"Terraform і Ansible";
    case boss_key::LiveSceneKind::otel_tracing:      return L"OpenTelemetry і eBPF";
    case boss_key::LiveSceneKind::vault_pki_hsm:     return L"HashiCorp Vault, PKI і HSM";
    case boss_key::LiveSceneKind::ebpf_xdp_ddos:     return L"Фільтрація DDoS через XDP";
    case boss_key::LiveSceneKind::bmc_ipmi_rack:     return L"Моніторинг серверної стійки";
    }
    return L"Авто (чергування сцен)";
}

const wchar_t* live_scene_short_desc(boss_key::LiveSceneKind kind) noexcept {
    if (const auto* ws = workspaces::lookup(kind)) return ws->description;
    switch (kind) {
    case boss_key::LiveSceneKind::auto_cycle:        return L"64 сцени з інтерактивною консоллю. На другому моніторі своя сцена.";
    case boss_key::LiveSceneKind::tmux_sre:          return L"24 ядра в btop, поди в k9s, журнали й мережеві з’єднання";
    case boss_key::LiveSceneKind::wireshark_dpi:     return L"Пакети eth0, фільтр, дерево протоколів і дамп Hex/ASCII";
    case boss_key::LiveSceneKind::noc_grafana:       return L"6 графіків, стан 36 вузлів кластера й сповіщення Alertmanager";
    case boss_key::LiveSceneKind::proxmox_ceph:      return L"Вузли й віртуальні машини, Ceph Reef, перевірки ZFS і завдання";
    case boss_key::LiveSceneKind::siem_soc:          return L"Пошук KQL, гістограма подій, EVE-JSON і лічильники nftables";
    case boss_key::LiveSceneKind::bgp_topology:      return L"Сусідні автономні системи, таблиці маршрутів і консоль";
    case boss_key::LiveSceneKind::postgres_kafka:    return L"Реплікація WAL у Patroni, затримка Kafka, активність і плани запитів";
    case boss_key::LiveSceneKind::perf_flamegraph:   return L"Flame graph із масштабуванням, виклики strace і зведення perf top";
    case boss_key::LiveSceneKind::argocd_gitops:     return L"Граф ресурсів Kubernetes і зміни в YAML перед синхронізацією";
    case boss_key::LiveSceneKind::ceph_nvme_san:     return L"24 NVMe OSD, балансування груп PG і перевірка через smartctl";
    case boss_key::LiveSceneKind::dns_anycast:       return L"8 точок присутності, записи DNSSEC і потік dnstap";
    case boss_key::LiveSceneKind::terraform_ansible: return L"Залежності ресурсів, план Terraform і 24 хости Ansible";
    case boss_key::LiveSceneKind::otel_tracing:      return L"Граф сервісів, часові діаграми спанів Jaeger та їхні атрибути";
    case boss_key::LiveSceneKind::vault_pki_hsm:     return L"Кореневі й проміжні CA, сертифікати mTLS, HSM і журнал аудиту";
    case boss_key::LiveSceneKind::ebpf_xdp_ddos:     return L"Правила XDP_DROP, 16 черг RSS і таблиці BPF";
    case boss_key::LiveSceneKind::bmc_ipmi_rack:     return L"Стійка 42U, потужність PDU, датчики IPMI, журнал SEL і консоль SOL";
    }
    return L"Інтерактивна сисадмінська консоль";
}

namespace live_detail {

const LivePalette& get_palette(int index) noexcept {
    static constexpr LivePalette kPalettes[kPaletteCount] = {
        // 0: Grafana / Obsidian NOC (authentic dark slate-blue)
        {L"Obsidian", 0x0B0E14u, 0x11151Cu, 0x161B24u, 0x1B2331u, 0x141922u, 0x1C2E45u, 0x222A38u, 0x38BDF8u, 0x38BDF8u, 0x22C55Eu},
        // 1: Carbon Graphite (neutral dark gray like real VS Code / Proxmox / Wireshark dark)
        {L"Carbon",   0x121214u, 0x18191Cu, 0x1F2024u, 0x262930u, 0x1B1C20u, 0x233447u, 0x2C2E35u, 0x569CD6u, 0x569CD6u, 0x4EC9B0u},
        // 2: Nord Ops (muted arctic dark navy)
        {L"Nord",     0x171B22u, 0x1E242Eu, 0x242B37u, 0x2B3545u, 0x212733u, 0x2C3F57u, 0x303949u, 0x88C0D0u, 0x88C0D0u, 0xA3BE8Cu},
        // 3: Gruvbox Dark Ops (warm dark charcoal)
        {L"Gruvbox",  0x181716u, 0x201E1Cu, 0x282523u, 0x312C28u, 0x23211Fu, 0x363128u, 0x3A3530u, 0xD79921u, 0xFABD2Fu, 0x8EC07Cu},
        // 4: Tokyo Night SRE (deep muted indigo)
        {L"Tokyo",    0x11121Bu, 0x161824u, 0x1C1F2Eu, 0x24283Bu, 0x191B28u, 0x25304Cu, 0x292E42u, 0x7AA2F7u, 0x7AA2F7u, 0x73DACA4u & 0xFFFFFFu},
        // 5: Classic VT / Amber NOC (deep dark espresso-slate)
        {L"AmberNOC", 0x0E1012u, 0x14171Au, 0x1A1E22u, 0x232629u, 0x171A1Eu, 0x2E281Cu, 0x2A2E33u, 0xE5A00Du, 0xE5A00Du, 0x38B2ACu},
    };
    const int safe = ((index % kPaletteCount) + kPaletteCount) % kPaletteCount;
    return kPalettes[safe];
}

const LiveEnvProfile& get_env_profile(int index) noexcept {
    static constexpr LiveEnvProfile kEnvs[kEnvProfileCount] = {
        {L"eu-central-prod-01", L"bastion-01.fra1.corp.internal",   L"10.240", L"AS64512", L"eu-central-1", L"fra1.corp.internal"},
        {L"us-east-edge-04",    L"noc-gw-04.iad2.edge.internal",    L"10.118", L"AS64780", L"us-east-1",    L"iad2.edge.internal"},
        {L"dc2-core-fin-ha",    L"core-ops-02.dc2.settlement.loc",  L"172.24", L"AS65104", L"eu-west-2",    L"dc2.settlement.loc"},
        {L"ap-northeast-tok-02",L"sre-jmp-02.nrt1.prod.internal",   L"10.88",  L"AS64920", L"ap-northeast-1",L"nrt1.prod.internal"},
        {L"uk-lon-clearing",    L"lon-core-01.ld5.finops.net",      L"10.196", L"AS204912",L"eu-west-2",    L"ld5.finops.net"},
        {L"de-fra-baremetal-09",L"bm-ctrl-09.fra3.infra.local",     L"10.64",  L"AS64550", L"eu-central-1", L"fra3.infra.local"},
        {L"ch-zrh-vault-hsm",   L"sec-bastion.zrh1.pki.internal",   L"10.212", L"AS65210", L"eu-central-2", L"zrh1.pki.internal"},
        {L"nl-ams-anycast-gw",  L"edge-rtr-03.ams2.anycast.net",    L"10.144", L"AS209401",L"eu-west-1",    L"ams2.anycast.net"},
    };
    const int safe = ((index % kEnvProfileCount) + kEnvProfileCount) % kEnvProfileCount;
    return kEnvs[safe];
}

static D2D1_COLOR_F rgba(std::uint32_t rgb, float alpha) noexcept {
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(rgb & 0xFFu) / 255.0f,
        std::clamp(alpha, 0.0f, 1.0f));
}

ID2D1SolidColorBrush* LiveDrawCtx::brush(std::uint32_t rgb, float alpha) const noexcept {
    if (!rt || !brushes) return nullptr;
    const std::uint32_t a8 = static_cast<std::uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    const std::uint32_t key = (a8 << 24) | (rgb & 0xFFFFFFu);
    if (const auto it = brushes->find(key); it != brushes->end()) {
        return it->second.Get();
    }
    if (brushes->size() > 640) brushes->clear();
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;
    if (FAILED(rt->CreateSolidColorBrush(rgba(rgb, alpha), b.GetAddressOf()))) {
        return nullptr;
    }
    auto* raw = b.Get();
    brushes->emplace(key, std::move(b));
    return raw;
}

void LiveDrawCtx::fill_rect(float x, float y, float w, float h, std::uint32_t rgb, float alpha) const noexcept {
    if (!rt || w <= 0.0f || h <= 0.0f) return;
    if (auto* b = brush(rgb, alpha)) {
        rt->FillRectangle(D2D1::RectF(x, y, x + w, y + h), b);
    }
}

void LiveDrawCtx::draw_rect(float x, float y, float w, float h, std::uint32_t rgb, float stroke, float alpha) const noexcept {
    if (!rt || w <= 0.0f || h <= 0.0f) return;
    if (auto* b = brush(rgb, alpha)) {
        rt->DrawRectangle(D2D1::RectF(x + 0.5f, y + 0.5f, x + w - 0.5f, y + h - 0.5f), b, stroke);
    }
}

void LiveDrawCtx::fill_round(float x, float y, float w, float h, float r, std::uint32_t rgb, float alpha) const noexcept {
    if (!rt || w <= 0.0f || h <= 0.0f) return;
    if (auto* b = brush(rgb, alpha)) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), r, r), b);
    }
}

void LiveDrawCtx::draw_round(float x, float y, float w, float h, float r, std::uint32_t rgb, float stroke, float alpha) const noexcept {
    if (!rt || w <= 0.0f || h <= 0.0f) return;
    if (auto* b = brush(rgb, alpha)) {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 0.5f, y + 0.5f, x + w - 0.5f, y + h - 0.5f), r, r), b, stroke);
    }
}

void LiveDrawCtx::line(float x1, float y1, float x2, float y2, std::uint32_t rgb, float stroke, float alpha) const noexcept {
    if (!rt) return;
    if (auto* b = brush(rgb, alpha)) {
        rt->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), b, stroke);
    }
}

void LiveDrawCtx::col_sep(float x, float y, float h) const noexcept {
    const std::uint32_t c = pal ? pal->border_dim : kBorderDim;
    line(x, y, x, y + h, c, 1.0f, 0.5f);
}

void LiveDrawCtx::circle(float cx, float cy, float r, std::uint32_t fill_rgb, std::uint32_t stroke_rgb,
                         float stroke_w, float fill_alpha) const noexcept {
    if (!rt || r <= 0.0f) return;
    const auto el = D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r);
    if (fill_alpha > 0.0f) {
        if (auto* b = brush(fill_rgb, fill_alpha)) rt->FillEllipse(el, b);
    }
    if (stroke_w > 0.0f) {
        if (auto* sb = brush(stroke_rgb, 1.0f)) rt->DrawEllipse(el, sb, stroke_w);
    }
}

void LiveDrawCtx::text(std::wstring_view str, IDWriteTextFormat* fmt, float x, float y, float w, float h,
                       std::uint32_t rgb, float alpha, DWRITE_TEXT_ALIGNMENT align) const noexcept {
    if (!rt || !fmt || str.empty() || w <= 1.0f || h <= 1.0f) return;
    auto* b = brush(rgb, alpha);
    if (!b) return;
    const auto prev_align = fmt->GetTextAlignment();
    if (prev_align != align) {
        (void)fmt->SetTextAlignment(align);
    }
    rt->DrawTextW(str.data(), static_cast<UINT32>(str.size()), fmt,
                  D2D1::RectF(x, y, x + w, y + h), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    if (prev_align != align) {
        (void)fmt->SetTextAlignment(prev_align);
    }
}

void LiveDrawCtx::pill(float x, float y, float w, float h, std::wstring_view label,
                       std::uint32_t bg_rgb, std::uint32_t fg_rgb, float border_alpha) const noexcept {
    fill_round(x, y, w, h, 2.0f, bg_rgb, 1.0f);
    if (border_alpha > 0.0f) {
        draw_round(x, y, w, h, 2.0f, fg_rgb, 1.0f, border_alpha);
    }
    text(label, mono_xs, x + 2.0f, y, w - 4.0f, h, fg_rgb, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
}

void LiveDrawCtx::action_btn(float x, float y, float w, float h, std::wstring_view label,
                             std::uint32_t accent_rgb, HitKind kind, int arg0, int arg1,
                             bool active) const noexcept {
    const bool hov = hovered(x, y, w, h);
    const bool down = hov && mouse_pressed;
    const std::uint32_t bg = (active || down)
        ? accent_rgb
        : (hov ? (pal ? pal->bg_header_active : kBgRowHover) : (pal ? pal->bg_header : kBgHeader));
    const float bg_alpha = down ? 0.34f : (active ? 0.24f : 1.0f);
    const std::uint32_t border = (active || hov) ? accent_rgb : (pal ? pal->border_dim : kBorderDim);
    fill_round(x, y, w, h, 2.5f, bg, bg_alpha);
    draw_round(x, y, w, h, 2.5f, border, down ? 1.3f : 1.0f, (active || hov) ? 0.92f : 0.9f);
    text(label, mono_xs, x + 3.0f, y + (down ? 0.5f : 0.0f), w - 6.0f, h,
         (active || hov) ? (down ? kTextBright : accent_rgb) : kTextNormal,
         1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
    add_hit(x, y, w, h, kind, arg0, arg1);
}

void LiveDrawCtx::meter_bar(float x, float y, float w, float h, float frac,
                            std::uint32_t fill_rgb, std::uint32_t track_rgb) const noexcept {
    const std::uint32_t trk = (track_rgb == 0x1A2230u && pal) ? pal->border_dim : track_rgb;
    fill_rect(x, y, w, h, trk, 0.75f);
    const float cl = std::clamp(frac, 0.0f, 1.0f);
    if (cl > 0.005f) {
        fill_rect(x, y, std::max(2.0f, w * cl), h, fill_rgb, 0.90f);
    }
}

void LiveDrawCtx::panel_box(float x, float y, float w, float h, std::wstring_view title,
                            std::wstring_view right_badge, bool active, int pane_id,
                            float right_reserve) const noexcept {
    if (pane_rects && pane_id >= 0 && pane_id < 4) {
        (*pane_rects)[static_cast<std::size_t>(pane_id)] = D2D1::RectF(x, y, x + w, y + h);
    }
    const bool hdr_hov = (pane_id >= 0) && hovered(x, y, std::max(24.0f, w - right_reserve), 21.0f);
    const std::uint32_t bg_p = pal ? pal->bg_panel : kBgPanel;
    const std::uint32_t bg_h = pal ? ((active || hdr_hov) ? pal->bg_header_active : pal->bg_header) : ((active || hdr_hov) ? 0x1A2436u : kBgHeader);
    const std::uint32_t bd = pal ? (active ? pal->border_active : pal->border_dim) : (active ? kBorderActive : kBorderDim);
    const std::uint32_t acc = pal ? pal->accent_primary : kSky;

    fill_rect(x, y, w, h, bg_p);
    fill_rect(x, y, w, 21.0f, bg_h);
    line(x, y + 21.0f, x + w, y + 21.0f, bd, 1.0f, active ? 0.65f : 0.85f);
    draw_rect(x, y, w, h, bd, active ? 1.1f : 1.0f, active ? 0.80f : 0.95f);

    if (active || hdr_hov) {
        fill_rect(x + 1.0f, y + 1.0f, 2.5f, 19.0f, acc, active ? 0.95f : 0.55f);
    }
    const float badge_space = right_badge.empty() ? 12.0f : 165.0f;
    text(title, mono_bold, x + 8.0f, y, std::max(40.0f, w - badge_space - right_reserve), 21.0f, (active || hdr_hov) ? kTextBright : kTextNormal);
    if (!right_badge.empty()) {
        text(right_badge, mono_xs, x + w - 160.0f - right_reserve, y, 152.0f, 21.0f,
             active ? acc : kTextMuted, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    if (pane_id >= 0) {
        add_hit(x, y, std::max(24.0f, w - right_reserve), 21.0f, HitKind::select_pane, pane_id, 0);
    }
}

void LiveDrawCtx::draw_win_controls(float right_x, float y, float h) const noexcept {
    // Subtle authentic Windows 11 dark titlebar caption glyphs (—  □  ×)
    const float cy = y + h * 0.5f;
    line(right_x - 78.0f, cy, right_x - 68.0f, cy, kTextMuted, 1.0f, 0.85f);
    draw_rect(right_x - 48.0f, cy - 4.5f, 9.0f, 9.0f, kTextMuted, 1.0f, 0.85f);
    line(right_x - 20.0f, cy - 4.0f, right_x - 12.0f, cy + 4.0f, kTextMuted, 1.0f, 0.85f);
    line(right_x - 12.0f, cy - 4.0f, right_x - 20.0f, cy + 4.0f, kTextMuted, 1.0f, 0.85f);
}

void LiveDrawCtx::draw_series(float x, float y, float w, float h,
                              std::span<const float> vals, float max_val,
                              std::uint32_t rgb, float stroke, bool fill_under,
                              bool draw_axes, const wchar_t* y_unit,
                              int span_minutes) const noexcept {
    if (!rt || vals.size() < 2 || w <= 8.0f || h <= 8.0f || max_val <= 0.0f) return;

    const float axis_l = draw_axes ? 34.0f : 0.0f;
    const float axis_b = draw_axes ? 14.0f : 0.0f;
    const float gx = x + axis_l;
    const float gw = std::max(8.0f, w - axis_l);
    const float gh = std::max(8.0f, h - axis_b);
    const std::uint32_t grid_col = pal ? pal->border_dim : kBorderGrid;

    // Horizontal gridlines & optional Y labels
    for (int g = 0; g <= 3; ++g) {
        const float frac = static_cast<float>(g) / 3.0f;
        const float gy = y + gh * frac;
        line(gx, gy, gx + gw, gy, grid_col, 1.0f, (g == 3) ? 0.85f : 0.45f);
        if (draw_axes) {
            const float val = max_val * (1.0f - frac);
            wchar_t ylbl[20]{};
            if (max_val <= 2.0f) std::swprintf(ylbl, std::size(ylbl), L"%.1f%ls", val, y_unit ? y_unit : L"");
            else std::swprintf(ylbl, std::size(ylbl), L"%.0f%ls", val, y_unit ? y_unit : L"");
            text(ylbl, mono_xs, x, gy - 6.0f, axis_l - 4.0f, 12.0f, kTextDim, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
    }

    // Optional vertical gridlines + real local time X labels scaled by span_minutes
    if (draw_axes) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        const int cur_min = static_cast<int>(st.wHour) * 60 + static_cast<int>(st.wMinute);
        const int safe_span = std::max(3, span_minutes);
        for (int t = 0; t <= 3; ++t) {
            const float fx = gx + gw * (static_cast<float>(t) / 3.0f);
            line(fx, y, fx, y + gh, grid_col, 1.0f, 0.35f);
            const int mins_ago = ((3 - t) * safe_span) / 3;
            const int mm = ((cur_min - mins_ago) % 1440 + 1440) % 1440;
            wchar_t tlbl[12]{};
            std::swprintf(tlbl, std::size(tlbl), L"%02d:%02d", mm / 60, mm % 60);
            const float lx = (t == 3) ? (fx - 34.0f) : ((t == 0) ? fx : (fx - 17.0f));
            text(tlbl, mono_xs, lx, y + gh + 1.0f, 36.0f, 12.0f, kTextDim);
        }
    }

    const std::size_t n = std::min<std::size_t>(vals.size(), 90);
    const auto value_at = [&](std::size_t i) {
        return std::clamp(vals[i * (vals.size() - 1) / (n - 1)] / max_val, 0.0f, 1.0f);
    };
    const float dx = gw / static_cast<float>(n - 1);

    // Smooth anti-aliased PathGeometry area fill & polyline
    Microsoft::WRL::ComPtr<ID2D1Factory> fac;
    rt->GetFactory(fac.GetAddressOf());
    if (fac) {
        if (fill_under) {
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> area;
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(fac->CreatePathGeometry(area.GetAddressOf())) &&
                SUCCEEDED(area->Open(sink.GetAddressOf()))) {
                const float v0 = value_at(0);
                sink->BeginFigure(D2D1::Point2F(gx, y + gh), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(gx, y + gh - v0 * gh));
                for (std::size_t i = 1; i < n; ++i) {
                    const float vi = value_at(i);
                    sink->AddLine(D2D1::Point2F(gx + static_cast<float>(i) * dx, y + gh - vi * gh));
                }
                sink->AddLine(D2D1::Point2F(gx + gw, y + gh));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                if (SUCCEEDED(sink->Close())) {
                    if (auto* fb = brush(rgb, 0.14f)) {
                        rt->FillGeometry(area.Get(), fb);
                    }
                }
            }
        }
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(fac->CreatePathGeometry(path.GetAddressOf())) &&
            SUCCEEDED(path->Open(sink.GetAddressOf()))) {
            const float v0 = value_at(0);
            sink->BeginFigure(D2D1::Point2F(gx, y + gh - v0 * gh), D2D1_FIGURE_BEGIN_HOLLOW);
            for (std::size_t i = 1; i < n; ++i) {
                const float vi = value_at(i);
                sink->AddLine(D2D1::Point2F(gx + static_cast<float>(i) * dx, y + gh - vi * gh));
            }
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (SUCCEEDED(sink->Close())) {
                if (auto* lb = brush(rgb, 0.95f)) {
                    rt->DrawGeometry(path.Get(), lb, stroke);
                }
            }
        }
    }
}

void LiveDrawCtx::draw_histogram(float x, float y, float w, float h,
                                 const std::vector<float>& vals, float max_val,
                                 std::uint32_t rgb) const noexcept {
    if (!rt || vals.empty() || w <= 8.0f || h <= 8.0f || max_val <= 0.0f) return;
    const std::uint32_t grid_col = pal ? pal->border_dim : kBorderGrid;
    line(x, y + h, x + w, y + h, grid_col, 1.0f, 0.8f);
    line(x, y + h * 0.5f, x + w, y + h * 0.5f, grid_col, 1.0f, 0.4f);
    const std::size_t n = vals.size();
    const float slot = w / static_cast<float>(n);
    const float bw = std::max(1.5f, slot - 1.5f);
    for (std::size_t i = 0; i < n; ++i) {
        const float v = std::clamp(vals[i] / max_val, 0.0f, 1.0f);
        const float bh = std::max(1.0f, v * h);
        fill_rect(x + static_cast<float>(i) * slot, y + h - bh, bw, bh, rgb, 0.78f);
    }
}

void LiveDrawCtx::add_hit(float x, float y, float w, float h, HitKind kind, int arg0, int arg1) const noexcept {
    if (!zones || w <= 0.0f || h <= 0.0f) return;
    zones->push_back(HitZone{D2D1::RectF(x, y, x + w, y + h), kind, arg0, arg1});
}

} // namespace live_detail

// ==================== LiveSceneSession ====================

std::wstring LiveSceneSession::current_clock_hms() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[16]{};
    std::swprintf(buf, std::size(buf), L"%02u:%02u:%02u", st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::wstring LiveSceneSession::current_clock_hms_ms() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[24]{};
    std::swprintf(buf, std::size(buf), L"%02u:%02u:%02u.%03u", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return buf;
}

std::wstring LiveSceneSession::current_date_iso() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[16]{};
    std::swprintf(buf, std::size(buf), L"%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
    return buf;
}

std::wstring LiveSceneSession::relative_clock_hms(int seconds_ago) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    const int total = static_cast<int>(st.wHour) * 3600 + static_cast<int>(st.wMinute) * 60 + static_cast<int>(st.wSecond);
    const int t = ((total - seconds_ago) % 86400 + 86400) % 86400;
    wchar_t buf[16]{};
    std::swprintf(buf, std::size(buf), L"%02d:%02d:%02d", t / 3600, (t % 3600) / 60, t % 60);
    return buf;
}

std::wstring LiveSceneSession::format_lsn(std::uint64_t lsn) {
    wchar_t buf[24]{};
    std::swprintf(buf, std::size(buf), L"%02llX/%08llX",
                  static_cast<unsigned long long>((lsn >> 32) & 0xFFULL),
                  static_cast<unsigned long long>(lsn & 0xFFFFFFFFULL));
    return buf;
}

const live_detail::LiveEnvProfile& LiveSceneSession::env() const noexcept {
    return live_detail::get_env_profile(env_idx_);
}

std::wstring LiveSceneSession::cluster_name() const {
    return env().cluster;
}

std::wstring LiveSceneSession::host_fqdn() const {
    return env().fqdn;
}

void LiveSceneSession::push_console_line(std::wstring text, std::uint32_t color) {
    console_lines_.push_back(live_detail::ConsoleLine{std::move(text), color});
    while (console_lines_.size() > 140) console_lines_.pop_front();
    console_scroll_ = 0;
}

void LiveSceneSession::push_custom_log(std::wstring unit, std::wstring level, std::uint32_t color, std::wstring msg) {
    logs_.push_back(live_detail::LogLine{current_clock_hms_ms(), std::move(unit), std::move(level), color, std::move(msg)});
    while (logs_.size() > 96) logs_.pop_front();
}

float LiveSceneSession::next_rand01() noexcept {
    std::uint64_t x = rng_state_;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng_state_ = x;
    const std::uint64_t v = x * 0x2545F4914F6CDD1DULL;
    return static_cast<float>((v >> 40) & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

int LiveSceneSession::next_rand_int(int lo, int hi) noexcept {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(next_rand01() * static_cast<float>(hi - lo + 1));
}

bool LiveSceneSession::initialize(HWND hwnd, int phys_w, int phys_h,
                                  boss_key::LiveSceneKind scene, std::size_t monitor_index, int variant, int layout) {
    destroy();
    hwnd_ = hwnd;
    phys_w_ = std::max(320, phys_w);
    phys_h_ = std::max(240, phys_h);
    monitor_index_ = monitor_index;
    const UINT dpi = bosskey::ui::win::form_utils::query_monitor_dpi(
        MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), hwnd);
    dpi_scale_ = std::clamp(static_cast<float>(dpi) / 96.0f, 1.0f, 2.5f);
    if (static_cast<float>(phys_w_) / dpi_scale_ < 1180.0f) {
        dpi_scale_ = std::max(1.0f, static_cast<float>(phys_w_) / 1280.0f);
    }

    set_scene(scene, variant, layout);
    if (!ensure_d2d()) return false;
    // Warm up Direct2D shaders and DirectWrite glyph cache while the cover is still hidden
    // so the very first visible frame on panic activation renders in a few milliseconds.
    paint();
    return true;
}

void LiveSceneSession::destroy() noexcept {
    brushes_.clear();
    zones_.clear();
    target_.Reset();
    mono_xs_.Reset();
    mono_sm_.Reset();
    mono_md_.Reset();
    mono_bold_.Reset();
    ui_sm_.Reset();
    ui_bold_.Reset();
    dwrite_.Reset();
    d2d_.Reset();
    hwnd_ = nullptr;
}

void LiveSceneSession::set_scene(boss_key::LiveSceneKind scene, int variant, int layout) {
    scene_ = (scene == boss_key::LiveSceneKind::auto_cycle) ? boss_key::LiveSceneKind::tmux_sre : scene;
    variant_ = std::abs(variant);
    // Combine scene + variant + monitor so every activation has fresh cluster & subtle palette variation.
    const std::uint64_t mix = static_cast<std::uint64_t>(static_cast<int>(scene_)) * 7u +
                              static_cast<std::uint64_t>(variant_) * 3u +
                              static_cast<std::uint64_t>(monitor_index_);
    env_idx_ = static_cast<int>(mix % static_cast<std::uint64_t>(live_detail::kEnvProfileCount));
    palette_idx_ = static_cast<int>((variant_ + static_cast<int>(scene_) / 3) % live_detail::kPaletteCount);

    rng_state_ = 0x517CC1B727220A95ULL ^
                 (static_cast<std::uint64_t>(static_cast<int>(scene_)) * 0x9E3779B97F4A7C15ULL) ^
                 (static_cast<std::uint64_t>(monitor_index_ + 1) * 0xBF58476D1CE4E5B9ULL) ^
                 (static_cast<std::uint64_t>(variant_ + 1) * 0x94D049BB133111EBULL) ^
                 (GetTickCount64() << 3);
    if (rng_state_ == 0) rng_state_ = 0xDEADBEEFCAFEBABEULL;
    reset_simulation_data();
    change_layout(layout >= 0 && layout < 6 ? layout : std::min(5, next_rand_int(0, 5)));
}

void LiveSceneSession::resize(int phys_w, int phys_h) noexcept {
    phys_w_ = std::max(320, phys_w);
    phys_h_ = std::max(240, phys_h);
    if (target_) {
        (void)target_->Resize(D2D1::SizeU(static_cast<UINT32>(phys_w_), static_cast<UINT32>(phys_h_)));
    }
}

bool LiveSceneSession::ensure_d2d() {
    if (!hwnd_) return false;
    if (!d2d_) {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf()))) {
            return false;
        }
    }
    if (!dwrite_) {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
            return false;
        }
    }
    if (dwrite_ && !mono_sm_) {
        auto mk = [&](const wchar_t* face, DWRITE_FONT_WEIGHT w, float sz,
                      Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
            if (FAILED(dwrite_->CreateTextFormat(face, nullptr, w,
                    DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sz, L"en-US",
                    out.GetAddressOf()))) {
                (void)dwrite_->CreateTextFormat(L"Consolas", nullptr, w,
                    DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sz, L"en-US",
                    out.GetAddressOf());
            }
            if (out) {
                out->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                Microsoft::WRL::ComPtr<IDWriteInlineObject> ell;
                if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(out.Get(), ell.GetAddressOf()))) {
                    const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                    out->SetTrimming(&trim, ell.Get());
                }
            }
        };
        mk(L"Cascadia Mono", DWRITE_FONT_WEIGHT_NORMAL, 10.0f, mono_xs_);
        mk(L"Cascadia Mono", DWRITE_FONT_WEIGHT_NORMAL, 11.0f, mono_sm_);
        mk(L"Cascadia Mono", DWRITE_FONT_WEIGHT_NORMAL, 12.0f, mono_md_);
        mk(L"Cascadia Mono", DWRITE_FONT_WEIGHT_SEMI_BOLD, 11.0f, mono_bold_);
        mk(L"Segoe UI", DWRITE_FONT_WEIGHT_NORMAL, 11.5f, ui_sm_);
        mk(L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, 11.5f, ui_bold_);
    }
    if (d2d_ && !target_) {
        // Prefer CPU/WARP software Direct2D so the live decoy cover uses 0 bytes of GPU VRAM
        // and never stalls on WDDM paging or DXGI swapchain teardown when a heavy 3D game is frozen.
        const auto sw_props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
            96.0f * dpi_scale_, 96.0f * dpi_scale_);
        const auto hwnd_props = D2D1::HwndRenderTargetProperties(
            hwnd_,
            D2D1::SizeU(static_cast<UINT32>(phys_w_), static_cast<UINT32>(phys_h_)),
            D2D1_PRESENT_OPTIONS_IMMEDIATELY);
        if (FAILED(d2d_->CreateHwndRenderTarget(sw_props, hwnd_props, target_.GetAddressOf()))) {
            const auto fallback_props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
                96.0f * dpi_scale_, 96.0f * dpi_scale_);
            if (FAILED(d2d_->CreateHwndRenderTarget(fallback_props, hwnd_props, target_.GetAddressOf()))) {
                return false;
            }
        }
        target_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }
    return target_ != nullptr;
}

void LiveSceneSession::build_flamegraph_nodes() {
    flame_profile_ = (variant_ + env_idx_) % 3;
    const int samples = 44200 + (variant_ % 7) * 1420 + env_idx_ * 310;
    wchar_t root_lbl[96]{};
    std::swprintf(root_lbl, std::size(root_lbl), L"all (100.00%%, %d,%03d samples @ 999Hz)", samples / 1000, samples % 1000);

    if (flame_profile_ == 1) {
        // Profile 1: PostgreSQL HashJoin + WAL heavy workload
        flame_nodes_ = {
            {0, 0.00f, 1.00f, root_lbl, 100.0f, 0xB84A27u},
            {1, 0.00f, 0.48f, L"postgres::ExecProcNode (48.0%)", 48.0f, 0xCC7A24u},
            {1, 0.48f, 0.76f, L"envoy::worker_thread (28.0%)", 28.0f, 0xC9562Au},
            {1, 0.76f, 0.92f, L"[kernel] entry_SYSCALL_64 (16.0%)", 16.0f, 0xB53626u},
            {1, 0.92f, 1.00f, L"kworker/u48 zfs_zio (8.0%)", 8.0f, 0x9C4422u},

            {2, 0.00f, 0.25f, L"ExecHashJoin -> ExecScan (25.0%)", 25.0f, 0xD98D26u},
            {2, 0.25f, 0.39f, L"ReadBufferExtended -> mdread (14.0%)", 14.0f, 0xDD7526u},
            {2, 0.39f, 0.48f, L"XLogInsertRecord (9.0%)", 9.0f, 0xC49A28u},
            {2, 0.48f, 0.64f, L"ssl_do_handshake / BoringSSL (16.0%)", 16.0f, 0xD96B27u},
            {2, 0.64f, 0.76f, L"nghttp2_session_mem_recv (12.0%)", 12.0f, 0xD48A28u},
            {2, 0.76f, 0.85f, L"tcp_sendmsg_locked -> ip_output (9.0%)", 9.0f, 0xC43E29u},
            {2, 0.85f, 0.92f, L"__x64_sys_io_uring_enter (7.0%)", 7.0f, 0xCF4B2Au},
            {2, 0.92f, 1.00f, L"zio_compress_data -> lz4 (8.0%)", 8.0f, 0xB55726u},

            {3, 0.00f, 0.14f, L"ExecHashGetHashValue (14.0%)", 14.0f, 0xE3A639u},
            {3, 0.14f, 0.25f, L"heap_hot_search_buffer (11.0%)", 11.0f, 0xE8B23Cu},
            {3, 0.25f, 0.39f, L"ext4_file_read_iter -> nvme_rq (14.0%)", 14.0f, 0xE58734u},
            {3, 0.39f, 0.48f, L"pg_comp_crc32c_sse42 (9.0%)", 9.0f, 0xD9AC38u},
            {3, 0.48f, 0.58f, L"aesni_gcm_encrypt_avx512 (10.0%)", 10.0f, 0xE68132u},
            {3, 0.58f, 0.64f, L"x25519_scalar_mult_adx (6.0%)", 6.0f, 0xEB9538u},
            {3, 0.64f, 0.76f, L"hpack_decode_headers (12.0%)", 12.0f, 0xE0A334u},
            {3, 0.76f, 0.85f, L"__dev_queue_xmit -> mlx5e_xmit (9.0%)", 9.0f, 0xD94E32u},
            {3, 0.85f, 0.92f, L"io_submit_sqes -> blk_mq (7.0%)", 7.0f, 0xE05E36u},
            {3, 0.92f, 1.00f, L"abd_iterate_func2 -> sha256 (8.0%)", 8.0f, 0xC9692Eu},

            {4, 0.00f, 0.14f, L"pg_detoast_datum_packed (14.0%)", 14.0f, 0xECBA4Au},
            {4, 0.25f, 0.35f, L"nvme_setup_cmd -> dma_map_sg (10.0%)", 10.0f, 0xED9A48u},
            {4, 0.48f, 0.58f, L"vpaes_ctr32_encrypt_blocks (10.0%)", 10.0f, 0xF0A14Du},
            {4, 0.64f, 0.72f, L"absl::flat_hash_map::find (8.0%)", 8.0f, 0xEFC050u},
            {4, 0.76f, 0.83f, L"mlx5e_sq_xmit_wqe (7.0%)", 7.0f, 0xE56A45u},
            {4, 0.85f, 0.92f, L"nvme_poll_cq -> blk_mq_end (7.0%)", 7.0f, 0xE8764Au},
        };
        return;
    }
    if (flame_profile_ == 2) {
        // Profile 2: Kernel network / XDP / ZFS IO heavy
        flame_nodes_ = {
            {0, 0.00f, 1.00f, root_lbl, 100.0f, 0xB84A27u},
            {1, 0.00f, 0.34f, L"[kernel] entry_SYSCALL_64 (34.0%)", 34.0f, 0xB53626u},
            {1, 0.34f, 0.64f, L"envoy::worker_thread (30.0%)", 30.0f, 0xC9562Au},
            {1, 0.64f, 0.84f, L"postgres::ExecProcNode (20.0%)", 20.0f, 0xCC7A24u},
            {1, 0.84f, 1.00f, L"kworker/u48 zfs_zio (16.0%)", 16.0f, 0x9C4422u},

            {2, 0.00f, 0.20f, L"tcp_sendmsg_locked -> ip_output (20.0%)", 20.0f, 0xC43E29u},
            {2, 0.20f, 0.34f, L"__x64_sys_io_uring_enter (14.0%)", 14.0f, 0xCF4B2Au},
            {2, 0.34f, 0.52f, L"ssl_do_handshake / BoringSSL (18.0%)", 18.0f, 0xD96B27u},
            {2, 0.52f, 0.64f, L"nghttp2_session_mem_recv (12.0%)", 12.0f, 0xD48A28u},
            {2, 0.64f, 0.76f, L"ExecHashJoin -> ExecScan (12.0%)", 12.0f, 0xD98D26u},
            {2, 0.76f, 0.84f, L"ReadBufferExtended -> mdread (8.0%)", 8.0f, 0xDD7526u},
            {2, 0.84f, 1.00f, L"zio_compress_data -> lz4 (16.0%)", 16.0f, 0xB55726u},

            {3, 0.00f, 0.20f, L"__dev_queue_xmit -> mlx5e_xmit (20.0%)", 20.0f, 0xD94E32u},
            {3, 0.20f, 0.34f, L"io_submit_sqes -> blk_mq (14.0%)", 14.0f, 0xE05E36u},
            {3, 0.34f, 0.46f, L"aesni_gcm_encrypt_avx512 (12.0%)", 12.0f, 0xE68132u},
            {3, 0.46f, 0.52f, L"x25519_scalar_mult_adx (6.0%)", 6.0f, 0xEB9538u},
            {3, 0.52f, 0.64f, L"hpack_decode_headers (12.0%)", 12.0f, 0xE0A334u},
            {3, 0.64f, 0.76f, L"ExecHashGetHashValue (12.0%)", 12.0f, 0xE3A639u},
            {3, 0.76f, 0.84f, L"ext4_file_read_iter -> nvme_rq (8.0%)", 8.0f, 0xE58734u},
            {3, 0.84f, 1.00f, L"abd_iterate_func2 -> sha256 (16.0%)", 16.0f, 0xC9692Eu},

            {4, 0.00f, 0.14f, L"mlx5e_sq_xmit_wqe (14.0%)", 14.0f, 0xE56A45u},
            {4, 0.20f, 0.34f, L"nvme_poll_cq -> blk_mq_end (14.0%)", 14.0f, 0xE8764Au},
            {4, 0.34f, 0.46f, L"vpaes_ctr32_encrypt_blocks (12.0%)", 12.0f, 0xF0A14Du},
            {4, 0.64f, 0.74f, L"pg_detoast_datum_packed (10.0%)", 10.0f, 0xECBA4Au},
            {4, 0.84f, 0.95f, L"sha256_transform_avx2 (11.0%)", 11.0f, 0xED9A48u},
        };
        return;
    }

    // Profile 0: Envoy TLS / gRPC edge heavy
    flame_nodes_ = {
        {0, 0.00f, 1.00f, root_lbl, 100.0f, 0xB84A27u},

        {1, 0.00f, 0.42f, L"envoy::worker_thread (42.1%)", 42.1f, 0xC9562Au},
        {1, 0.42f, 0.73f, L"postgres::ExecProcNode (31.0%)", 31.0f, 0xCC7A24u},
        {1, 0.73f, 0.91f, L"[kernel] entry_SYSCALL_64 (18.2%)", 18.2f, 0xB53626u},
        {1, 0.91f, 1.00f, L"kworker/u48 zfs_zio (8.7%)", 8.7f, 0x9C4422u},

        {2, 0.00f, 0.24f, L"ssl_do_handshake / BoringSSL (24.0%)", 24.0f, 0xD96B27u},
        {2, 0.24f, 0.36f, L"nghttp2_session_mem_recv (12.1%)", 12.1f, 0xD48A28u},
        {2, 0.36f, 0.42f, L"epoll_wait -> event_loop (6.0%)", 6.0f, 0xC9442Cu},
        {2, 0.42f, 0.58f, L"ExecHashJoin -> ExecScan (16.0%)", 16.0f, 0xD98D26u},
        {2, 0.58f, 0.68f, L"ReadBufferExtended -> mdread (10.2%)", 10.2f, 0xDD7526u},
        {2, 0.68f, 0.73f, L"XLogInsertRecord (4.8%)", 4.8f, 0xC49A28u},
        {2, 0.73f, 0.83f, L"tcp_sendmsg_locked -> ip_output (10.1%)", 10.1f, 0xC43E29u},
        {2, 0.83f, 0.91f, L"__x64_sys_io_uring_enter (8.1%)", 8.1f, 0xCF4B2Au},
        {2, 0.91f, 1.00f, L"zio_compress_data -> lz4 (8.7%)", 8.7f, 0xB55726u},

        {3, 0.00f, 0.14f, L"aesni_gcm_encrypt_avx512 (14.2%)", 14.2f, 0xE68132u},
        {3, 0.14f, 0.24f, L"x25519_scalar_mult_adx (9.8%)", 9.8f, 0xEB9538u},
        {3, 0.24f, 0.36f, L"hpack_decode_headers (12.1%)", 12.1f, 0xE0A334u},
        {3, 0.36f, 0.42f, L"do_epoll_wait (6.0%)", 6.0f, 0xDB5735u},
        {3, 0.42f, 0.51f, L"ExecHashGetHashValue (9.1%)", 9.1f, 0xE3A639u},
        {3, 0.51f, 0.58f, L"heap_hot_search_buffer (6.9%)", 6.9f, 0xE8B23Cu},
        {3, 0.58f, 0.68f, L"ext4_file_read_iter -> nvme_rq (10.2%)", 10.2f, 0xE58734u},
        {3, 0.68f, 0.73f, L"pg_comp_crc32c_sse42 (4.8%)", 4.8f, 0xD9AC38u},
        {3, 0.73f, 0.83f, L"__dev_queue_xmit -> mlx5e_xmit (10.1%)", 10.1f, 0xD94E32u},
        {3, 0.83f, 0.91f, L"io_submit_sqes -> blk_mq (8.1%)", 8.1f, 0xE05E36u},
        {3, 0.91f, 1.00f, L"abd_iterate_func2 -> sha256 (8.7%)", 8.7f, 0xC9692Eu},

        {4, 0.00f, 0.09f, L"vpaes_ctr32_encrypt_blocks (9.1%)", 9.1f, 0xF0A14Du},
        {4, 0.09f, 0.14f, L"gcm_ghash_avx (5.1%)", 5.1f, 0xED9645u},
        {4, 0.14f, 0.24f, L"fe25519_mul_asm (9.8%)", 9.8f, 0xEAB24Au},
        {4, 0.24f, 0.31f, L"absl::flat_hash_map::find (7.0%)", 7.0f, 0xEFC050u},
        {4, 0.42f, 0.51f, L"pg_detoast_datum_packed (9.1%)", 9.1f, 0xECBA4Au},
        {4, 0.58f, 0.65f, L"nvme_setup_cmd -> dma_map_sg (6.8%)", 6.8f, 0xED9A48u},
        {4, 0.73f, 0.80f, L"mlx5e_sq_xmit_wqe (7.2%)", 7.2f, 0xE56A45u},
        {4, 0.83f, 0.91f, L"nvme_poll_cq -> blk_mq_end (8.1%)", 8.1f, 0xE8764Au},
    };
}

void LiveSceneSession::reset_simulation_data() {
    const int previous_layout = desk_.layout;
    desk_ = {};
    change_layout(previous_layout);
    elapsed_ = 0.0f;
    active_pane_ = 0;
    active_tab_ = 0;
    selected_node_ = 0;
    sort_mode_ = 0;
    selected_row_ = {0, 0, 0, 0};
    scroll_offset_ = {0, 0, 0, 0};
    tree_expanded_ = {true, true, true, true, false, false};
    paused_ = false;
    console_open_ = false;
    flame_zoom_depth_ = 0;
    flame_zoom_x0_ = 0.0f;
    flame_zoom_x1_ = 1.0f;
    argocd_syncing_ = false;
    argocd_sync_pct_ = 100.0f;
    argocd_rev_ = 4820 + variant_ * 7;
    dns_zone_serial_ = 2026120901u + static_cast<std::uint32_t>(variant_ % 18);
    tf_running_ = false;
    tf_applied_once_ = false;
    tf_apply_pct_ = 74.0f;
    vault_key_ver_ = 14 + (variant_ % 5);
    vault_leases_ = 1780 + next_rand_int(0, 420);
    xdp_drop_pkts_ = 482910412ULL + static_cast<std::uint64_t>(variant_) * 1948120ULL;
    xdp_pass_pkts_ = 918204112ULL + static_cast<std::uint64_t>(variant_) * 4182910ULL;
    xdp_show_map_dump_ = false;
    otel_trace_idx_ = variant_ % 4;
    wal_lsn_ = 0x4A91F84C00ULL + static_cast<std::uint64_t>(variant_) * 0x18400ULL;
    pdu_kw_a_ = 4.45f + next_rand01() * 0.45f;
    pdu_kw_b_ = 4.30f + next_rand01() * 0.45f;
    action_banner_.clear();
    action_banner_ttl_ = 0.0f;
    pulse_ = {};
    live_op_ = {};
    editor_ = {};
    workspace_bar_input_.clear();
    workspace_bar_focused_ = false;
    workspace_sort_mode_ = 0;
    for (int i = 0; i < 24; ++i) kanban_stage_[static_cast<std::size_t>(i)] = i % 4;
    merge_resolved_.fill(false);
    workspace_activity_.clear();
    postman_req_seq_ = 0;
    postman_last_url_.clear();
    net_packet_phase_ = 0.0f;
    xdp_selected_stage_ = -1;
    xdp_selected_queue_ = -1;
    xdp_blocked_cidrs_.clear();
    pve_tasks_.clear();
    pane_rects_ = {};
    active_filter_.clear();
    cmd_input_.clear();
    cmd_template_.clear();
    cmd_template_pos_ = 0;
    cmd_cursor_from_end_ = 0;
    reports_.clear();
    pending_report_.clear();
    report_delay_ = 0;
    cmd_deck_.clear();
    cmd_deck_pos_ = 0;
    cmd_history_.clear();
    cmd_history_pos_ = -1;
    bgp_flapping_ = false;
    bgp_flap_timer_ = 0.0f;
    xdp_attack_boost_ = 0.0f;
    fan_boost_rpm_ = 0.0f;
    otel_trace_seq_ = 1;

    using namespace live_detail;
    zones_.clear();
    if (const auto* ws = workspaces::lookup(scene_)) {
        workspace_time_ = 0;
        workspace_frame_ = 0;
        active_tab_ = 0;
        selected_row_[0] = variant_ % 8;
        console_lines_.clear();
        cli_history_.clear();
        // Seed the terminal with a real report from the same object as the view.
        auto query = quick_console_command();
        if (query.find(L'{') != std::wstring::npos) {
            ensure_reports();
            query = reports_[selected_row_[0] % 4 * 12 + 2];
        }
        push_console_line(console_prompt() + query, ws->profile.accent);
        (void)run_report(query);
        flush_report(64);
        // Seeding the initial console preview must leave the scene idle (no active pulse/banner).
        pulse_ = {};
        live_op_ = {};
        action_banner_.clear();
        action_banner_ttl_ = 0.0f;
        workspace_activity_.clear();
        return;
    }
    procs_ = {
        {4182,  L"envoy",    L"3.81G", 68.4f,  3.0f, L"/usr/bin/envoy -c /etc/envoy/edge-v3.yaml --concurrency 16"},
        {1842,  L"postgres", L"31.4G", 54.2f, 24.5f, L"postgres: 16/main: writer / walsender"},
        {2184,  L"root",     L"1.42G", 29.8f,  1.1f, L"/usr/bin/kubelet --config=/var/lib/kubelet/config.yaml"},
        {4410,  L"ceph",     L"12.8G", 24.1f, 10.0f, L"/usr/bin/ceph-osd -f --cluster ceph --id 14"},
        {2904,  L"prom",     L"18.2G", 19.7f, 14.2f, L"/bin/prometheus --storage.tsdb.retention.time=30d"},
        {1104,  L"etcd",     L"4.19G", 15.4f,  3.3f, L"/usr/local/bin/etcd --name=etcd-01 --quota-backend-bytes=8G"},
        {3109,  L"coredns",  L"412M",  11.2f,  0.3f, L"/coredns -conf /etc/coredns/Corefile"},
        {892,   L"bird",     L"284M",   8.6f,  0.2f, L"/usr/sbin/bird -f -c /etc/bird/bird.conf"},
        {5120,  L"kafka",    L"16.4G",  7.9f, 12.8f, L"java -Xms16G -Xmx16G kafka.Kafka server.properties"},
        {712,   L"root",     L"640M",   5.1f,  0.5f, L"/usr/bin/suricata -c /etc/suricata/suricata.yaml --af-packet"},
        {1302,  L"root",     L"0",      4.4f,  0.0f, L"[z_wr_iss_h / zfs_zio_write_issue]"},
        {9412,  L"sshd",     L"28M",    1.2f,  0.1f, L"sshd: ops@pts/2 [priv]"},
    };
    pods_ = {
        {L"ingress",    L"envoy-edge-7d9f8c-x4k2p",     L"2/2", L"Running",          kGreen, 0, L"840m/1.9G", L".1.14", L"w-04"},
        {L"ingress",    L"envoy-edge-7d9f8c-m9q1z",     L"2/2", L"Running",          kGreen, 0, L"790m/1.8G", L".2.19", L"w-07"},
        {L"prod-core",  L"ledger-engine-6b4d9-k2l8v",   L"1/1", L"Running",          kGreen, 0, L"1.4c/4.2G", L".4.88", L"w-11"},
        {L"prod-core",  L"settlement-worker-8f7a-9p2w", L"1/1", L"Running",          kGreen, 1, L"610m/2.4G", L".4.91", L"w-12"},
        {L"prod-core",  L"auth-grpc-v3-5c9b2-r7t4n",    L"1/2", L"CrashLoopBackOff", kRed,   7, L"120m/380M", L".5.42", L"w-15"},
        {L"data-ops",   L"patroni-pg16-0",              L"2/2", L"Running",          kGreen, 0, L"2.1c/28G",  L".8.11", L"w-01"},
        {L"data-ops",   L"patroni-pg16-1",              L"2/2", L"Running",          kGreen, 0, L"1.7c/26G",  L".8.12", L"w-02"},
        {L"data-ops",   L"kafka-broker-2",              L"1/1", L"Running",          kGreen, 0, L"940m/12G",  L".9.22", L"w-05"},
        {L"monitoring", L"prometheus-k8s-0",            L"3/3", L"Running",          kGreen, 0, L"1.1c/18G",  L".6.10", L"w-08"},
        {L"monitoring", L"thanos-querier-5f8d-b4c1",    L"1/1", L"Running",          kGreen, 0, L"310m/1.1G", L".6.14", L"w-09"},
        {L"security",   L"falco-ebpf-ds-9x7k2",         L"1/1", L"Running",          kGreen, 0, L"240m/512M", L".3.5",  L"w-03"},
        {L"kube-sys",   L"coredns-76f75df574-4j9kp",    L"1/1", L"Running",          kGreen, 0, L"95m/190M",  L".0.53", L"w-01"},
        {L"prod-core",  L"risk-scorer-batch-28419",     L"0/1", L"Init:0/2",         kAmber, 0, L"45m/128M",  L".5.99", L"w-18"},
    };
    alerts_ = {
        {L"FIRING",   kRed,       L"HighTailLatencyP99",       L"svc=auth-grpc-v3 p99=62.4ms > 50ms (4m)"},
        {L"FIRING",   kAmber,     L"EtcdSlowApplyDuration",    L"instance=etcd-01 wal_fsync=118ms term=412"},
        {L"PENDING",  kAmber,     L"RxRingBufferDropsWarning", L"node=worker-14 dev=eth0 rx_missed=0.04%"},
        {L"RESOLVED", kGreen,     L"CephPGDegradedTransient",  L"pool=rbd-prod pg=14.3f recovered in 38s"},
        {L"SILENCED", kTextMuted, L"ZfsScrubScheduled",        L"pool=nvme-r10 maint_id=CHG-4921"},
    };
    nft_rules_ = {
        {104, L"prerouting", L"DROP",     kRed,   248120ULL, 118400200ULL, L"ip saddr @threat_feed_v4 ct state new counter comment \"ET-PRO blocklist\""},
        {108, L"prerouting", L"DROP",     kRed,   194022ULL,  61240800ULL, L"tcp flags & (fin|syn|rst|ack) == syn limit rate over 4000/second burst 8000"},
        {112, L"prerouting", L"SYNPROXY", kCyan,  892410ULL, 342100400ULL, L"tcp dport { 80, 443, 8443 } ct state invalid,untracked synproxy mss 1460 wscale 7"},
        {119, L"input",      L"ACCEPT",   kGreen, 512090ULL, 488201000ULL, L"iifname \"eth0\" udp dport 51820 ip saddr @wg_peers counter comment \"WireGuard\""},
        {124, L"input",      L"DROP",     kRed,   114209ULL,  12480900ULL, L"tcp dport 22 ip saddr != @bastion_cidrs log prefix \"[SSH-DROP] \" counter"},
        {131, L"forward",    L"ACCEPT",   kGreen, 941020ULL, 812400200ULL, L"iifname \"vlan240\" oifname \"vlan310\" tcp dport { 5432, 9092 } ct state established"},
        {138, L"forward",    L"DROP",     kAmber,  48210ULL,   4910200ULL, L"ip6 saddr @bogon_v6 counter comment \"RFC6890 strict uRPF\""},
        {142, L"output",     L"ACCEPT",   kSky,   319402ULL,  94120400ULL, L"tcp dport 179 ip daddr @bgp_peers meta priority set 0:6 comment \"BGP CS6\""},
    };
    certs_ = {
        {L"4a:91:f8:22:0c:14", L"envoy-edge.ingress.svc",     L"EC-P384", L"18h 42m", L"VALID",    kGreen, L"9E:4B:1C:88:41:0A:F2:77:D1:3E:09:4A:C8:55:19:02"},
        {L"4a:91:f8:21:b9:02", L"ledger-engine.prod-core",    L"EC-P384", L"11h 15m", L"VALID",    kGreen, L"2F:8A:91:40:C3:11:7E:5B:04:AA:82:19:FF:01:4C:33"},
        {L"4a:91:f8:19:77:e1", L"patroni-pg16.data-ops",      L"RSA4096", L"6d 04h",  L"VALID",    kGreen, L"7C:12:A9:F0:33:8E:41:B2:99:05:1E:77:64:2A:D1:08"},
        {L"4a:91:f8:14:3c:a8", L"kafka-broker-mtls.data-ops", L"EC-P256", L"2h 08m",  L"RENEWING", kAmber, L"A1:33:09:C4:88:21:FE:10:67:B3:42:9E:11:0A:5D:77"},
        {L"4a:91:f8:09:55:11", L"vault-raft-peer-02.internal",L"EC-P384", L"29d 14h", L"VALID",    kGreen, L"55:90:E2:1F:4B:C7:08:3A:91:D4:6E:22:80:4F:11:9A"},
        {L"4a:91:f8:04:12:9f", L"spiffe://prod/ns/sec/wazuh", L"Ed25519", L"14h 51m", L"VALID",    kCyan,  L"C0:77:18:2B:9E:44:A1:05:3F:88:D2:61:19:4C:E0:2A"},
        {L"4a:91:f7:e9:88:04", L"legacy-api-gw.dmz.internal", L"RSA2048", L"EXPIRED", L"REVOKED",  kRed,   L"11:04:8F:22:7A:9C:33:E1:50:4B:18:6D:92:FA:00:1E"},
        {L"4a:91:f8:22:f4:80", L"argocd-repo-server.gitops",  L"EC-P384", L"22h 10m", L"VALID",    kGreen, L"6B:2E:44:81:9A:0F:C3:72:14:55:E8:39:01:7D:B2:4C"},
    };
    sql_queries_ = {
        {14892, L"ledger_rw", L"active",  L"IO:DataFileRead",   42.8f, L"SELECT account_id, SUM(delta) FROM ledger.postings WHERE period=$1 GROUP BY 1",
         L"HashAggregate (cost=1842.10..1892.40 rows=4820) (actual time=38.12..41.94)",
         L"  -> Parallel Index Only Scan using idx_postings_period_acct (shared hit=14820 read=42)"},
        {14904, L"settle_svc",L"active",  L"LWLock:WALWrite",   18.4f, L"INSERT INTO finance.journal_entries (batch_id, debit, credit) VALUES ($1,$2,$3)",
         L"ModifyTable on finance.journal_entries (cost=0.00..12.40 rows=250) (actual 16.8ms)",
         L"  -> Values Scan on *VALUES*  WAL records=250 bytes=94200 fpi=4"},
        {14911, L"risk_ro",   L"active",  L"CPU / ExecHash",    89.2f, L"WITH agg AS (SELECT entity_id, max(ts) FROM risk.exposures GROUP BY 1) SELECT *",
         L"Hash Join (cost=4120.00..9412.80 rows=18240) (actual time=74.20..88.91)",
         L"  -> Bitmap Heap Scan on risk.exposures (Heap Blocks: exact=4120 lossy=0)"},
        {14928, L"replicator",L"active",  L"IPC:WalSender",      1.2f, L"START_REPLICATION SLOT \"pg_eu_02_slot\" 4A/91000000 TIMELINE 4",
         L"Walsender streaming protocol (sync_state=sync, flush_lsn=4A/91F84C00)",
         L"  -> Physical slot active=true restart_lsn=4A/91F00000 confirmed_flush=4A/91F84C00"},
        {14940, L"autovacuum",L"active",  L"IO:BufFileWrite",  312.5f, L"autovacuum: VACUUM ANALYZE finance.settlement_lines (prevent wraparound)",
         L"Heap vacuum phase: scanning heap pages 184200/240000 (76.7%, dead_tuples=14820)",
         L"  -> Index vacuuming deferred; cost_limit=2000 buffer_usage=16MB"},
        {14955, L"api_gw",    L"idle_tx", L"Client:ClientRead",  6.1f, L"UPDATE sessions.tokens SET last_seen=now() WHERE token_hash=$1 RETURNING uid",
         L"Update on sessions.tokens (cost=0.43..8.45 rows=1) (actual time=0.24..0.28)",
         L"  -> Index Scan using tokens_hash_uidx (shared hit=5, HOT update=true)"},
        {14968, L"prom_exp",  L"active",  L"CPU",                2.4f, L"SELECT datname, numbackends, xact_commit, blks_hit FROM pg_stat_database",
         L"Function Scan on pg_stat_get_db_numbackends (cost=0.00..1.20 rows=6) (actual 1.8ms)",
         L"  -> PgStat shared memory snapshot read (0 disk buffers)"},
    };
    sel_entries_ = {
        L"01e1 | " + relative_clock_hms(6840) + L" | Power Supply #0x71 | Fully Redundant | Asserted",
        L"01e2 | " + relative_clock_hms(5420) + L" | Temperature #0x04  | Upper Non-crit  | Deasserted",
        L"01e3 | " + relative_clock_hms(4110) + L" | Memory #0x32       | Correctable ECC | DIMM_A4 (0x01)",
        L"01e4 | " + relative_clock_hms(2940) + L" | Fan #0x11          | Transition to OK| 6840 RPM",
        L"01e5 | " + relative_clock_hms(1820) + L" | System Boot #0x01  | Initiated by SW | BIOS 2.4.1",
        L"01e6 | " + relative_clock_hms(920)  + L" | Watchdog2 #0x23    | Timer Stopped   | systemd",
        L"01e7 | " + relative_clock_hms(240)  + L" | OEM Record #0xc0   | NVMe PCIe Gen4  | Link Active",
    };
    tf_plan_lines_ = {
        L"  # module.eks_prod.aws_eks_node_group.compute_v4 will be updated in-place",
        L"  ~ resource \"aws_eks_node_group\" \"compute_v4\" {",
        L"      id            = \"prod-eu-central:compute-v4-c7i\"",
        L"      ~ scaling_config {",
        L"          ~ desired_size = 12 -> 16",
        L"            max_size     = 24",
        L"        }",
        L"    }",
        L"  # module.waf_v2.aws_wafv2_ip_set.threat_feed_v4 will be updated in-place",
        L"  ~ resource \"aws_wafv2_ip_set\" \"threat_feed_v4\" {",
        L"      ~ addresses = [",
        L"          + \"45.142.212.0/24\",",
        L"          + \"194.26.135.0/24\",",
        L"          - \"198.51.100.42/32\",",
        L"        ]",
        L"    }",
        L"  # module.envoy_alb.kubernetes_network_policy.zero_trust_ingress will be created",
        L"  + resource \"kubernetes_network_policy\" \"zero_trust_ingress\" { policy_types = [\"Ingress\", \"Egress\"] }",
        L"Plan: 3 to add, 4 to change, 0 to destroy.   [Saved to: tfplan.bin]",
    };

    for (float& c : cpu_cores_) c = 14.0f + next_rand01() * 62.0f;
    for (std::size_t i = 0; i < osd_temps_.size(); ++i) {
        osd_temps_[i] = 34.0f + next_rand01() * 16.0f + (i == 11 ? 9.0f : 0.0f);
        osd_iops_[i] = 8.0f + next_rand01() * 34.0f;
    }
    for (std::size_t i = 0; i < dns_qps_.size(); ++i) {
        dns_qps_[i] = 18.0f + next_rand01() * 64.0f;
        dns_rtts_[i] = 1.2f + next_rand01() * 16.0f;
    }
    for (std::size_t i = 0; i < host_deploy_pct_.size(); ++i) {
        host_deploy_pct_[i] = (i < 16) ? 100.0f : (35.0f + next_rand01() * 55.0f);
    }
    for (float& q : rss_queues_) q = 22.0f + next_rand01() * 66.0f;
    for (std::size_t i = 0; i < rack_temps_.size(); ++i) {
        rack_temps_[i] = 24.0f + next_rand01() * 24.0f + (i == 5 ? 14.0f : 0.0f);
    }

    const bool grafana = scene_ == boss_key::LiveSceneKind::noc_grafana;
    constexpr std::size_t grafana_samples = kGrafanaSpanMinutes.back() * 60 / kGrafanaSampleSeconds + 1;
    grafana_sample_elapsed_ = 0.0f;
    auto init_series = [&](std::vector<float>& vec, float base, float spread, float lo, float hi) {
        const bool include_history = grafana && &vec != &series_siem_;
        vec.assign(include_history ? grafana_samples : 90, base);
        const float reversion = include_history ? 0.045f : 0.0f;
        float v = base;
        for (float& x : vec) {
            v = std::clamp(v + (next_rand01() - 0.485f) * spread + (base - v) * reversion, lo, hi);
            x = v;
        }
    };
    init_series(series_cpu_, 42.0f + static_cast<float>(variant_ % 4) * 5.0f, 7.5f, 12.0f, 92.0f);
    init_series(series_mem_, 64.0f + static_cast<float>(variant_ % 3) * 4.0f, 2.2f, 45.0f, 89.0f);
    init_series(series_net_rx_, 4.4f, 1.2f, 0.8f, 9.6f);
    init_series(series_net_tx_, 3.0f, 1.0f, 0.5f, 8.2f);
    init_series(series_lat_p99_, 17.5f, 5.5f, 4.0f, 64.0f);
    init_series(series_lat_p50_, 3.1f, 0.9f, 1.1f, 11.0f);
    init_series(series_iops_, 46.0f, 10.0f, 14.0f, 95.0f);
    init_series(series_err_, 0.11f, 0.08f, 0.01f, 0.85f);
    init_series(series_siem_, 22.0f, 16.0f, 4.0f, 88.0f);

    for (float& nl : node_loads_) nl = 16.0f + next_rand01() * 68.0f;
    for (std::size_t i = 0; i < nft_packets_.size(); ++i) {
        nft_packets_[i] = 140000ULL + static_cast<std::uint64_t>(next_rand_int(1000, 950000));
        nft_bytes_[i] = nft_packets_[i] * static_cast<std::uint64_t>(next_rand_int(180, 1240));
    }
    for (float& kl : kafka_lags_) kl = 35.0f + next_rand01() * 580.0f;

    logs_.clear();
    for (int i = 0; i < 32; ++i) push_live_log();

    packets_.clear();
    next_pkt_num_ = 14800 + static_cast<std::uint32_t>(variant_ * 317);
    for (int i = 0; i < 52; ++i) push_live_packet();

    ids_events_.clear();
    for (int i = 0; i < 32; ++i) push_live_ids_event();

    cli_history_.clear();
    console_lines_.clear();
    console_scroll_ = 0;
    const auto preview = quick_console_command();
    const auto prompt = console_prompt() + preview;
    push_console_line(prompt, console_profile().accent);
    cli_history_.push_back(prompt);
    auto lower_preview = preview;
    for (wchar_t& ch : lower_preview) ch = static_cast<wchar_t>(std::towlower(ch));
    (void)try_emit_rich_context_output(lower_preview);

    build_flamegraph_nodes();
}

void LiveSceneSession::push_live_log() {
    using namespace live_detail;
    struct SampleLog {
        const wchar_t* unit;
        const wchar_t* level;
        std::uint32_t color;
        const wchar_t* msg;
    };
    static constexpr SampleLog kJournal[] = {
        {L"systemd[1]",       L"INFO", kGreen,  L"Started session-4821.scope of user svc-deploy."},
        {L"kernel",           L"WARN", kAmber,  L"mlx5_core 0000:3b:00.0 eth0: RX ring saturation 81%, adaptive IRQ coalescing active"},
        {L"kubelet[2184]",    L"INFO", kSky,    L"SyncLoop (PLEG): pod/ingress-envoy-7d9f8c-x4k2p container ready (14ms)"},
        {L"sshd[9412]",       L"WARN", kAmber,  L"Disconnected from authenticating user root 45.142.212.61 port 51924 [preauth]"},
        {L"patroni[1842]",    L"INFO", kGreen,  L"no action. I am (pg-eu-01), the leader with the lock (ttl=28s, lsn=4A/91F84C00)"},
        {L"etcd[1104]",       L"WARN", kAmber,  L"apply request took too long: took=118.4ms expected=100ms raft_term=412"},
        {L"nftables-sync",    L"INFO", kCyan,   L"Committed atomic ruleset gen=94812 (+14 drop CIDRs from threat-feed-v4)"},
        {L"coredns[3109]",    L"INFO", kSky,    L"10.42.8.19:54201 - AAAA metrics-ingest.monitoring.svc.cluster.local. NOERROR 0.41ms"},
        {L"ceph-osd[4410]",   L"INFO", kGreen,  L"pg 14.3f active+clean, deep-scrub verified 28412 objects (0 inconsistent)"},
        {L"bird2[892]",       L"INFO", kCyan,   L"Session AS3356_TRANSIT: Route refresh processed (+128/-41 prefixes)"},
        {L"envoy-edge[5120]", L"ERR ", kRed,    L"upstream reset before response started: cluster=auth_grpc_v3 flags=URX rtt=204ms"},
        {L"zfs-zed[1302]",    L"INFO", kGreen,  L"pool=nvme-r10 scrub_progress=68.4% scanned=4.12T/6.02T err=0"},
        {L"auditd[712]",      L"INFO", kTextNormal, L"SYSCALL arch=c000003e syscall=257 success=yes exe=\"/usr/sbin/sshd\" key=\"ssh_cfg\""},
        {L"prometheus[2904]", L"INFO", kSky,    L"TSDB head compaction completed: 482,910 series, WAL segment=00004918"},
        {L"vault[1604]",      L"INFO", kCyan,   L"audit: auth/kubernetes/login role=ledger-prod lease_ttl=3600s hmac=sha256:8f4a21c"},
        {L"argocd-ctrl",      L"INFO", kGreen,  L"Reconciled app/prod-ledger rev=4821a9f in 248ms (status=Synced)"},
    };
    static constexpr SampleLog kStrace[] = {
        {L"pid 4182", L"SYSC", kCyan,  L"epoll_wait(14, [{EPOLLIN, {u32=8192}}], 128, 25) = 1 <0.000184>"},
        {L"pid 4182", L"SYSC", kGreen, L"recvfrom(48, \"\\x17\\x03\\x03\\x04\\x18\\x9f\\xa2...\", 16384, MSG_DONTWAIT, NULL, NULL) = 1053 <0.000019>"},
        {L"pid 4188", L"SYSC", kAmber, L"futex(0x7f8b4c012a48, FUTEX_WAIT_BITSET_PRIVATE, 0, {tv_sec=0, tv_nsec=2500000}) = 0 <0.000412>"},
        {L"pid 4191", L"SYSC", kSky,   L"io_uring_enter(9, 16, 4, IORING_ENTER_GETEVENTS, NULL, 8) = 16 <0.000063>"},
        {L"pid 4182", L"SYSC", kGreen, L"sendto(52, \"\\x00\\x00\\x2c\\x01\\x04\\x00\\x00...\", 1420, MSG_NOSIGNAL, NULL, 0) = 1420 <0.000024>"},
        {L"pid 4204", L"SYSC", kPurple,L"pread64(29, \"\\x00\\x00\\x00\\x00\\x4a\\x91\\xf8...\", 8192, 1074266112) = 8192 <0.000112>"},
        {L"pid 4188", L"ERR ", kRed,   L"accept4(7, NULL, NULL, SOCK_NONBLOCK|SOCK_CLOEXEC) = -1 EAGAIN (Resource temporarily unavailable)"},
        {L"pid 4210", L"SYSC", kCyan,  L"mmap(NULL, 2097152, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_HUGETLB, -1, 0) = 0x7f8a80000000"},
    };
    static constexpr SampleLog kDnstap[] = {
        {L"fra1-pop", L"NOERR", kGreen, L"CLIENT_QUERY 185.44.12.91 -> AAAA api.prod.corp.internal. (DNSSEC DO=1, 0.31ms, HIT)"},
        {L"ams2-pop", L"NOERR", kCyan,  L"CLIENT_QUERY 91.198.174.12 -> A edge-vip.anycast.net. (EDNS0 ECS=91.198.174.0/24, 0.42ms)"},
        {L"lon1-pop", L"NOERR", kSky,   L"CLIENT_QUERY 195.8.215.4 -> HTTPS checkout.finops.net. (SVCB alpn=h3,h2, 0.28ms, HIT)"},
        {L"iad2-pop", L"NXDOM", kAmber, L"CLIENT_QUERY 104.28.41.9 -> TXT _dmarc.legacy-mail.corp. (RRSIG NSEC3, 1.14ms)"},
        {L"nrt1-pop", L"REFUS", kRed,   L"CLIENT_QUERY 45.142.212.61 -> ANY isc.org. (RRL rate-limited slip=2, DROP)"},
        {L"waw1-pop", L"NOERR", kGreen, L"CLIENT_QUERY 83.14.92.18 -> SRV _grpc._tcp.ledger.corp.internal. (0.37ms, HIT)"},
        {L"sin1-pop", L"NOERR", kTeal,  L"CLIENT_QUERY 103.21.244.18 -> AAAA settle-gw.anycast.net. (DoH3 0-RTT, 0.54ms, HIT)"},
        {L"ord1-pop", L"NOERR", kSky,   L"CLIENT_QUERY 198.51.100.77 -> CAA corp.internal. (DNSSEC AD=1, 0.39ms, HIT)"},
    };
    static constexpr SampleLog kVaultAudit[] = {
        {L"pki_int",    L"ISSUE", kGreen, L"POST /v1/pki_int/issue/mtls-short ttl=24h cn=envoy-edge.ingress hmac=sha256:9f4a21c8"},
        {L"transit",    L"ENC  ", kCyan,  L"POST /v1/transit/encrypt/ledger-aes256-gcm96 key_ver=14 ctx=settlement hmac=sha256:41b8e20c"},
        {L"auth/k8s",   L"LOGIN", kSky,   L"POST /v1/auth/kubernetes/login role=ledger-prod entity=e891a2 lease=3600s ok=true"},
        {L"sys/leases", L"RENEW", kTextNormal, L"PUT /v1/sys/leases/renew lease_id=database/creds/pg-ro/a8f2c1 increment=1800s"},
        {L"hsm-pkcs11", L"SEAL ", kPurple,L"PKCS11 C_SignVerify slot=0 label=vault-hsm-prod mech=CKM_AES_GCM latency=0.38ms"},
        {L"pki_int",    L"OCSP ", kGreen, L"GET /v1/pki_int/ocsp serial=4a:91:f8:22:0c:14 status=GOOD responder=hsm-slot0"},
        {L"auth/approle",L"DENY", kAmber, L"POST /v1/auth/approle/login role=ci-legacy err=\"permission denied\" ip=10.240.19.8"},
        {L"raft-fsm",   L"SNAP ", kTeal,  L"Raft autopilot snapshot committed index=4819204 term=412 size=42.8MB (3/3 voters)"},
    };
    static constexpr SampleLog kBmcSol[] = {
        {L"ttyS1",      L"KERN ", kTextNormal, L"EDAC skx0: 0 CE, 0 UE on mc#0 csrow#0 channel#1 (DIMM_A4 DDR5-4800)"},
        {L"ttyS1",      L"IPMI ", kCyan,       L"ipmi_si IPI0001:00: IPMI kcs interface initialized (bmc fw 7.10.50.00)"},
        {L"ttyS1",      L"NVME ", kGreen,      L"nvme0n1: PCIe Gen4 x4 link healthy, temp=39C, spare=100%, media_err=0"},
        {L"ttyS1",      L"ACPI ", kSky,        L"ACPI: thermal_zone0 inlet=21.4C exhaust=36.8C pwm_duty=44%"},
        {L"ttyS1",      L"NIC  ", kTeal,       L"mlx5_core 0000:3b:00.0: SFP28 DOM rx=-3.12dBm tx=-1.84dBm link=25000Mb/s"},
        {L"ttyS1",      L"WARN ", kAmber,      L"mcelog: corrected cache threshold event on cpu14 bank 6 (non-fatal)"},
        {L"ttyS1",      L"PSU  ", kGreen,      L"pmbus_core 0-0058: PSU1=418W (eff=94.1%) PSU2=409W (redundant OK)"},
        {L"ttyS1",      L"SYS  ", kTextMuted,  L"systemd[1]: Finished Update UTMP about System Runlevel Changes (multi-user.target)"},
    };
    static constexpr SampleLog kArgoEvents[] = {
        {L"argocd-ctrl", L"SYNC ", kGreen, L"Normal Synced app/prod-ledger-core: revision 4821a9f applied (24/24 Healthy)"},
        {L"kube-sched",  L"SCHED", kSky,   L"Normal Scheduled pod/ledger-engine-6b4d9-k2l8v assigned to worker-11"},
        {L"kubelet",     L"PULL ", kCyan,  L"Normal Pulled image \"registry.internal/ledger:v4.18.2\" in 1.14s"},
        {L"replicaset",  L"SCALE", kTeal,  L"Normal SuccessfulCreate replicaset/ledger-engine-6b4d9 scaled 3 -> 4"},
        {L"istio-pilot", L"MESH ", kPurple,L"Normal XdsPush pushed EDS/CDS config to 18 Envoy sidecars (14.2ms)"},
        {L"kubelet",     L"WARN ", kAmber, L"Warning BackOff pod/auth-grpc-v3-5c9b2-r7t4n: readiness probe timeout 2000ms"},
        {L"cert-mgr",    L"CERT ", kGreen, L"Normal Issuing certificate/envoy-edge-tls renewed via Vault PKI issuer"},
    };

    const SampleLog* table = kJournal;
    int count = static_cast<int>(std::size(kJournal));
    if (scene_ == boss_key::LiveSceneKind::perf_flamegraph) {
        table = kStrace;
        count = static_cast<int>(std::size(kStrace));
    } else if (scene_ == boss_key::LiveSceneKind::dns_anycast) {
        table = kDnstap;
        count = static_cast<int>(std::size(kDnstap));
    } else if (scene_ == boss_key::LiveSceneKind::vault_pki_hsm) {
        table = kVaultAudit;
        count = static_cast<int>(std::size(kVaultAudit));
    } else if (scene_ == boss_key::LiveSceneKind::bmc_ipmi_rack) {
        table = kBmcSol;
        count = static_cast<int>(std::size(kBmcSol));
    } else if (scene_ == boss_key::LiveSceneKind::argocd_gitops) {
        table = kArgoEvents;
        count = static_cast<int>(std::size(kArgoEvents));
    }
    const auto& src = table[static_cast<std::size_t>(next_rand_int(0, count - 1))];
    logs_.push_back(LogLine{current_clock_hms_ms(), src.unit, src.level, src.color, src.msg});
    while (logs_.size() > 96) logs_.pop_front();
}

void LiveSceneSession::push_live_packet() {
    using namespace live_detail;
    const std::wstring sub = env().subnet;
    struct PktTpl {
        const wchar_t* src_s;
        const wchar_t* dst_s;
        bool use_sub;
        const wchar_t* proto;
        std::uint8_t ip_ver;
        std::uint8_t l4_proto;
        std::uint16_t sport;
        std::uint16_t dport;
        std::uint16_t len;
        const wchar_t* info;
        std::uint32_t tint;
        std::uint32_t pcol;
    };
    static constexpr PktTpl kTpls[] = {
        {L".12.18",         L".12.4",          true,  L"TLSv1.3", 4, 6,  51892, 443,   1420, L"Application Data [PSH, ACK] Seq=%u Ack=%u Win=65535", 0x111E2Au, kSky},
        {L"185.44.12.1",    L"185.44.12.2",    false, L"BGP",     4, 6,  49118, 179,   114,  L"UPDATE Message: NLRI 198.51.%u.0/24 AS_PATH [174 3356 64512]", 0x12221Du, kGreen},
        {L".88.41",         L".0.53",          true,  L"DNS",     4, 17, 54201, 53,    86,   L"Standard query 0x%04x AAAA api-gw.svc.cluster.local OPT", 0x121B29u, kCyan},
        {L".14.9",          L".14.22",         true,  L"TCP",     4, 6,  443,   51892, 66,   L"443 -> %u [ACK] Seq=%u Ack=44102 Win=131072", 0x11161Fu, kTextNormal},
        {L"192.168.100.4",  L"224.0.0.5",      false, L"OSPF",    4, 89, 0,     0,     92,   L"Hello Packet: Area 0.0.0.0 RouterID 10.255.0.%u DR 192.168.100.1", 0x1F1B12u, kAmber},
        {L".19.77",         L".19.12",         true,  L"QUIC",    4, 17, 58412, 443,   1292, L"Protected Payload (KP0), DCID=4f9a81e2c014b822 PKN=%u", 0x1B1428u, kPurple},
        {L"45.142.212.61",  L"185.44.12.14",   false, L"TCP",     4, 6,  51924, 22,    74,   L"[TCP Retransmission] %u -> 22 [SYN] Seq=0 Win=29200 MSS=1460", 0x291418u, kRed},
        {L".12.4",          L".12.18",         true,  L"HTTP/2",  4, 6,  8443,  49812, 518,  L"HEADERS[%u]: 200 OK, DATA[%u] application/grpc+proto", 0x112026u, kTeal},
        {L".31.11",         L".31.12",         true,  L"PGSQL",   4, 6,  48120, 5432,  248,  L"Parse/Bind/Execute: SELECT lsn, state FROM pg_stat_replication (xid=%u)", 0x121E29u, kSky},
        {L"fe80::21b:21ff", L"ff02::1:ff00:4", false, L"ICMPv6",  6, 58, 0,     0,     86,   L"Neighbor Solicitation for 2001:db8:40::%u from 00:1b:21:bb:84:1a", 0x1B1A24u, kAmber},
        {L".12.18",         L".12.4",          true,  L"TCP",     4, 6,  51892, 443,   66,   L"[TCP Dup ACK %u#1] 51892 -> 443 [ACK] Seq=19204 Ack=%u", 0x241914u, kOrange},
    };
    const int tidx = next_rand_int(0, static_cast<int>(std::size(kTpls)) - 1);
    const auto& t = kTpls[static_cast<std::size_t>(tidx)];
    PacketEntry p;
    p.number = ++next_pkt_num_;
    p.rel_time = static_cast<double>(elapsed_) + static_cast<double>(next_rand01()) * 0.015;
    p.arrival_time = current_clock_hms_ms();
    p.ip_ver = t.ip_ver;
    p.l4_proto = t.l4_proto;
    p.src_port = (t.sport > 1024) ? static_cast<std::uint16_t>(t.sport + next_rand_int(-200, 400)) : t.sport;
    p.dst_port = (t.dport > 1024) ? static_cast<std::uint16_t>(t.dport + next_rand_int(-200, 400)) : t.dport;
    p.src = t.use_sub ? (sub + t.src_s) : std::wstring(t.src_s);
    p.dst = t.use_sub ? (sub + t.dst_s) : std::wstring(t.dst_s);
    p.proto = t.proto;
    p.length = static_cast<std::uint16_t>(std::max(54, static_cast<int>(t.len) + next_rand_int(-12, 24)));

    wchar_t infobuf[192]{};
    const unsigned a = static_cast<unsigned>(next_rand_int(1000, 99000));
    const unsigned b = static_cast<unsigned>(next_rand_int(1000, 65000));
    if (tidx == 1) std::swprintf(infobuf, std::size(infobuf), t.info, static_cast<unsigned>(next_rand_int(10, 240)));
    else if (tidx == 2) std::swprintf(infobuf, std::size(infobuf), t.info, static_cast<unsigned>(next_rand_int(0x1000, 0xFFFF)));
    else if (tidx == 3) std::swprintf(infobuf, std::size(infobuf), t.info, static_cast<unsigned>(p.dst_port), a);
    else if (tidx == 4 || tidx == 9) std::swprintf(infobuf, std::size(infobuf), t.info, static_cast<unsigned>(next_rand_int(1, 14)));
    else if (tidx == 5 || tidx == 8) std::swprintf(infobuf, std::size(infobuf), t.info, a);
    else if (tidx == 6) std::swprintf(infobuf, std::size(infobuf), t.info, static_cast<unsigned>(p.src_port));
    else if (tidx == 7) { const unsigned strm = static_cast<unsigned>(next_rand_int(101, 999) | 1); std::swprintf(infobuf, std::size(infobuf), t.info, strm, strm); }
    else if (tidx == 10) std::swprintf(infobuf, std::size(infobuf), t.info, static_cast<unsigned>(p.number - 1), a);
    else std::swprintf(infobuf, std::size(infobuf), t.info, a, b);
    p.info = infobuf;

    p.row_tint = t.tint;
    p.proto_color = t.pcol;
    // Build protocol-accurate Ethernet + IPv4/IPv6 + L4 header bytes
    static constexpr std::uint8_t kMacs[12] = {
        0x00, 0x1b, 0x21, 0xbb, 0x84, 0x1a, 0x3c, 0xfd, 0xfe, 0x9e, 0x42, 0x10
    };
    for (std::size_t i = 0; i < 12; ++i) p.bytes[i] = kMacs[i];
    if (p.ip_ver == 6) {
        p.bytes[12] = 0x86; p.bytes[13] = 0xDD; // EtherType IPv6
        p.bytes[14] = 0x60; p.bytes[15] = 0x00; p.bytes[16] = 0x00; p.bytes[17] = 0x00;
        const std::uint16_t pay = static_cast<std::uint16_t>(std::max<int>(16, p.length - 54));
        p.bytes[18] = static_cast<std::uint8_t>(pay >> 8);
        p.bytes[19] = static_cast<std::uint8_t>(pay & 0xFFu);
        p.bytes[20] = p.l4_proto; // Next Header = 58 (ICMPv6)
        p.bytes[21] = 0xFF;       // Hop Limit 255
        p.bytes[22] = 0xFE; p.bytes[23] = 0x80;
        for (std::size_t i = 24; i < p.bytes.size(); ++i) p.bytes[i] = static_cast<std::uint8_t>(next_rand_int(0, 255));
        p.bytes[54] = 0x87; p.bytes[55] = 0x00; // ICMPv6 Neighbor Solicitation
    } else {
        p.bytes[12] = 0x08; p.bytes[13] = 0x00; // EtherType IPv4
        p.bytes[14] = 0x45; p.bytes[15] = 0x00;
        const std::uint16_t iplen = static_cast<std::uint16_t>(std::max<int>(28, p.length - 14));
        p.bytes[16] = static_cast<std::uint8_t>(iplen >> 8);
        p.bytes[17] = static_cast<std::uint8_t>(iplen & 0xFFu);
        p.bytes[18] = static_cast<std::uint8_t>(p.number >> 8);
        p.bytes[19] = static_cast<std::uint8_t>(p.number & 0xFFu);
        p.bytes[20] = 0x40; p.bytes[21] = 0x00; // DF
        p.bytes[22] = (p.l4_proto == 89) ? 0x01 : 0x40; // TTL=1 for OSPF multicast, 64 otherwise
        p.bytes[23] = p.l4_proto; // 0x06 TCP / 0x11 UDP / 0x59 OSPF
        for (std::size_t i = 24; i < p.bytes.size(); ++i) p.bytes[i] = static_cast<std::uint8_t>(next_rand_int(0, 255));
        if (p.l4_proto == 6 || p.l4_proto == 17) {
            p.bytes[34] = static_cast<std::uint8_t>(p.src_port >> 8);
            p.bytes[35] = static_cast<std::uint8_t>(p.src_port & 0xFFu);
            p.bytes[36] = static_cast<std::uint8_t>(p.dst_port >> 8);
            p.bytes[37] = static_cast<std::uint8_t>(p.dst_port & 0xFFu);
        } else if (p.l4_proto == 89) {
            p.bytes[34] = 0x02; p.bytes[35] = 0x01; // OSPFv2 Hello
        }
    }
    packets_.push_back(std::move(p));
    while (packets_.size() > 140) packets_.pop_front();
}

void LiveSceneSession::push_live_ids_event() {
    using namespace live_detail;
    struct EvTpl {
        const wchar_t* sev;
        std::uint32_t col;
        const wchar_t* rule;
        const wchar_t* sig;
        const wchar_t* src;
        const wchar_t* geo;
        const wchar_t* dport;
        const wchar_t* act;
        const wchar_t* json;
    };
    static constexpr EvTpl kEvents[] = {
        {L"CRIT", kRed,    L"2049812", L"ET EXPLOIT Apache HTTP/2 Rapid Reset (CVE-2023-44487)", L"194.26.135.88", L"NL/AMS", L"443/tcp",  L"DROP",
         L"{\"event_type\":\"alert\",\"src_ip\":\"194.26.135.88\",\"dest_port\":443,\"proto\":\"TCP\",\"alert\":{\"sid\":2049812,\"rev\":4,\"action\":\"blocked\",\"category\":\"Attempted DoS\",\"severity\":1},\"flow\":{\"pkts_toserver\":1842,\"bytes_toserver\":192400}}"},
        {L"HIGH", kOrange, L"2019401", L"ET SCAN Potential SSH Brute Force Attack (libssh2)",     L"45.142.212.61", L"RU/MOW", L"22/tcp",   L"BLOCK",
         L"{\"event_type\":\"alert\",\"src_ip\":\"45.142.212.61\",\"dest_port\":22,\"proto\":\"TCP\",\"ssh\":{\"client\":{\"software\":\"libssh2_1.10.0\"}},\"alert\":{\"sid\":2019401,\"action\":\"blocked\",\"threshold\":15}}"},
        {L"HIGH", kOrange, L"2034109", L"ET WEB_SERVER Generic SQL Injection Union Select",       L"103.149.28.14", L"SG/SIN", L"8443/tcp", L"DROP",
         L"{\"event_type\":\"alert\",\"src_ip\":\"103.149.28.14\",\"dest_port\":8443,\"http\":{\"hostname\":\"api-edge.corp\",\"url\":\"/v2/auth?id=1%20UNION%20SELECT\",\"status\":403},\"alert\":{\"sid\":2034109,\"severity\":1}}"},
        {L"MED ", kAmber,  L"2027863", L"ET POLICY TLS SNI Mismatch / Self-Signed Cert Observed", L"185.220.101.4", L"DE/FRA", L"443/tcp",  L"ALERT",
         L"{\"event_type\":\"alert\",\"src_ip\":\"185.220.101.4\",\"tls\":{\"sni\":\"edge-fallback.internal\",\"ja3\":\"771,4865-4866-4867\",\"version\":\"TLS 1.3\"},\"alert\":{\"sid\":2027863,\"action\":\"allowed\"}}"},
        {L"CRIT", kRed,    L"2048104", L"SURICATA DNS Amplification / ANY Query Flood Detected",  L"91.240.118.29", L"BG/SOF", L"53/udp",   L"DROP",
         L"{\"event_type\":\"alert\",\"src_ip\":\"91.240.118.29\",\"dest_port\":53,\"proto\":\"UDP\",\"dns\":{\"rrtype\":\"ANY\",\"rrname\":\"isc.org\"},\"alert\":{\"sid\":2048104,\"rate_pps\":9420,\"action\":\"blocked\"}}"},
        {L"LOW ", kSky,    L"2100498", L"GPL ICMP_INFO Nmap Ping Sweep / Timestamp Request",      L"172.16.40.209", L"INT/DMZ",L"0/icmp",   L"ALERT",
         L"{\"event_type\":\"alert\",\"src_ip\":\"172.16.40.209\",\"proto\":\"ICMP\",\"icmp_type\":13,\"alert\":{\"sid\":2100498,\"category\":\"Attempted Information Leak\",\"severity\":3}}"},
        {L"HIGH", kOrange, L"2051044", L"ET HUNTING Suspicious Outbound WireGuard Handshake",     L"198.98.56.142", L"US/NYC", L"51820/udp",L"ALERT",
         L"{\"event_type\":\"alert\",\"src_ip\":\"198.98.56.142\",\"dest_port\":51820,\"proto\":\"UDP\",\"alert\":{\"sid\":2051044,\"category\":\"Policy Violation\",\"severity\":2}}"},
    };
    const auto& e = kEvents[static_cast<std::size_t>(next_rand_int(0, static_cast<int>(std::size(kEvents)) - 1))];
    ids_events_.push_front(IdsEvent{
        current_clock_hms(), e.sev, e.col, e.rule, e.sig, e.src, e.geo, e.dport, e.act, e.json
    });
    while (ids_events_.size() > 64) ids_events_.pop_back();
    if (!series_siem_.empty()) {
        const float bump = (e.col == kRed) ? 28.0f : ((e.col == kOrange) ? 16.0f : 6.0f);
        series_siem_.back() = std::clamp(series_siem_.back() + bump * (0.6f + next_rand01() * 0.6f), 4.0f, 96.0f);
    }
}

bool LiveSceneSession::is_editor_workspace(boss_key::LiveSceneKind kind) noexcept {
    using K = boss_key::LiveSceneKind;
    switch (kind) {
    case K::vscode:
    case K::idea:
    case K::sql:
    case K::merge:
    case K::wiki:
    case K::notebook:
    case K::jobs:
        return true;
    default:
        return false;
    }
}

bool LiveSceneSession::is_gui_typing_scene(boss_key::LiveSceneKind kind) noexcept {
    if (is_editor_workspace(kind)) return true;
    using K = boss_key::LiveSceneKind;
    switch (kind) {
    case K::excel:
    case K::imports:
    case K::jira:
    case K::postman:
    case K::dbeaver:
    case K::powerbi:
    case K::drawio:
    case K::gantt:
    case K::assets:
    case K::inventory:
    case K::floor:
    case K::fiber:
        return true;
    default:
        return false;
    }
}

void LiveSceneSession::trigger_visual_pulse(int pane, int row, int node,
                                            std::uint32_t color, std::wstring banner) noexcept {
    pulse_.duration = 1.1f;
    pulse_.ttl = pulse_.duration;
    pulse_.pane = pane;
    pulse_.row = row;
    pulse_.node = node;
    pulse_.color = color;
    if (!banner.empty()) {
        action_banner_ = std::move(banner);
        action_banner_ttl_ = 3.2f;
    }
}

void LiveSceneSession::start_live_op(std::wstring label, std::uint32_t color, float speed) {
    live_op_.active = true;
    live_op_.pct = 6.0f;
    live_op_.speed = std::max(15.0f, speed);
    live_op_.label = std::move(label);
    live_op_.color = color;
}

void LiveSceneSession::push_workspace_activity(std::wstring msg) {
    if (msg.empty()) return;
    workspace_activity_.push_back(current_clock_hms() + L"  " + std::move(msg));
    while (workspace_activity_.size() > 16) workspace_activity_.pop_front();
    net_packet_phase_ = std::fmod(net_packet_phase_ + 0.17f, 1.0f);
}

float LiveSceneSession::pulse_strength(int pane, int row, int node) const noexcept {
    if (pulse_.ttl <= 0.0f || pulse_.duration <= 0.0f) return 0.0f;
    if (pulse_.pane >= 0 && pane >= 0 && pulse_.pane != pane) return 0.0f;
    if (pulse_.row >= 0 && row >= 0 && pulse_.row != row) return 0.0f;
    if (pulse_.node >= 0 && node >= 0 && pulse_.node != node) return 0.0f;
    if (row >= 0 && pulse_.row < 0 && node < 0 && pulse_.node >= 0) return 0.0f;
    if (node >= 0 && pulse_.node < 0 && row < 0 && pulse_.row >= 0) return 0.0f;
    return std::clamp(pulse_.ttl / pulse_.duration, 0.0f, 1.0f);
}

int LiveSceneSession::scene_node_count() const noexcept {
    using K = boss_key::LiveSceneKind;
    switch (scene_) {
    case K::noc_grafana:       return 36;
    case K::bgp_topology:      return 8;
    case K::argocd_gitops:     return 12;
    case K::ceph_nvme_san:     return 24;
    case K::dns_anycast:       return 8;
    case K::terraform_ansible: return 6;
    case K::otel_tracing:      return 7;
    case K::bmc_ipmi_rack:     return 16;
    default:                   return 0;
    }
}

int LiveSceneSession::scene_node_cols() const noexcept {
    using K = boss_key::LiveSceneKind;
    switch (scene_) {
    case K::noc_grafana:       return 9;
    case K::bgp_topology:      return 2;
    case K::argocd_gitops:     return 4;
    case K::ceph_nvme_san:     return 6;
    case K::dns_anycast:       return 4;
    case K::terraform_ansible: return 3;
    case K::otel_tracing:      return 3;
    case K::bmc_ipmi_rack:     return 1;
    default:                   return 1;
    }
}

bool LiveSceneSession::tick(float dt_sec) {
    if (dt_sec <= 0.0f) return false;
    const float clamped_dt = std::min(dt_sec, 0.25f);
    elapsed_ += clamped_dt;
    ++tick_count_;
    bool report_dirty = false;
    if (!pending_report_.empty()) {
        report_delay_ += clamped_dt;
        if (report_delay_ >= .055f) {
            report_delay_ = 0;
            flush_report(4);
            report_dirty = console_open_ || desk_.layout != 0;
        }
    }

    bool feedback_dirty = false;
    if (pulse_.ttl > 0.0f) {
        pulse_.ttl = std::max(0.0f, pulse_.ttl - clamped_dt);
        net_packet_phase_ = std::fmod(net_packet_phase_ + clamped_dt * 1.45f, 1.0f);
        feedback_dirty = true;
    }
    if (action_banner_ttl_ > 0.0f) {
        action_banner_ttl_ = std::max(0.0f, action_banner_ttl_ - clamped_dt);
        if (action_banner_ttl_ == 0.0f) {
            action_banner_.clear();
            feedback_dirty = true;
        }
    }
    if (live_op_.active) {
        live_op_.pct = std::min(100.0f, live_op_.pct + clamped_dt * live_op_.speed);
        net_packet_phase_ = std::fmod(net_packet_phase_ + clamped_dt * 1.85f, 1.0f);
        feedback_dirty = true;
        if (live_op_.pct >= 100.0f) {
            live_op_.active = false;
            if (!live_op_.label.empty()) {
                action_banner_ = live_op_.label + L" · OK";
                action_banner_ttl_ = 2.4f;
            }
        }
    }

    if (const auto* ws = workspaces::lookup(scene_)) {
        bool refresh = report_dirty || feedback_dirty;
        if (!paused_ && ws->hz) {
            workspace_time_ += clamped_dt * ws->hz;
            if (workspace_time_ >= 1) {
                workspace_time_ -= 1;
                ++workspace_frame_;
                refresh = true;
            }
        }
        const bool caret_visible = console_open_ || workspace_bar_focused_ ||
            (is_editor_workspace(scene_) && editor_.dirty);
        const int blink = static_cast<int>(elapsed_ * 2) % 2;
        refresh |= caret_visible && blink != last_blink_phase_;
        last_blink_phase_ = blink;
        return refresh;
    }
    bool dirty = report_dirty || feedback_dirty || needs_smooth_animation();

    const int blink_phase = static_cast<int>(elapsed_ * 2.1f) % 2;
    if (console_open_ && blink_phase != last_blink_phase_) {
        last_blink_phase_ = blink_phase;
        dirty = true;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    if (st.wSecond != last_clock_sec_) {
        last_clock_sec_ = st.wSecond;
        dirty = true;
    }

    if (paused_) return dirty;

    // Progress interactive async operations
    if (argocd_syncing_) {
        argocd_sync_pct_ = std::min(100.0f, argocd_sync_pct_ + clamped_dt * 28.0f);
        if (argocd_sync_pct_ >= 100.0f) {
            argocd_syncing_ = false;
            if (argocd_rev_ % 2 == 0) ++argocd_rev_;
            push_custom_log(L"argocd-ctrl", L"INFO", live_detail::kGreen,
                            L"Sync succeeded rev=" + std::to_wstring(argocd_rev_) + L" (24/24 resources Healthy)");
        }
        dirty = true;
    }
    if (tf_running_) {
        const float prev_pct = tf_apply_pct_;
        tf_apply_pct_ = std::min(100.0f, tf_apply_pct_ + clamped_dt * 14.0f);
        for (float& hp : host_deploy_pct_) {
            if (hp < 100.0f) hp = std::min(100.0f, hp + clamped_dt * (12.0f + next_rand01() * 18.0f));
        }
        if (prev_pct < 35.0f && tf_apply_pct_ >= 35.0f) {
            tf_plan_lines_.push_back(L"  module.eks_prod.aws_eks_node_group.compute_v4: Modifying... [04s elapsed]");
        } else if (prev_pct < 70.0f && tf_apply_pct_ >= 70.0f) {
            tf_plan_lines_.push_back(L"  module.waf_v2.aws_wafv2_ip_set.threat_feed_v4: Modifications complete after 2s");
        }
        if (tf_apply_pct_ >= 100.0f) {
            tf_running_ = false;
            tf_applied_once_ = true;
            tf_plan_lines_.push_back(L"Apply complete! Resources: 3 added, 4 changed, 0 destroyed.");
            if (tf_plan_lines_.size() > 26) tf_plan_lines_.erase(tf_plan_lines_.begin(), tf_plan_lines_.begin() + 4);
            push_custom_log(L"terraform", L"INFO", live_detail::kGreen,
                            L"Apply complete! Resources: 3 added, 4 changed, 0 destroyed.");
        }
        dirty = true;
    }

    sim_accum_fast_ += clamped_dt;
    sim_accum_med_ += clamped_dt;
    sim_accum_slow_ += clamped_dt;

    // Fast tick (~5 Hz): CPU cores, packets, nftables, XDP/RSS counters
    if (sim_accum_fast_ >= 0.20f) {
        sim_accum_fast_ = 0.0f;
        dirty = true;
        for (float& c : cpu_cores_) {
            c = std::clamp(c + (next_rand01() - 0.485f) * 14.0f, 4.0f, 98.0f);
        }
        push_live_packet();
        for (auto& nr : nft_rules_) {
            const std::uint64_t dp = static_cast<std::uint64_t>(next_rand_int(3, 210));
            nr.packets += dp;
            nr.bytes += dp * static_cast<std::uint64_t>(next_rand_int(96, 1180));
        }
        const int xdp_mult = xdp_attack_boost_ > 0.1f ? 6 : 1;
        xdp_drop_pkts_ += static_cast<std::uint64_t>(next_rand_int(14000, 68000) * xdp_mult);
        xdp_pass_pkts_ += static_cast<std::uint64_t>(next_rand_int(28000, 95000));
        for (float& q : rss_queues_) {
            const float target_lo = xdp_attack_boost_ > 0.1f ? 58.0f : 8.0f;
            q = std::clamp(q + (next_rand01() - (xdp_attack_boost_ > 0.1f ? 0.35f : 0.49f)) * 12.0f, target_lo, 98.0f);
        }
        if (xdp_attack_boost_ > 0.0f) xdp_attack_boost_ = std::max(0.0f, xdp_attack_boost_ - 0.20f);
        if (fan_boost_rpm_ > 0.0f) fan_boost_rpm_ = std::max(0.0f, fan_boost_rpm_ - 45.0f);
        if (bgp_flapping_) {
            bgp_flap_timer_ -= 0.20f;
            if (bgp_flap_timer_ <= 0.0f) {
                bgp_flapping_ = false;
                push_custom_log(L"bird2[892]", L"INFO", live_detail::kGreen, L"BGP peer 185.44.12.1 transitioned Active -> Established (938,412 pfx)");
            }
        }
    }

    // Medium tick (~1.4 Hz): time series, logs, WAL, OSD, DNS, Rack PDU
    if (sim_accum_med_ >= 0.70f) {
        const bool grafana = scene_ == boss_key::LiveSceneKind::noc_grafana;
        bool advance_history = true;
        if (grafana) {
            grafana_sample_elapsed_ += sim_accum_med_;
            advance_history = grafana_sample_elapsed_ >= live_detail::kGrafanaSampleSeconds;
            if (advance_history) grafana_sample_elapsed_ -= live_detail::kGrafanaSampleSeconds;
        }
        sim_accum_med_ = 0.0f;
        dirty = true;
        auto step = [&](std::vector<float>& vec, float delta, float lo, float hi) {
            if (vec.empty()) return;
            const float nv = std::clamp(vec.back() + (next_rand01() - 0.485f) * delta, lo, hi);
            if (advance_history || &vec == &series_siem_) {
                std::rotate(vec.begin(), vec.begin() + 1, vec.end());
            }
            vec.back() = nv;
        };
        step(series_cpu_, 9.0f, 12.0f, 94.0f);
        step(series_mem_, 1.8f, 48.0f, 91.0f);
        step(series_net_rx_, 1.4f, 0.8f, 9.8f);
        step(series_net_tx_, 1.1f, 0.5f, 8.6f);
        step(series_lat_p99_, 7.5f, 4.5f, 68.0f);
        step(series_lat_p50_, 1.1f, 1.0f, 12.0f);
        step(series_iops_, 12.0f, 15.0f, 96.0f);
        step(series_err_, 0.10f, 0.01f, 0.90f);
        step(series_siem_, 14.0f, 5.0f, 92.0f);
        wal_lsn_ += static_cast<std::uint64_t>(next_rand_int(4096, 65536));

        push_live_log();

        for (float& nl : node_loads_) nl = std::clamp(nl + (next_rand01() - 0.5f) * 6.0f, 8.0f, 97.0f);
        for (float& kl : kafka_lags_) kl = std::clamp(kl + (next_rand01() - 0.49f) * 90.0f, 0.0f, 1800.0f);
        for (float& t : osd_temps_) t = std::clamp(t + (next_rand01() - 0.5f) * 0.9f, 30.0f, 68.0f);
        for (float& io : osd_iops_) io = std::clamp(io + (next_rand01() - 0.5f) * 5.0f, 3.0f, 52.0f);
        for (float& q : dns_qps_) q = std::clamp(q + (next_rand01() - 0.49f) * 7.5f, 8.0f, 98.0f);
        for (float& r : dns_rtts_) r = std::clamp(r + (next_rand01() - 0.5f) * 1.1f, 0.4f, 32.0f);
        for (float& rt : rack_temps_) rt = std::clamp(rt + (next_rand01() - 0.5f) * 0.8f, 22.0f, 76.0f);
        pdu_kw_a_ = std::clamp(pdu_kw_a_ + (next_rand01() - 0.5f) * 0.08f, 3.8f, 5.9f);
        pdu_kw_b_ = std::clamp(pdu_kw_b_ + (next_rand01() - 0.5f) * 0.08f, 3.8f, 5.9f);

        zfs_scrub_pct_ += 0.03f;
        if (zfs_scrub_pct_ > 99.8f) zfs_scrub_pct_ = 12.4f;
        backup_pct_ += 0.07f;
        if (backup_pct_ > 99.5f) backup_pct_ = 4.2f;
        wal_lag_bytes_ = static_cast<std::uint64_t>(
            std::max<int>(0, static_cast<int>(wal_lag_bytes_) + next_rand_int(-4096, 5120)));
        if (wal_lag_bytes_ > 262144) wal_lag_bytes_ = 16384;
    }

    // Slow tick (~0.6 Hz): SIEM IDS events, trace seq, pod progression
    if (sim_accum_slow_ >= 1.60f) {
        sim_accum_slow_ = 0.0f;
        dirty = true;
        push_live_ids_event();
        ++otel_trace_seq_;
        for (auto& pod : pods_) {
            if (pod.status == L"ContainerCreating") {
                pod.status = L"Running";
                pod.ready = L"1/1";
                pod.col = live_detail::kGreen;
            }
        }
        for (auto& pr : procs_) {
            pr.cpu = std::clamp(pr.cpu + (next_rand01() - 0.49f) * 4.5f, 0.4f, 98.0f);
        }
    }
    return dirty;
}

void LiveSceneSession::handle_scene_action(int action_id, int arg1) {
    using namespace live_detail;
    (void)arg1;
    switch (action_id) {
    case 1: // ArgoCD Sync
        argocd_syncing_ = true;
        argocd_sync_pct_ = 6.0f;
        action_banner_ = L"argocd: syncing prod-ledger-core (prune=true, dry-run=false)";
        action_banner_ttl_ = 4.0f;
        break;
    case 2: // Terraform Apply / Plan Batch
        tf_running_ = true;
        tf_apply_pct_ = 8.0f;
        for (std::size_t i = 12; i < host_deploy_pct_.size(); ++i) host_deploy_pct_[i] = 10.0f + next_rand01() * 20.0f;
        action_banner_ = L"terraform/ansible: rolling batch apply started (forks=8, serial=25%)";
        action_banner_ttl_ = 4.5f;
        break;
    case 3: // Vault Rotate KMS Key
        ++vault_key_ver_;
        vault_leases_ += next_rand_int(4, 24);
        action_banner_ = L"vault: rotated transit/keys/ledger-aes256-gcm96 -> v" + std::to_wstring(vault_key_ver_);
        action_banner_ttl_ = 4.0f;
        push_custom_log(L"vault[1604]", L"AUDIT", kGreen,
                        L"POST /v1/transit/keys/ledger-aes256-gcm96/rotate -> version=" + std::to_wstring(vault_key_ver_));
        break;
    case 4: // Ceph Deep Scrub / Rebalance
        zfs_scrub_pct_ = 4.0f;
        action_banner_ = L"ceph: triggered pg deep-scrub on pool rbd-prod (osd." + std::to_wstring(selected_node_ % 24) + L")";
        action_banner_ttl_ = 4.0f;
        push_custom_log(L"ceph-mgr", L"INFO", kCyan, L"instructing osd." + std::to_wstring(selected_node_ % 24) + L" to deep-scrub");
        break;
    case 5: // DNS Anycast Cache Flush / Reload
        ++dns_zone_serial_;
        action_banner_ = L"pdns_control: purged negative cache & reloaded zone " + std::wstring(env().domain);
        action_banner_ttl_ = 3.5f;
        push_custom_log(L"pdns-auth", L"INFO", kGreen,
                        L"Reloaded signed zone " + std::wstring(env().domain) + L" serial=" + std::to_wstring(dns_zone_serial_));
        break;
    case 6: // Cycle sort mode (CPU/MEM/PID)
        sort_mode_ = (sort_mode_ + 1) % 3;
        break;
    case 7: // XDP Flush / Reset counters
        xdp_drop_pkts_ = 0;
        action_banner_ = L"bpftool: reset per-CPU XDP_DROP counters on eth0 (prog_id=412)";
        action_banner_ttl_ = 3.5f;
        break;
    case 8: // IPMI BMC Chassis / Sensor Rescan
        action_banner_ = L"ipmitool: SDR repository refreshed on node U" + std::to_wstring(42 - (selected_node_ % 16) * 2);
        action_banner_ttl_ = 3.5f;
        sel_entries_.push_front(L"01ea | " + current_clock_hms() + L" | Sensor SDR         | Manual Rescan   | 48 sensors OK");
        if (sel_entries_.size() > 16) sel_entries_.pop_back();
        push_custom_log(L"ttyS1", L"IPMI ", kCyan, L"SDR cache refreshed: 48 sensors OK, 0 critical thresholds");
        break;
    case 9: // Grafana toggle individual alert silence
        if (arg1 >= 0 && arg1 < static_cast<int>(alerts_.size())) {
            auto& al = alerts_[static_cast<std::size_t>(arg1)];
            if (al.state == L"SILENCED") {
                al.state = L"FIRING";
                al.col = kRed;
                action_banner_ = L"alertmanager: unsilenced " + al.name;
            } else if (al.state == L"FIRING" || al.state == L"PENDING") {
                al.state = L"SILENCED";
                al.col = kTextMuted;
                action_banner_ = L"alertmanager: silenced " + al.name + L" (2h)";
            }
            action_banner_ttl_ = 3.0f;
        }
        break;
    case 10: // SIEM quick block selected IDS event IP
        if (!ids_events_.empty()) {
            const int idx = std::clamp(selected_row_[0], 0, static_cast<int>(ids_events_.size()) - 1);
            const std::wstring ip = ids_events_[static_cast<std::size_t>(idx)].src_ip + L"/32";
            const int next_h = nft_rules_.empty() ? 150 : nft_rules_.back().handle + 4;
            nft_rules_.insert(nft_rules_.begin(), LiveNftRule{
                next_h, L"prerouting", L"DROP", kRed, 1ULL, 96ULL,
                L"ip saddr " + ip + L" counter comment \"soc-quick-block\""
            });
            if (nft_rules_.size() > 12) nft_rules_.pop_back();
            action_banner_ = L"nftables: DROP inserted for " + ip + L" (handle #" + std::to_wstring(next_h) + L")";
            action_banner_ttl_ = 3.5f;
        }
        break;
    case 11: { // Vault quick issue mTLS cert
        wchar_t ser[32]{};
        std::swprintf(ser, std::size(ser), L"4a:91:f9:%02x:%02x:%02x",
                      next_rand_int(10, 250), next_rand_int(10, 250), next_rand_int(10, 250));
        const std::wstring cn = L"workload-" + std::to_wstring(next_rand_int(10, 99)) + L"." + env().domain;
        certs_.insert(certs_.begin(), LiveCertEntry{
            ser, cn, (next_rand_int(0, 1) == 0 ? L"EC-P384" : L"Ed25519"), L"24h 00m", L"VALID", kGreen,
            L"8A:1F:44:C9:02:E1:77:B3:91:0A:55:2E:F4:19:C0:88"
        });
        selected_row_[0] = 0;
        ++vault_leases_;
        action_banner_ = L"vault: issued mTLS cert " + cn;
        action_banner_ttl_ = 3.5f;
        push_custom_log(L"pki_int", L"ISSUE", kGreen, L"POST /v1/pki_int/issue/mtls-short cn=" + cn + L" serial=" + std::wstring(ser));
        break;
    }
    case 12: // Vault quick revoke selected cert
        if (!certs_.empty()) {
            const int sc = std::clamp(selected_row_[0], 0, static_cast<int>(certs_.size()) - 1);
            auto& c = certs_[static_cast<std::size_t>(sc)];
            c.status = L"REVOKED";
            c.col = kRed;
            c.ttl = L"REVOKED";
            action_banner_ = L"vault: revoked " + c.cn + L" (OCSP updated)";
            action_banner_ttl_ = 3.5f;
            push_custom_log(L"pki_int", L"REVOK", kRed, L"POST /v1/pki_int/revoke serial=" + c.serial + L" cn=" + c.cn);
        }
        break;
    case 13: // OTel select trace (0..3)
        otel_trace_idx_ = std::clamp(arg1, 0, 3);
        selected_row_[0] = 0;
        break;
    case 14: // XDP toggle bottom panel: 0=prog xlated, 1=map dump
        xdp_show_map_dump_ = (arg1 != 0);
        break;
    case 15: { // perf top symbol click -> zoom matching flamegraph frame
        static constexpr const wchar_t* kTopKeys[] = {
            L"aesni_gcm", L"ExecHash", L"mlx5e_sq", L"hpack_decode",
            L"fe25519", L"io_submit", L"pg_detoast", L"nvme_poll", L"zio_compress", L"epoll"
        };
        if (arg1 >= 0 && arg1 < static_cast<int>(std::size(kTopKeys))) {
            selected_row_[2] = arg1;
            const std::wstring_view key = kTopKeys[arg1];
            for (const auto& fn : flame_nodes_) {
                if (fn.symbol.find(key) != std::wstring::npos) {
                    flame_zoom_depth_ = std::max(0, fn.depth - 1);
                    flame_zoom_x0_ = fn.x0;
                    flame_zoom_x1_ = fn.x1;
                    break;
                }
            }
        }
        break;
    }
    default:
        break;
    }
}

bool LiveSceneSession::on_mouse_move(int px, int py) noexcept {
    mouse_x_ = static_cast<float>(px) / dpi_scale_;
    mouse_y_ = static_cast<float>(py) / dpi_scale_;
    if (dragging()) {
        if (desk_.drag == 1) {
            desk_.panel = {std::max(0.f, mouse_x_ - desk_.dx), std::max(0.f, mouse_y_ - desk_.dy)};
        } else {
            desk_.terminal_height = std::max(1.f, phys_h_ / dpi_scale_ - mouse_y_ + desk_.dy);
        }
        return true;
    }
    int hovered_idx = -1;
    for (int i = static_cast<int>(zones_.size()) - 1; i >= 0; --i) {
        const auto& r = zones_[static_cast<std::size_t>(i)].rect;
        if (mouse_x_ >= r.left && mouse_x_ <= r.right &&
            mouse_y_ >= r.top && mouse_y_ <= r.bottom) {
            hovered_idx = i;
            break;
        }
    }
    if (hovered_idx != last_hover_zone_) {
        last_hover_zone_ = hovered_idx;
        return true;
    }
    return false;
}

bool LiveSceneSession::on_mouse_leave() noexcept {
    mouse_x_ = -1.0f;
    mouse_y_ = -1.0f;
    mouse_pressed_ = false;
    if (last_hover_zone_ != -1) {
        last_hover_zone_ = -1;
        return true;
    }
    return false;
}

live_detail::CursorKind LiveSceneSession::cursor_kind() const noexcept {
    using namespace live_detail;
    if (desk_.drag == 1) return CursorKind::size_all;
    if (desk_.drag == 2) return CursorKind::size_ns;
    if (last_hover_zone_ < 0 || last_hover_zone_ >= static_cast<int>(zones_.size())) {
        return CursorKind::arrow;
    }
    const auto& z = zones_[static_cast<std::size_t>(last_hover_zone_)];
    switch (z.kind) {
    case HitKind::none:
        return CursorKind::arrow;
    case HitKind::drag_console:
        return CursorKind::size_ns;
    case HitKind::drag_panel:
        return CursorKind::size_all;
    case HitKind::edit_packet_filter:
    case HitKind::edit_workspace_bar:
    case HitKind::select_editor_line:
        return CursorKind::ibeam;
    default:
        return CursorKind::hand;
    }
}

void LiveSceneSession::on_left_click(int px, int py) {
    using namespace live_detail;
    const float lx = static_cast<float>(px) / dpi_scale_;
    const float ly = static_cast<float>(py) / dpi_scale_;
    mouse_x_ = lx;
    mouse_y_ = ly;
    workspace_bar_focused_ = false;

    for (auto it = zones_.rbegin(); it != zones_.rend(); ++it) {
        const auto& r = it->rect;
        if (lx >= r.left && lx <= r.right && ly >= r.top && ly <= r.bottom) {
            if (desk_.menu.x >= 0 && it->kind != HitKind::panel_action) {
                desk_.menu.x = -1;
                return;
            }
            if (it->kind != HitKind::edit_workspace_bar) {
                workspace_bar_focused_ = false;
            }
            switch (it->kind) {
            case HitKind::panel_action:
                desk_action(it->arg0);
                break;
            case HitKind::drag_console:
            case HitKind::drag_panel:
                desk_.drag = it->kind == HitKind::drag_panel ? 1 : 2;
                desk_.dx = lx - r.left;
                desk_.dy = ly - r.top;
                break;
            case HitKind::select_pane:
                active_pane_ = std::clamp(it->arg0, 0, 3);
                trigger_visual_pulse(active_pane_, -1, -1, live_detail::get_palette(palette_idx_).accent_primary);
                break;
            case HitKind::select_row: {
                const int pane = std::clamp(it->arg0, 0, 3);
                if (workspaces::lookup(scene_) && pane == 0) {
                    dismiss_editor_completion();
                }
                active_pane_ = pane;
                selected_row_[static_cast<std::size_t>(pane)] = std::max(0, it->arg1);
                if (workspaces::lookup(scene_)) {
                    editor_.cursor_line = 2;
                    editor_.scroll_line = 0;
                    editor_.typed_target.clear();
                    editor_.typed_pos = 0;
                }
                if (scene_ == boss_key::LiveSceneKind::ebpf_xdp_ddos && pane == 2) {
                    xdp_show_map_dump_ = true;
                }
                trigger_visual_pulse(pane, selected_row_[static_cast<std::size_t>(pane)], -1,
                                     live_detail::get_palette(palette_idx_).accent_primary);
                break;
            }
            case HitKind::select_tab:
                if (is_editor_workspace(scene_)) dismiss_editor_completion();
                active_tab_ = it->arg0;
                trigger_visual_pulse(-1, -1, -1, live_detail::get_palette(palette_idx_).accent_primary);
                break;
            case HitKind::select_timeframe:
                timeframe_idx_ = std::clamp(it->arg0, 0, 3);
                trigger_visual_pulse(-1, -1, -1, kCyan,
                    L"grafana: time range -> " + std::wstring(
                        timeframe_idx_ == 0 ? L"Last 15m" : (timeframe_idx_ == 1 ? L"Last 1h" : (timeframe_idx_ == 2 ? L"Last 6h" : L"Last 24h"))));
                break;
            case HitKind::toggle_pause:
                paused_ = !paused_;
                trigger_visual_pulse(-1, -1, -1, paused_ ? kAmber : kGreen,
                                     paused_ ? L"telemetry stream paused" : L"telemetry stream live");
                break;
            case HitKind::toggle_tree: {
                const int idx = std::clamp(it->arg0, 0, static_cast<int>(tree_expanded_.size()) - 1);
                tree_expanded_[static_cast<std::size_t>(idx)] = !tree_expanded_[static_cast<std::size_t>(idx)];
                trigger_visual_pulse(1, idx, -1, kSky);
                break;
            }
            case HitKind::flame_zoom: {
                const std::size_t idx = static_cast<std::size_t>(it->arg0);
                if (idx < flame_nodes_.size()) {
                    flame_zoom_depth_ = flame_nodes_[idx].depth;
                    flame_zoom_x0_ = flame_nodes_[idx].x0;
                    flame_zoom_x1_ = flame_nodes_[idx].x1;
                    trigger_visual_pulse(0, -1, -1, kAmber, L"perf: zoomed " + flame_nodes_[idx].symbol);
                }
                break;
            }
            case HitKind::flame_reset:
                flame_zoom_depth_ = 0;
                flame_zoom_x0_ = 0.0f;
                flame_zoom_x1_ = 1.0f;
                trigger_visual_pulse(0, -1, -1, kSky, L"perf: reset zoom (100%)");
                break;
            case HitKind::select_node:
                active_pane_ = 0;
                selected_node_ = std::max(0, it->arg0);
                trigger_visual_pulse(0, -1, selected_node_, live_detail::get_palette(palette_idx_).accent_primary);
                break;
            case HitKind::run_cmd_btn:
                execute_interactive_command();
                break;
            case HitKind::cycle_scene: {
                int cur = static_cast<int>(scene_);
                cur = (cur % boss_key::kLiveSceneCount) + 1;
                set_scene(static_cast<boss_key::LiveSceneKind>(cur), variant_ + 1);
                break;
            }
            case HitKind::cycle_palette:
                palette_idx_ = (palette_idx_ + 1) % kPaletteCount;
                brushes_.clear();
                break;
            case HitKind::cycle_env:
                env_idx_ = (env_idx_ + 1) % kEnvProfileCount;
                reset_simulation_data();
                break;
            case HitKind::toggle_console:
                if (!console_open_ && is_editor_workspace(scene_)) dismiss_editor_completion();
                console_open_ = !console_open_;
                if (console_open_) workspace_bar_focused_ = false;
                break;
            case HitKind::toggle_raw_input:
                raw_typing_mode_ = !raw_typing_mode_;
                cmd_template_.clear();
                cmd_template_pos_ = 0;
                break;
            case HitKind::edit_packet_filter:
                console_open_ = true;
                raw_typing_mode_ = true;
                cmd_input_ = L"filter " + active_filter_;
                cmd_template_.clear();
                cmd_template_pos_ = 0;
                cmd_cursor_from_end_ = 0;
                break;
            case HitKind::trigger_action:
                handle_scene_action(it->arg0, it->arg1);
                break;
            case HitKind::run_macro_cmd:
                execute_interactive_command(quick_console_command());
                break;
            case HitKind::select_editor_line:
                dismiss_editor_completion();
                editor_.cursor_line = std::max(0, it->arg0);
                editor_.dirty = true;
                workspace_bar_focused_ = false;
                trigger_visual_pulse(0, editor_.cursor_line, -1, live_detail::get_palette(palette_idx_).accent_primary);
                break;
            case HitKind::edit_workspace_bar:
                workspace_bar_focused_ = true;
                console_open_ = false;
                break;
            case HitKind::select_chrome_tab:
                active_pane_ = std::clamp(it->arg0, 0, 3);
                trigger_visual_pulse(active_pane_, -1, -1, live_detail::get_palette(palette_idx_).accent_primary);
                break;
            case HitKind::select_status_tab:
                if (it->arg0 == 4) {
                    console_open_ = !console_open_;
                } else {
                    active_pane_ = std::clamp(it->arg0, 0, 3);
                    trigger_visual_pulse(active_pane_, -1, -1, kGreen);
                }
                break;
            case HitKind::wireshark_menu:
                if (it->arg0 == 0) {
                    paused_ = !paused_;
                    trigger_visual_pulse(0, -1, -1, paused_ ? kAmber : kGreen,
                                         paused_ ? L"wireshark: capture paused" : L"wireshark: live capture resumed");
                } else if (it->arg0 == 1) {
                    console_open_ = true;
                    raw_typing_mode_ = true;
                    cmd_input_ = L"filter ";
                    cmd_cursor_from_end_ = 0;
                } else if (it->arg0 == 2) {
                    for (int k = 0; k < 5; ++k) push_live_packet();
                    trigger_visual_pulse(0, -1, -1, kCyan, L"wireshark: sampled 5 frames on eth0");
                } else {
                    console_open_ = true;
                    execute_interactive_command(quick_console_command());
                }
                break;
            case HitKind::select_xdp_stage:
                active_pane_ = 0;
                xdp_selected_stage_ = std::clamp(it->arg0, 0, 3);
                if (xdp_selected_stage_ == 2) {
                    xdp_attack_boost_ = std::max(xdp_attack_boost_, 3.5f);
                    trigger_visual_pulse(0, -1, xdp_selected_stage_, kRed, L"xdp: inspecting XDP_DROP burst on eth0");
                } else {
                    trigger_visual_pulse(0, -1, xdp_selected_stage_, kCyan);
                }
                break;
            case HitKind::select_rss_queue:
                active_pane_ = 1;
                xdp_selected_queue_ = std::clamp(it->arg0, 0, 15);
                trigger_visual_pulse(1, xdp_selected_queue_, -1, kSky,
                                     L"ethtool: rx-queue-" + std::to_wstring(xdp_selected_queue_) + L" selected");
                break;
            case HitKind::none:
                break;
            }
            return;
        }
    }
}

void LiveSceneSession::on_double_click(int px, int py) {
    using namespace live_detail;
    const float lx = static_cast<float>(px) / dpi_scale_;
    const float ly = static_cast<float>(py) / dpi_scale_;
    mouse_x_ = lx;
    mouse_y_ = ly;

    for (auto it = zones_.rbegin(); it != zones_.rend(); ++it) {
        const auto& r = it->rect;
        if (lx < r.left || lx > r.right || ly < r.top || ly > r.bottom) continue;
        if (const auto* ws = workspaces::lookup(scene_)) {
            if (it->kind == HitKind::select_row) {
                selected_row_[0] = std::clamp(it->arg1, 0, 23);
                execute_interactive_command(ws->commands.back());
                return;
            }
            if (it->kind == HitKind::select_editor_line) {
                editor_.cursor_line = std::max(0, it->arg0);
                editor_.dirty = true;
                (void)handle_gui_key_down(VK_RETURN);
                return;
            }
            break;
        }
        using K = boss_key::LiveSceneKind;
        switch (scene_) {
        case K::tmux_sre:
            if (it->kind == HitKind::select_row && it->arg0 == 1) {
                execute_interactive_command(L"kubectl restart pod/auth-grpc-v3-5c9b2-r7t4n");
                return;
            }
            if (it->kind == HitKind::select_row && it->arg0 == 0 && !procs_.empty()) {
                const int idx = std::clamp(it->arg1, 0, static_cast<int>(procs_.size()) - 1);
                execute_interactive_command(L"kill " + std::to_wstring(procs_[static_cast<std::size_t>(idx)].pid));
                return;
            }
            break;
        case K::wireshark_dpi:
            if (it->kind == HitKind::select_row) {
                tree_expanded_[3] = !tree_expanded_[3];
                trigger_visual_pulse(1, 3, -1, kSky, L"wireshark: toggled L4 dissection");
                return;
            }
            break;
        case K::noc_grafana:
            if (it->kind == HitKind::select_node) {
                selected_node_ = it->arg0;
                const int sn = selected_node_ % 36;
                node_loads_[static_cast<std::size_t>(sn)] = std::clamp(node_loads_[static_cast<std::size_t>(sn)] + 12.0f, 15.0f, 96.0f);
                start_live_op(L"promql: scraping worker-" + std::to_wstring(sn + 1), kSky, 70.0f);
                trigger_visual_pulse(0, -1, sn, kSky);
                return;
            }
            break;
        case K::proxmox_ceph:
            if (it->kind == HitKind::select_row) {
                active_tab_ = (active_tab_ == 0) ? 6 : 0;
                trigger_visual_pulse(1, -1, -1, kCyan, L"pve: switched detail view");
                return;
            }
            break;
        case K::siem_soc:
            if (it->kind == HitKind::select_row && it->arg0 == 0) {
                selected_row_[0] = std::max(0, it->arg1);
                handle_scene_action(10, 0);
                return;
            }
            break;
        case K::bgp_topology:
            if (it->kind == HitKind::select_node) {
                selected_node_ = it->arg0;
                if (it->arg0 == 0) {
                    execute_interactive_command(bgp_flapping_ ? L"bgp recover" : L"bgp flap");
                } else {
                    execute_interactive_command(L"show bgp summary");
                }
                return;
            }
            break;
        case K::postgres_kafka:
            if (it->kind == HitKind::select_row && it->arg0 == 1) {
                const int p = std::clamp(it->arg1, 0, 7);
                kafka_lags_[static_cast<std::size_t>(p)] = std::max(0.0f, kafka_lags_[static_cast<std::size_t>(p)] * 0.45f);
                start_live_op(L"kafka: draining partition P-0" + std::to_wstring(p), kGreen, 65.0f);
                trigger_visual_pulse(1, p, -1, kGreen);
                return;
            }
            break;
        case K::argocd_gitops:
            if (it->kind == HitKind::select_node) {
                handle_scene_action(1, 0);
                return;
            }
            break;
        case K::ceph_nvme_san:
            if (it->kind == HitKind::select_node) {
                selected_node_ = it->arg0;
                handle_scene_action(4, 0);
                return;
            }
            break;
        case K::dns_anycast:
            if (it->kind == HitKind::select_node) {
                selected_node_ = it->arg0;
                handle_scene_action(5, 0);
                return;
            }
            break;
        case K::terraform_ansible:
            if (it->kind == HitKind::select_node) {
                selected_node_ = it->arg0;
                handle_scene_action(2, 0);
                return;
            }
            break;
        case K::otel_tracing:
            if (it->kind == HitKind::select_node) {
                selected_node_ = it->arg0;
                otel_trace_idx_ = (otel_trace_idx_ + 1) % 4;
                trigger_visual_pulse(1, -1, selected_node_, kCyan, L"tempo: switched trace waterfall");
                return;
            }
            break;
        case K::vault_pki_hsm:
            if (it->kind == HitKind::select_row) {
                handle_scene_action(11, 0);
                return;
            }
            break;
        case K::ebpf_xdp_ddos:
            if (it->kind == HitKind::select_row || it->kind == HitKind::select_xdp_stage) {
                xdp_attack_boost_ = 6.0f;
                trigger_visual_pulse(0, -1, -1, kRed, L"xdp: mitigating synthetic SYN burst");
                return;
            }
            break;
        case K::bmc_ipmi_rack:
            if (it->kind == HitKind::select_node) {
                selected_node_ = it->arg0;
                handle_scene_action(8, 0);
                return;
            }
            break;
        default:
            break;
        }
        break;
    }
}

void LiveSceneSession::on_mouse_wheel(int px, int py, int delta_notches) {
    mouse_x_ = static_cast<float>(px) / dpi_scale_;
    mouse_y_ = static_cast<float>(py) / dpi_scale_;
    if (desk_.editing || desk_.menu.x >= 0) return;
    const bool over_console = console_open_ && std::any_of(zones_.begin(), zones_.end(), [&](const auto& zone) {
        const auto& r = zone.rect;
        return zone.kind == live_detail::HitKind::none && zone.arg0 == 1 && mouse_x_ >= r.left && mouse_x_ <= r.right
            && mouse_y_ >= r.top && mouse_y_ <= r.bottom;
    });
    if (over_console) {
        console_scroll_ = std::clamp(console_scroll_ + delta_notches * 2, 0,
                                     std::max(0, static_cast<int>(console_lines_.size()) - console_visible_rows_));
        return;
    }
    if (workspaces::lookup(scene_)) {
        const float lw = static_cast<float>(phys_w_) / dpi_scale_;
        const float nav_w = (lw >= 880.0f) ? std::min(242.0f, lw * 0.19f) : 0.0f;
        if (is_editor_workspace(scene_) && active_tab_ == 0 && mouse_x_ > nav_w + 6.0f && mouse_y_ > 74.0f) {
            editor_.scroll_line = std::clamp(editor_.scroll_line - delta_notches * 2, 0, 96);
            return;
        }
        dismiss_editor_completion();
        selected_row_[0] = std::clamp(selected_row_[0] - delta_notches, 0, 23);
        return;
    }
    int pane = -1;
    for (int i = 0; i < 4; ++i) {
        const auto& pr = pane_rects_[static_cast<std::size_t>(i)];
        if (pr.right > pr.left && pr.bottom > pr.top &&
            mouse_x_ >= pr.left && mouse_x_ <= pr.right &&
            mouse_y_ >= pr.top && mouse_y_ <= pr.bottom) {
            pane = i;
            break;
        }
    }
    if (pane < 0) {
        const float w = static_cast<float>(phys_w_) / dpi_scale_;
        const float h = static_cast<float>(phys_h_) / dpi_scale_;
        if (scene_ == boss_key::LiveSceneKind::tmux_sre) {
            const int col = (mouse_x_ >= w * 0.5f) ? 1 : 0;
            const int row = (mouse_y_ >= h * 0.52f) ? 2 : 0;
            pane = col + row;
        } else if (scene_ == boss_key::LiveSceneKind::wireshark_dpi) {
            pane = (mouse_y_ < h * 0.48f) ? 0 : ((mouse_y_ < h * 0.74f) ? 1 : 2);
        } else if (scene_ == boss_key::LiveSceneKind::siem_soc ||
                   scene_ == boss_key::LiveSceneKind::terraform_ansible ||
                   scene_ == boss_key::LiveSceneKind::vault_pki_hsm) {
            pane = (mouse_y_ >= h * 0.60f) ? 2 : ((mouse_x_ >= w * 0.55f) ? 1 : 0);
        } else if (scene_ == boss_key::LiveSceneKind::perf_flamegraph) {
            pane = (mouse_y_ < h * 0.56f) ? 0 : ((mouse_x_ < w * 0.62f) ? 1 : 2);
        } else {
            pane = (mouse_x_ >= w * 0.5f) ? 1 : 0;
        }
    }
    pane = std::clamp(pane, 0, 3);
    active_pane_ = pane;
    int& off = scroll_offset_[static_cast<std::size_t>(pane)];
    off = std::clamp(off - delta_notches * 2, 0, 60);
}

void LiveSceneSession::execute_interactive_command(std::wstring override_cmd) {
    using namespace live_detail;
    const bool complete = !raw_typing_mode_ && !cmd_template_.empty() && !cmd_input_.empty()
                       && cmd_template_.starts_with(cmd_input_) && cmd_cursor_from_end_ == 0;
    const std::wstring raw = !override_cmd.empty() ? override_cmd : complete ? cmd_template_ : cmd_input_;
    const auto first = raw.find_first_not_of(L" \t");
    if (first == std::wstring::npos) {
        cmd_input_.clear();
        cmd_cursor_from_end_ = 0;
        return;
    }
    const std::wstring cmd = raw.substr(first, raw.find_last_not_of(L" \t") - first + 1);
    const auto& e = env();

    if (!raw.empty() && (cmd_history_.empty() || cmd_history_.back() != raw)) {
        cmd_history_.push_back(raw);
        if (cmd_history_.size() > 64) cmd_history_.erase(cmd_history_.begin());
    }
    cmd_history_pos_ = -1;

    std::wstring low = cmd;
    for (wchar_t& ch : low) ch = static_cast<wchar_t>(std::towlower(ch));

    auto starts = [&](std::wstring_view pfx) { return low.rfind(pfx, 0) == 0; };
    auto has = [&](std::wstring_view sub) { return low.find(sub) != std::wstring::npos; };
    auto is_command = [&](std::wstring_view name) {
        return low.starts_with(name) && (low.size() == name.size() || low[name.size()] == L' ');
    };
    auto arg_after = [&](std::wstring_view kw) -> std::wstring {
        const std::size_t pos = low.find(kw);
        if (pos == std::wstring::npos) return {};
        std::size_t i = pos + kw.size();
        while (i < cmd.size() && cmd[i] == L' ') ++i;
        return cmd.substr(i);
    };

    cmd_cursor_from_end_ = 0;
    if (low == L"clear" || low == L"cls") {
        pending_report_.clear();
        console_lines_.clear();
        console_scroll_ = 0;
        cli_history_.clear();
        cmd_input_.clear();
        cmd_template_.clear();
        cmd_template_pos_ = 0;
        return;
    }

    flush_report(64);
    const std::wstring prompt_line = console_prompt() + cmd;
    const float width = static_cast<float>(phys_w_) / dpi_scale_;
    const auto columns = width > 0 ? static_cast<std::size_t>(std::max(32.f,(width-48)/7.f)) : 160u;
    for (std::size_t i=0;i<prompt_line.size();i+=columns)
        push_console_line((i?L"  ":L"")+prompt_line.substr(i,columns),console_profile().accent);
    cli_history_.push_back(prompt_line);

    auto emit = [&](const std::wstring& s, std::uint32_t col = kTextNormal) {
        push_console_line(s, col);
        cli_history_.push_back(s);
    };

    // --- Real interactive commands that mutate the live system state ---
    if (low == L"help" || low == L"?") {
        ensure_reports();
        emit(console_profile().title, kSky);
        const int offset = workspaces::lookup(scene_) ? selected_row_[0]%4*12 : 0;
        for (int i : {0,1,3,6,10}) emit(reports_[offset+i], kTextNormal);
        if (workspaces::lookup(scene_)) workspace_command(cmd);
        else {
            emit(quick_console_command(),kCyan);
            emit(L"pause   resume   history   clear   theme   dc   next   prev",kTextMuted);
        }
        emit(L"Tab: complete   Up/Down: history   F6: input mode   Esc: close",kTextMuted);
    } else if (run_report(cmd)) {
        // Recognized reports stay entirely local.
    } else if (workspaces::lookup(scene_)) {
        workspace_command(cmd);
    } else if (low == L"filter" || starts(L"filter ") || starts(L"grep ")) {
        const std::wstring f = starts(L"grep ") ? arg_after(L"grep") : arg_after(L"filter");
        const std::wstring f_low = low.substr(cmd.size() - f.size());
        if (f.empty() || f_low == L"clear" || f_low == L"off" || f_low == L"reset") {
            active_filter_.clear();
            emit(L"[filter] Cleared active display filter (showing all streams)", kGreen);
            trigger_visual_pulse(0, -1, -1, kGreen, L"filter cleared");
        } else {
            active_filter_ = f;
            scroll_offset_[0] = 0;
            selected_row_[0] = 0;
            emit(L"[filter] Applied live filter: \"" + active_filter_ + L"\"", kGreen);
            trigger_visual_pulse(0, 0, -1, kCyan, L"filter: " + active_filter_);
        }
    } else if (starts(L"pane ")) {
        const int p = std::clamp(_wtoi(arg_after(L"pane").c_str()), 0, 3);
        active_pane_ = p;
        emit(L"[ui] Focused pane #" + std::to_wstring(p), kSky);
        trigger_visual_pulse(p, -1, -1, kSky, L"pane #" + std::to_wstring(p) + L" focused");
    } else if (starts(L"tab ")) {
        const int t = std::max(0, _wtoi(arg_after(L"tab").c_str()));
        active_tab_ = t;
        emit(L"[ui] Switched view tab -> #" + std::to_wstring(t), kSky);
        trigger_visual_pulse(-1, -1, -1, kSky, L"tab #" + std::to_wstring(t));
    } else if (starts(L"node ") || starts(L"focus ")) {
        const std::wstring arg = starts(L"node ") ? arg_after(L"node") : arg_after(L"focus");
        const int n = std::max(0, _wtoi(arg.c_str()) - (arg.find_first_not_of(L"0123456789") == std::wstring::npos && _wtoi(arg.c_str()) > 0 ? 1 : 0));
        active_pane_ = 0;
        selected_node_ = n;
        emit(L"[ui] Focused node #" + std::to_wstring(selected_node_ + 1), kCyan);
        trigger_visual_pulse(0, -1, selected_node_, kCyan, L"node #" + std::to_wstring(selected_node_ + 1));
    } else if (starts(L"sort ")) {
        const std::wstring arg = arg_after(L"sort");
        std::wstring al = arg;
        for (wchar_t& ch : al) ch = static_cast<wchar_t>(std::towlower(ch));
        if (al.find(L"mem") != std::wstring::npos) sort_mode_ = 1;
        else if (al.find(L"pid") != std::wstring::npos) sort_mode_ = 2;
        else sort_mode_ = 0;
        emit(L"[btop] Process sort -> " + std::wstring(sort_mode_ == 0 ? L"CPU%" : (sort_mode_ == 1 ? L"MEM%" : L"PID")), kSky);
        trigger_visual_pulse(0, -1, -1, kSky);
    } else if (starts(L"note ")) {
        const std::wstring txt = arg_after(L"note");
        const int row = desk_row();
        desk_.notes[static_cast<std::size_t>(row)] = txt;
        emit(L"[note] Saved note on item #" + std::to_wstring(row + 1) + L": " + txt, kGreen);
        trigger_visual_pulse(active_pane_, row, -1, kGreen, L"note updated");
    } else if (starts(L"layout ")) {
        const int lay = std::clamp(_wtoi(arg_after(L"layout").c_str()), 0, 5);
        change_layout(lay);
        emit(L"[ui] Switched workspace layout -> #" + std::to_wstring(lay), kSky);
    } else if (low == L"15m" || low == L"1h" || low == L"6h" || low == L"24h" || starts(L"range ")) {
        if (has(L"15m")) timeframe_idx_ = 0;
        else if (has(L"24h")) timeframe_idx_ = 3;
        else if (has(L"6h")) timeframe_idx_ = 2;
        else timeframe_idx_ = 1;
        static constexpr const wchar_t* kTfNames[] = {L"Last 15m", L"Last 1h", L"Last 6h", L"Last 24h"};
        emit(L"[grafana] Time range updated -> " + std::wstring(kTfNames[timeframe_idx_]), kCyan);
        trigger_visual_pulse(-1, -1, -1, kCyan, L"range: " + std::wstring(kTfNames[timeframe_idx_]));
    } else if (low == L"zoom" || starts(L"zoom ")) {
        const std::wstring sym = starts(L"zoom ") ? arg_after(L"zoom") : L"aesni";
        std::wstring sl = sym;
        for (wchar_t& ch : sl) ch = static_cast<wchar_t>(std::towlower(ch));
        if (sl == L"reset" || sl == L"all") {
            flame_zoom_depth_ = 0; flame_zoom_x0_ = 0.0f; flame_zoom_x1_ = 1.0f;
            emit(L"[perf] Flamegraph zoom reset to 100%", kSky);
            trigger_visual_pulse(0, -1, -1, kSky, L"perf: zoom reset");
        } else {
            bool matched = false;
            for (const auto& fn : flame_nodes_) {
                std::wstring fl = fn.symbol;
                for (wchar_t& ch : fl) ch = static_cast<wchar_t>(std::towlower(ch));
                if (fl.find(sl) != std::wstring::npos) {
                    flame_zoom_depth_ = std::max(0, fn.depth - 1);
                    flame_zoom_x0_ = fn.x0;
                    flame_zoom_x1_ = fn.x1;
                    emit(L"[perf] Zoomed flamegraph -> " + fn.symbol, kAmber);
                    trigger_visual_pulse(0, -1, -1, kAmber, L"zoom: " + fn.symbol);
                    matched = true;
                    break;
                }
            }
            if (!matched) emit(L"[perf] No matching symbol for \"" + sym + L"\"", kAmber);
        }
    } else if (starts(L"trace ")) {
        const int idx = std::clamp(_wtoi(arg_after(L"trace").c_str()) - 1, 0, 3);
        handle_scene_action(13, idx);
        emit(L"[tempo] Loaded distributed trace T" + std::to_wstring(idx + 1), kCyan);
        trigger_visual_pulse(1, 0, -1, kCyan, L"tempo: trace T" + std::to_wstring(idx + 1));
    } else if (starts(L"pop ")) {
        const int idx = std::clamp(_wtoi(arg_after(L"pop").c_str()), 0, 7);
        selected_node_ = idx;
        active_pane_ = 0;
        emit(L"[anycast] Focused edge PoP #" + std::to_wstring(idx + 1), kCyan);
        trigger_visual_pulse(0, -1, idx, kCyan, L"anycast: PoP #" + std::to_wstring(idx + 1));
    } else if (low == L"pause" || low == L"hold") {
        paused_ = true;
        emit(L"[stream] Telemetry stream paused.", kAmber);
        trigger_visual_pulse(-1, -1, -1, kAmber, L"telemetry paused");
    } else if (low == L"resume" || low == L"unpause") {
        paused_ = false;
        emit(L"[stream] Telemetry stream resumed.", kGreen);
        trigger_visual_pulse(-1, -1, -1, kGreen, L"telemetry resumed");
    } else if (low == L"theme" || starts(L"theme ")) {
        palette_idx_ = (palette_idx_ + 1) % kPaletteCount;
        brushes_.clear();
        emit(L"[ui] Switched operator palette -> " + std::wstring(get_palette(palette_idx_).name), kSky);
    } else if (low == L"dc" || starts(L"dc ") || starts(L"context")) {
        env_idx_ = (env_idx_ + 1) % kEnvProfileCount;
        reset_simulation_data();
        console_open_ = true;
        emit(L"[ctx] Switched datacenter context -> " + std::wstring(env().cluster) + L" (" + env().region + L")", kSky);
        return;
    } else if (low == L"next") {
        const int cur = (static_cast<int>(scene_) % boss_key::kLiveSceneCount) + 1;
        set_scene(static_cast<boss_key::LiveSceneKind>(cur), variant_ + 1);
        return;
    } else if (low == L"prev") {
        const int cur = ((static_cast<int>(scene_) + boss_key::kLiveSceneCount - 2) % boss_key::kLiveSceneCount) + 1;
        set_scene(static_cast<boss_key::LiveSceneKind>(cur), variant_ + 1);
        return;
    } else if (starts(L"kill ") || low == L"kill") {
        const std::wstring arg = arg_after(L"kill");
        const int target_pid = arg.empty() ? (procs_.empty() ? 4182 : procs_[0].pid) : _wtoi(arg.c_str());
        bool found = false;
        for (auto& pr : procs_) {
            if (pr.pid == target_pid) {
                const int new_pid = 10000 + next_rand_int(100, 8900);
                emit(L"[systemd] SIGTERM -> pid " + std::to_wstring(pr.pid) + L" (" + pr.user + L"); respawned as pid " + std::to_wstring(new_pid), kAmber);
                pr.pid = new_pid;
                pr.cpu = 8.0f + next_rand01() * 14.0f;
                found = true;
                break;
            }
        }
        if (!found) emit(L"bash: kill: (" + std::to_wstring(target_pid) + L") - No such process (try: ps)", kRed);
    } else if (is_command(L"stress") || is_command(L"stress-ng") || is_command(L"inject load")) {
        for (float& c : cpu_cores_) c = std::clamp(c + 34.0f, 65.0f, 99.0f);
        if (!series_cpu_.empty()) series_cpu_.back() = 93.4f;
        if (!series_lat_p99_.empty()) series_lat_p99_.back() = 64.2f;
        if (!series_err_.empty()) series_err_.back() = 0.78f;
        alerts_.insert(alerts_.begin(), LiveAlertEntry{L"FIRING", kRed, L"LoadSpikeDetected", L"synthetic load burst cpu=93.4% p99=64.2ms"});
        if (alerts_.size() > 10) alerts_.pop_back();
        emit(L"[stress-ng] Injected 16-worker CPU/IO burst across cluster -> CPU 93.4%, P99 64.2ms", kAmber);
    } else if (is_command(L"alert ack") || is_command(L"alert silence")) {
        for (auto& al : alerts_) {
            if (al.state == L"FIRING" || al.state == L"PENDING") {
                al.state = L"SILENCED";
                al.col = kTextMuted;
            }
        }
        emit(L"[alertmanager] Silenced all active FIRING/PENDING alerts (duration=2h, author=ops)", kGreen);
    } else if (is_command(L"block") || is_command(L"nft add")) {
        std::wstring ip = has(L"block ") ? arg_after(L"block ") : arg_after(L"nft add");
        if (ip.empty()) ip = L"194.26.135.88/32";
        const int next_h = nft_rules_.empty() ? 150 : nft_rules_.back().handle + 4;
        nft_rules_.insert(nft_rules_.begin(), LiveNftRule{
            next_h, L"prerouting", L"DROP", kRed, 14ULL, 1680ULL,
            L"ip saddr " + ip + L" counter comment \"manual-soc-block\""
        });
        if (nft_rules_.size() > 12) nft_rules_.pop_back();
        emit(L"[nftables] Inserted handle #" + std::to_wstring(next_h) + L": DROP ip saddr " + ip + L" (atomic commit OK)", kRed);
    } else if (is_command(L"kubectl") && (has(L" scale ") || has(L" create "))) {
        const int suffix = next_rand_int(1000, 9999);
        const std::wstring pname = L"ledger-engine-6b4d9-r" + std::to_wstring(suffix);
        pods_.insert(pods_.begin(), LivePodEntry{
            L"prod-core", pname, L"0/1", L"ContainerCreating", kCyan, 0, L"180m/512M",
            L".4." + std::to_wstring(next_rand_int(100, 240)), L"w-0" + std::to_wstring(next_rand_int(1, 9))
        });
        emit(L"deployment.apps/ledger-engine scaled -> scheduling pod/" + pname + L" (ContainerCreating -> Running)", kGreen);
    } else if (is_command(L"kubectl") && (has(L" restart ") || has(L" delete "))) {
        bool healed = false;
        for (auto& pod : pods_) {
            if (pod.col == kRed || pod.col == kAmber) {
                pod.status = L"ContainerCreating";
                pod.ready = L"0/1";
                pod.col = kCyan;
                pod.restarts = 0;
                emit(L"pod \"" + pod.name + L"\" deleted -> recreated by ReplicaSet (healing)", kGreen);
                healed = true;
                break;
            }
        }
        if (!healed && !pods_.empty()) {
            pods_[0].status = L"ContainerCreating";
            pods_[0].col = kCyan;
            emit(L"pod \"" + pods_[0].name + L"\" rolling restart initiated", kCyan);
        }
    } else if ((is_command(L"argocd app sync") || is_command(L"argocd sync")) && !has(L"--dry-run")) {
        handle_scene_action(1, 0);
        emit(L"Name:               argocd/prod-ledger-core");
        emit(L"Operation:          Sync");
        emit(L"Phase:              Running");
    } else if (is_command(L"terraform apply") || (is_command(L"ansible-playbook") && !has(L"--check"))) {
        handle_scene_action(2, 0);
        tf_plan_lines_.push_back(L"  + resource \"aws_security_group_rule\" \"ops_auto_" + std::to_wstring(next_rand_int(10, 99)) + L"\" { cidr = \"" + std::wstring(e.subnet) + L".0.0/16\" }");
        emit(L"Plan: +4 to add, ~4 to change, 0 to destroy · Rolling Ansible rollout started (24 hosts)", kGreen);
    } else if (is_command(L"vault issue")) {
        std::wstring cn = arg_after(L"issue");
        if (cn.empty()) cn = L"svc-" + std::to_wstring(next_rand_int(10, 99)) + L"." + e.domain;
        wchar_t ser[32]{};
        std::swprintf(ser, std::size(ser), L"4a:91:f9:%02x:%02x:%02x", next_rand_int(10, 250), next_rand_int(10, 250), next_rand_int(10, 250));
        certs_.insert(certs_.begin(), LiveCertEntry{
            ser, cn, L"EC-P384", L"24h 00m", L"VALID", kGreen,
            L"8A:1F:44:C9:02:E1:77:B3:91:0A:55:2E:F4:19:C0:88"
        });
        ++vault_leases_;
        emit(L"[vault] Issued mTLS cert CN=" + cn + L" serial=" + std::wstring(ser) + L" TTL=24h", kGreen);
    } else if (is_command(L"vault revoke")) {
        const int sc = std::clamp(selected_row_[0], 0, std::max(0, static_cast<int>(certs_.size()) - 1));
        if (!certs_.empty()) {
            certs_[static_cast<std::size_t>(sc)].status = L"REVOKED";
            certs_[static_cast<std::size_t>(sc)].col = kRed;
            certs_[static_cast<std::size_t>(sc)].ttl = L"REVOKED";
            emit(L"[vault] Revoked certificate " + certs_[static_cast<std::size_t>(sc)].cn + L" (CRL + OCSP updated)", kRed);
        }
    } else if (is_command(L"vault rotate")) {
        handle_scene_action(3, 0);
        emit(L"[vault] Rotated transit/keys/ledger-aes256-gcm96 -> key_version=" + std::to_wstring(vault_key_ver_), kGreen);
    } else if (is_command(L"bgp flap")) {
        bgp_flapping_ = true;
        bgp_flap_timer_ = 5.0f;
        selected_node_ = 0;
        active_pane_ = 0;
        emit(L"[bird2] BFD session down on 185.44.12.1 (AS174) -> reconverging via AS3356 (5s)", kAmber);
        trigger_visual_pulse(0, -1, 0, kRed, L"bird2: BFD DOWN AS174 -> failover AS3356");
    } else if (is_command(L"bgp recover") || is_command(L"clear bgp") || is_command(L"no shutdown")) {
        bgp_flapping_ = false;
        bgp_flap_timer_ = 0.0f;
        selected_node_ = 0;
        emit(L"[bird2] BGP peer 185.44.12.1 (AS174) restored -> Established (938,412 pfx)", kGreen);
        trigger_visual_pulse(0, -1, 0, kGreen, L"bird2: AS174 Established (938k pfx)");
    } else if (is_command(L"alert fire")) {
        alerts_.insert(alerts_.begin(), LiveAlertEntry{L"FIRING", kRed, L"ManualSyntheticAlert", L"svc=envoy-edge triggered via ops-cli"});
        if (alerts_.size() > 10) alerts_.pop_back();
        emit(L"[alertmanager] Fired synthetic alert ManualSyntheticAlert -> state=FIRING", kRed);
        trigger_visual_pulse(1, 0, -1, kRed, L"alertmanager: FIRING ManualSyntheticAlert");
    } else if (starts(L"qm migrate ") || starts(L"vzdump ") || starts(L"zfs snapshot ")) {
        const std::wstring ttype = starts(L"qm migrate ") ? L"qmigrate (live)" : (starts(L"vzdump ") ? L"vzdump (PBS)" : L"zfs-snapshot");
        const std::wstring ttgt = starts(L"qm migrate ") ? arg_after(L"qm migrate") : (starts(L"vzdump ") ? arg_after(L"vzdump") : arg_after(L"zfs snapshot"));
        pve_tasks_.insert(pve_tasks_.begin(), PveTaskEntry{
            current_clock_hms(), L"pve-01", L"root@pam", ttype, ttgt.empty() ? L"VM 102" : ttgt,
            L"RUNNING (triggered)", kCyan
        });
        if (pve_tasks_.size() > 10) pve_tasks_.pop_back();
        if (starts(L"vzdump ")) backup_pct_ = 6.0f;
        active_pane_ = 2;
        start_live_op(L"pve: " + ttype, kCyan, 36.0f);
        emit(L"[pve] Started task " + ttype + L" target=" + (ttgt.empty() ? L"VM 102" : ttgt), kGreen);
        trigger_visual_pulse(2, 0, -1, kCyan, L"pve: " + ttype + L" started");
    } else if (is_command(L"kafka rebalance") || is_command(L"kafka drain")) {
        for (float& kl : kafka_lags_) kl = std::max(0.0f, kl * 0.35f);
        active_pane_ = 1;
        start_live_op(L"kafka: consumer group rebalance", kGreen, 52.0f);
        emit(L"[kafka] Rebalanced risk-engine-cg across 6 brokers -> consumer lag drained", kGreen);
        trigger_visual_pulse(1, -1, -1, kGreen, L"kafka: lag drained");
    } else if (is_command(L"xdp attack")) {
        xdp_attack_boost_ = 8.0f;
        active_pane_ = 0;
        emit(L"[xdp] SYN/UDP flood burst detected on eth0 -> XDP_DROP ramping to 18.4 Mpps!", kRed);
        trigger_visual_pulse(0, -1, 2, kRed, L"xdp: SYN/UDP flood 18.4 Mpps!");
    } else if (is_command(L"xdp reset") || is_command(L"xdp flush")) {
        handle_scene_action(7, 0);
        emit(L"[bpftool] Cleared per-CPU XDP_DROP counters on prog_id=412", kCyan);
        trigger_visual_pulse(0, -1, 2, kCyan);
    } else if (is_command(L"ipmi fan")) {
        fan_boost_rpm_ = 2800.0f;
        sel_entries_.push_front(L"01e8 | " + current_clock_hms() + L" | Fan #0x11          | Manual Override | 9640 RPM");
        emit(L"[ipmitool] Raw 0x30 0x30 0x02 0xff 0x55 -> Chassis fans boosted to 9640 RPM", kCyan);
        trigger_visual_pulse(1, -1, selected_node_, kCyan, L"ipmi: fans 9640 RPM");
    } else if (is_command(L"ipmi rescan")) {
        handle_scene_action(8, 0);
        emit(L"SDR cache refreshed: 48 sensors OK", kTextNormal);
        trigger_visual_pulse(1, -1, selected_node_, kGreen);
    } else if (starts(L"select ") || starts(L"with ") || starts(L"explain ") || starts(L"insert ") ||
               starts(L"update ") || starts(L"vacuum") || is_command(L"pg select")) {
        const int npid = 15000 + next_rand_int(10, 900);
        const std::wstring qtxt = is_command(L"pg select") ? arg_after(L"pg ") : cmd;
        sql_queries_.insert(sql_queries_.begin(), LiveSqlQuery{
            npid, L"ops_ro", L"active", L"CPU / IndexScan", 11.4f, qtxt,
            L"Limit (cost=14.20..92.40 rows=50) (actual time=1.84..11.42 rows=50)",
            L"  -> Index Scan using idx_accounts_entity on ledger.accounts (shared hit=412)"
        });
        active_pane_ = 2;
        selected_row_[2] = 0;
        emit(L"[psql] Executed pid=" + std::to_wstring(npid) + L" (50 rows, 11.42 ms) -> added to pg_stat_activity & EXPLAIN", kGreen);
        trigger_visual_pulse(2, 0, -1, kGreen, L"psql: executed pid=" + std::to_wstring(npid));
    } else if (is_command(L"pg kill")) {
        if (sql_queries_.size() > 1) {
            const int kpid = sql_queries_[0].pid;
            sql_queries_.erase(sql_queries_.begin());
            emit(L"[psql] pg_terminate_backend(" + std::to_wstring(kpid) + L") = true", kAmber);
        }
    } else if (is_command(L"ceph osd deep-scrub") || is_command(L"zpool scrub")) {
        handle_scene_action(4, 0);
        emit(L"cluster: HEALTH_OK · 24/24 OSDs up+in · 512 PGs active+clean · zpool nvme-r10 ONLINE (0 err)", kGreen);
    } else if (is_command(L"flush dns") || is_command(L"pdns_control reload")) {
        handle_scene_action(5, 0);
        emit(L"Ok");
    } else if (starts(L"ping ")) {
        const std::wstring host = arg_after(L"ping");
        emit(L"PING " + host + L" (185.44.12.53) 56(84) bytes of data.", kSky);
        emit(L"64 bytes from " + host + L": icmp_seq=1 ttl=58 time=0.412 ms", kGreen);
        emit(L"64 bytes from " + host + L": icmp_seq=2 ttl=58 time=0.388 ms", kGreen);
        emit(L"--- " + host + L" ping statistics --- 2 transmitted, 2 received, 0% packet loss", kTextMuted);
    } else if (starts(L"echo ")) {
        emit(arg_after(L"echo "), kTextBright);
    } else if (low == L"ls" || starts(L"ls ")) {
        emit(L"drwxr-xr-x  ansible/   k8s-manifests/   terraform/   scripts/   tls-certs/", kSky);
        emit(L"-rw-r--r--  prod.tfvars   kubeconfig.yaml   bird.conf   nftables.conf   patroni.yml", kTextNormal);
    } else if (low == L"pwd") {
        std::wstring directory = console_profile().directory;
        if (directory.starts_with(L"~")) {
            const std::wstring user = console_profile().user;
            directory.replace(0, 1, user == L"root" ? L"/root" : L"/home/" + user);
        }
        if (!directory.empty()) emit(directory);
    } else if (low == L"whoami") {
        emit(console_profile().user);
    } else if (low == L"id") {
        const std::wstring user = console_profile().user;
        const std::wstring id = user == L"root" ? L"0" : L"1000";
        emit(L"uid=" + id + L"(" + user + L") gid=" + id + L"(" + user + L")");
    } else if (starts(L"uname")) {
        emit(L"Linux " + std::wstring(e.fqdn) + L" 6.8.12-4-lts #1 SMP PREEMPT_DYNAMIC x86_64 GNU/Linux", kTextNormal);
    } else if (low == L"date") {
        emit(current_date_iso() + L" " + current_clock_hms() + L" UTC+02:00", kCyan);
    } else if (low == L"history") {
        for (std::size_t i = 0; i < cmd_history_.size(); ++i) {
            emit(L"  " + std::to_wstring(i + 1) + L"  " + cmd_history_[i], kTextMuted);
        }
    } else if (low == L"ps" || starts(L"ps ")) {
        for (std::size_t i = 0; i < std::min<std::size_t>(6, procs_.size()); ++i) {
            wchar_t pl[128]{};
            std::swprintf(pl, std::size(pl), L"%6d %-9ls %5.1f%% %ls", procs_[i].pid, procs_[i].user.c_str(), procs_[i].cpu, procs_[i].cmd.c_str());
            emit(pl, kTextNormal);
        }
    } else if (low == L"run" || low == L"refresh" || low == L"sync" || low == L"apply" || low == L"scan") {
        using K = boss_key::LiveSceneKind;
        if (scene_ == K::argocd_gitops) handle_scene_action(1, 0);
        else if (scene_ == K::terraform_ansible) handle_scene_action(2, 0);
        else if (scene_ == K::vault_pki_hsm) handle_scene_action(3, 0);
        else if (scene_ == K::ceph_nvme_san || scene_ == K::proxmox_ceph) handle_scene_action(4, 0);
        else if (scene_ == K::dns_anycast) handle_scene_action(5, 0);
        else if (scene_ == K::ebpf_xdp_ddos) handle_scene_action(7, 0);
        else if (scene_ == K::bmc_ipmi_rack) handle_scene_action(8, 0);
        else start_live_op(L"ops: " + cmd, kCyan, 60.0f);
        emit(L"[ops] Executed \"" + cmd + L"\" on " + std::wstring(e.cluster), kGreen);
        trigger_visual_pulse(active_pane_, -1, selected_node_, kGreen);
    } else if (try_emit_rich_context_output(low)) {
        apply_command_visual_reaction(cmd, low);
    } else {
        if (scene_ == boss_key::LiveSceneKind::bgp_topology) {
            emit(L"syntax error, expecting <command>.", kAmber);
        } else {
            emit(L"bash: " + cmd.substr(0, cmd.find_first_of(L" \t")) + L": command not found", kAmber);
        }
    }

    if (is_command(L"block") || is_command(L"nft add")) {
        std::wstring ip = has(L"block ") ? arg_after(L"block ") : arg_after(L"nft add");
        if (ip.empty()) ip = L"194.26.135.88/32";
        xdp_blocked_cidrs_.insert(xdp_blocked_cidrs_.begin(), ip);
        if (xdp_blocked_cidrs_.size() > 6) xdp_blocked_cidrs_.pop_back();
        if (scene_ == boss_key::LiveSceneKind::ebpf_xdp_ddos) {
            xdp_show_map_dump_ = true;
            selected_row_[2] = 0;
            xdp_drop_pkts_ += 18420ULL;
        }
        trigger_visual_pulse(2, 0, -1, kRed, L"blocked " + ip);
    } else if (is_command(L"stress") || is_command(L"stress-ng") || is_command(L"inject load")) {
        if (scene_ == boss_key::LiveSceneKind::otel_tracing) otel_trace_idx_ = 3;
        trigger_visual_pulse(0, -1, -1, kRed, L"stress-ng: load burst active");
    } else if (is_command(L"kill")) {
        trigger_visual_pulse(0, 0, -1, kAmber, L"systemd: process respawned");
    } else if (is_command(L"alert ack") || is_command(L"alert silence")) {
        trigger_visual_pulse(1, -1, -1, kGreen, L"alertmanager: alerts silenced");
    } else if (is_command(L"kubectl") && (has(L" scale ") || has(L" create ") || has(L" restart ") || has(L" delete "))) {
        active_pane_ = 1;
        selected_row_[1] = 0;
        trigger_visual_pulse(1, 0, -1, kGreen, L"k8s: rollout active");
    } else if (is_command(L"vault issue") || is_command(L"vault revoke")) {
        active_pane_ = 0;
        trigger_visual_pulse(0, selected_row_[0], -1, is_command(L"vault issue") ? kGreen : kRed);
    }

    while (cli_history_.size() > 48) cli_history_.pop_front();
    push_custom_log(L"ops-cli", L"EXEC", kCyan, cmd);

    cmd_input_.clear();
    cmd_template_.clear();
    cmd_template_pos_ = 0;
}

void LiveSceneSession::apply_command_visual_reaction(const std::wstring& cmd, const std::wstring& low) {
    using namespace live_detail;
    using K = boss_key::LiveSceneKind;
    auto has = [&](std::wstring_view s) { return low.find(s) != std::wstring::npos; };
    auto extract_int_after = [&](std::wstring_view tok, int fallback) -> int {
        const auto pos = low.find(tok);
        if (pos == std::wstring::npos) return fallback;
        std::size_t i = pos + tok.size();
        while (i < low.size() && (low[i] < L'0' || low[i] > L'9')) ++i;
        if (i >= low.size()) return fallback;
        return _wtoi(low.c_str() + i);
    };

    switch (scene_) {
    case K::tmux_sre:
        if (has(L"kubectl") || has(L"crictl")) {
            active_pane_ = 1;
            trigger_visual_pulse(1, selected_row_[1], -1, kCyan, L"k9s: pods refreshed");
        } else if (has(L"journalctl") || has(L"dmesg") || has(L"systemctl")) {
            active_pane_ = 2;
            push_live_log();
            trigger_visual_pulse(2, -1, -1, kSky, L"journalctl: synced");
        } else if (has(L"ss ") || has(L"ip ") || has(L"ethtool") || has(L"lsof")) {
            active_pane_ = 3;
            trigger_visual_pulse(3, selected_row_[3], -1, kGreen, L"net: sockets inspected");
        } else {
            active_pane_ = 0;
            if (has(L"pmem") || has(L"free")) sort_mode_ = 1;
            else if (has(L"pcpu")) sort_mode_ = 0;
            trigger_visual_pulse(0, selected_row_[0], -1, kCyan, L"btop: telemetry sampled");
        }
        break;
    case K::wireshark_dpi:
        if (const auto y_pos = low.find(L" -y "); y_pos != std::wstring::npos) {
            std::wstring f = cmd.substr(y_pos + 4);
            while (!f.empty() && (f.front() == L' ' || f.front() == L'"' || f.front() == L'\'')) f.erase(f.begin());
            const auto end_tok = f.find_first_of(L" \"'");
            if (end_tok != std::wstring::npos) f.resize(end_tok);
            if (!f.empty()) active_filter_ = f;
        } else if (has(L"retrans") || has(L"dup_ack")) active_filter_ = L"retrans";
        else if (has(L"port 179") || has(L"bgp")) active_filter_ = L"bgp";
        else if (has(L"ospf")) active_filter_ = L"ospf";
        else if (has(L"port 443") || has(L"tls")) active_filter_ = L"tls";
        else if (has(L"http")) active_filter_ = L"http";
        else if (has(L"dns")) active_filter_ = L"dns";
        for (int i = 0; i < 3; ++i) push_live_packet();
        scroll_offset_[0] = 0;
        active_pane_ = 0;
        trigger_visual_pulse(0, -1, -1, kSky, L"eth0: +3 frames captured");
        break;
    case K::noc_grafana:
        if (has(L"[5m]") || has(L"[2m]")) timeframe_idx_ = 0;
        else if (has(L"range")) timeframe_idx_ = (timeframe_idx_ + 1) % 4;
        if (has(L"amtool") || has(L"alert")) {
            active_pane_ = 1;
            trigger_visual_pulse(1, 0, -1, kAmber, L"alertmanager: rules queried");
        } else {
            active_pane_ = 0;
            if (has(L"node_load") || has(L"9100")) selected_node_ = (selected_node_ + 1) % 36;
            trigger_visual_pulse(0, -1, selected_node_ % 36, kCyan, L"prometheus: query complete");
        }
        break;
    case K::proxmox_ceph:
        if (has(L"zfs") || has(L"zpool") || has(L"smartctl") || has(L"lsblk")) active_tab_ = 6;
        else if (has(L"ceph")) active_tab_ = 7;
        else if (has(L"firewall")) active_tab_ = 9;
        else if (has(L"corosync") || has(L"pvecm") || has(L"ha-manager")) active_tab_ = 3;
        else if (has(L"journalctl")) active_tab_ = 2;
        else if (has(L"qm ")) {
            active_tab_ = 0;
            if (has(L"101")) selected_row_[0] = 2;
            else if (has(L"102")) selected_row_[0] = 3;
            else if (has(L"104")) selected_row_[0] = 4;
            else if (has(L"108")) selected_row_[0] = 7;
        }
        active_pane_ = 1;
        trigger_visual_pulse(1, selected_row_[0], -1, kCyan, L"pve: view synced");
        break;
    case K::siem_soc:
        if (has(L"nft")) {
            active_pane_ = 2;
            trigger_visual_pulse(2, selected_row_[2], -1, kCyan, L"nftables: counters refreshed");
        } else {
            active_pane_ = 0;
            push_live_ids_event();
            trigger_visual_pulse(0, 0, -1, kAmber, L"suricata: event stream updated");
        }
        break;
    case K::bgp_topology:
        if (has(L"185.44.12.1")) selected_node_ = 0;
        else if (has(L"193.201.40.9")) selected_node_ = 1;
        else if (has(L"ospf")) selected_node_ = 2;
        else if (has(L"lacp") || has(L"ae0")) selected_node_ = 4;
        else if (has(L"vxlan") || has(L"evpn")) selected_node_ = 5;
        else selected_node_ = (selected_node_ + 1) % 8;
        active_pane_ = has(L"route") ? 1 : 0;
        trigger_visual_pulse(active_pane_, -1, selected_node_, kCyan, L"frr: RIB/topology updated");
        break;
    case K::postgres_kafka:
        if (has(L"kafka")) {
            active_pane_ = 1;
            int max_p = 0;
            for (int p = 1; p < 8; ++p) if (kafka_lags_[p] > kafka_lags_[max_p]) max_p = p;
            selected_row_[1] = max_p;
            trigger_visual_pulse(1, max_p, -1, kCyan, L"kafka: partition P-0" + std::to_wstring(max_p));
        } else if (has(L"patroni") || has(L"wal")) {
            active_pane_ = 0;
            wal_lsn_ += 16384ULL;
            trigger_visual_pulse(0, -1, -1, kGreen, L"patroni: WAL LSN " + format_lsn(wal_lsn_));
        } else {
            active_pane_ = 2;
            trigger_visual_pulse(2, selected_row_[2], -1, kSky, L"pg16: activity inspected");
        }
        break;
    case K::perf_flamegraph:
        if (has(L"strace")) {
            active_pane_ = 1;
            for (int k = 0; k < 3; ++k) push_live_log();
            trigger_visual_pulse(1, -1, -1, kCyan, L"strace: +3 syscalls");
        } else if (has(L"perf record") || has(L"bpftrace")) {
            variant_ = (variant_ + 1) % 999;
            build_flamegraph_nodes();
            flame_zoom_depth_ = 0; flame_zoom_x0_ = 0.0f; flame_zoom_x1_ = 1.0f;
            start_live_op(L"perf: sampling 999Hz DWARF", kAmber, 58.0f);
            trigger_visual_pulse(0, -1, -1, kAmber);
        } else {
            active_pane_ = 2;
            if (has(L"aesni")) handle_scene_action(15, 0);
            else if (has(L"exechash")) handle_scene_action(15, 1);
            else if (has(L"mlx5e")) handle_scene_action(15, 2);
            else if (has(L"hpack")) handle_scene_action(15, 3);
            trigger_visual_pulse(2, selected_row_[2], -1, kOrange, L"perf: profile inspected");
        }
        break;
    case K::argocd_gitops:
        if (has(L"diff")) { active_tab_ = 0; selected_node_ = 3; }
        else if (has(L"events") || has(L"history")) { active_tab_ = 2; push_live_log(); }
        else if (has(L"get ") || has(L"yaml")) { active_tab_ = 1; }
        else if (has(L"istio") || has(L"virtualservice")) { selected_node_ = 1; active_tab_ = 0; }
        active_pane_ = 1;
        trigger_visual_pulse(0, -1, selected_node_, kCyan, L"argocd: " + cmd.substr(0, std::min<std::size_t>(28, cmd.size())));
        break;
    case K::ceph_nvme_san:
        if (has(L"nvme") && has(L"n1")) {
            selected_node_ = extract_int_after(L"nvme", selected_node_) % 24;
            active_pane_ = 0;
        } else if (has(L"osd.")) {
            selected_node_ = extract_int_after(L"osd.", selected_node_) % 24;
            active_pane_ = 0;
        } else if (has(L"fio") || has(L"iotop")) {
            if (!series_iops_.empty()) series_iops_.back() = std::clamp(series_iops_.back() + 18.0f, 35.0f, 96.0f);
            osd_iops_[static_cast<std::size_t>(selected_node_ % 24)] = std::clamp(osd_iops_[static_cast<std::size_t>(selected_node_ % 24)] + 14.0f, 15.0f, 52.0f);
            start_live_op(L"fio: 4K randread benchmark", kCyan, 55.0f);
        } else if (has(L"pool") || has(L"rbd")) {
            active_pane_ = 3;
        }
        trigger_visual_pulse(active_pane_, -1, selected_node_ % 24, kCyan, L"ceph: osd." + std::to_wstring(selected_node_ % 24));
        break;
    case K::dns_anycast:
        if (has(L"dig ") || has(L"kdig") || has(L"drill")) {
            if (has(L"aaaa")) selected_row_[1] = 3;
            else if (has(L"https")) selected_row_[1] = 4;
            else if (has(L"caa")) selected_row_[1] = 6;
            else if (has(L"dnskey")) selected_row_[1] = 8;
            else selected_row_[1] = 2;
            push_custom_log(L"fra1-pop", L"NOERR", kGreen, L"CLIENT_QUERY CLI -> " + cmd.substr(0, std::min<std::size_t>(48, cmd.size())) + L" (0.29ms)");
            dns_qps_[static_cast<std::size_t>(selected_node_ % 8)] = std::clamp(dns_qps_[static_cast<std::size_t>(selected_node_ % 8)] + 6.0f, 10.0f, 98.0f);
            trigger_visual_pulse(2, selected_row_[1], selected_node_ % 8, kGreen, L"dnstap: query logged");
        } else {
            selected_node_ = (selected_node_ + 1) % 8;
            trigger_visual_pulse(0, -1, selected_node_, kCyan, L"anycast: PoP #" + std::to_wstring(selected_node_ + 1));
        }
        break;
    case K::terraform_ansible:
        if (has(L"eks")) selected_node_ = 1;
        else if (has(L"rds") || has(L"patroni")) selected_node_ = 2;
        else if (has(L"envoy") || has(L"alb")) selected_node_ = 3;
        else if (has(L"waf")) selected_node_ = 4;
        else if (has(L"dns")) selected_node_ = 5;
        else if (has(L"vpc")) selected_node_ = 0;
        active_pane_ = has(L"ansible") || has(L"awx") ? 1 : 0;
        trigger_visual_pulse(active_pane_, -1, selected_node_, kCyan, L"iac: state inspected");
        break;
    case K::otel_tracing:
        if (has(L"minduration") || has(L"slow")) otel_trace_idx_ = 1;
        else if (has(L"dropped") || has(L"error")) otel_trace_idx_ = 3;
        else if (has(L"auth")) { selected_node_ = 1; otel_trace_idx_ = 2; }
        else if (has(L"ledger") || has(L"grpcurl")) { selected_node_ = 2; otel_trace_idx_ = 0; }
        else if (has(L"redis")) selected_node_ = 6;
        else if (has(L"pg")) selected_node_ = 4;
        active_pane_ = 1;
        trigger_visual_pulse(1, selected_row_[1], selected_node_, kCyan, L"tempo: trace synced");
        break;
    case K::vault_pki_hsm:
        push_custom_log(L"vault-cli", L"AUDIT", kCyan, L"EXEC " + cmd.substr(0, std::min<std::size_t>(56, cmd.size())) + L" ok=true");
        active_pane_ = has(L"audit") ? 2 : 0;
        trigger_visual_pulse(active_pane_, selected_row_[0], -1, kAmber, L"vault: audit event recorded");
        break;
    case K::ebpf_xdp_ddos:
        if (has(L"map")) {
            xdp_show_map_dump_ = true;
            if (has(L"verdict")) selected_row_[2] = 2;
            else if (has(L"lpm") || has(L"block")) selected_row_[2] = 0;
            else if (has(L"syn")) selected_row_[2] = 1;
            else if (has(L"sample")) selected_row_[2] = 3;
            active_pane_ = 2;
        } else if (has(L"prog")) {
            xdp_show_map_dump_ = false;
            active_pane_ = 3;
        } else if (has(L"ethtool") || has(L"softirqs")) {
            active_pane_ = 1;
        }
        trigger_visual_pulse(active_pane_, selected_row_[2], -1, kCyan, L"bpftool: view updated");
        break;
    case K::bmc_ipmi_rack:
        if (has(L".99.11")) selected_node_ = 2;
        else if (has(L".99.12")) selected_node_ = 3;
        else if (has(L".99.21")) selected_node_ = 6;
        else if (has(L".99.41")) selected_node_ = 12;
        else if (has(L".99.51")) selected_node_ = 14;
        else if (has(L"pdu")) selected_node_ = 15;
        if (has(L"sel") || has(L"edac") || has(L"dmesg")) {
            push_live_log();
            active_pane_ = 2;
        } else {
            active_pane_ = 1;
        }
        trigger_visual_pulse(active_pane_, -1, selected_node_, kGreen, L"bmc: U" + std::to_wstring(42 - (selected_node_ % 16) * 2) + L" queried");
        break;
    default:
        break;
    }
}

void LiveSceneSession::dismiss_editor_completion() {
    editor_.typed_target.clear();
    editor_.typed_pos = 0;
}

std::wstring_view LiveSceneSession::editor_completion() const noexcept {
    if (raw_typing_mode_ || editor_.typed_pos >= editor_.typed_target.size()) return {};
    const auto rest = std::wstring_view(editor_.typed_target).substr(editor_.typed_pos);
    const auto word = [](wchar_t ch) { return std::iswalnum(ch) || ch == L'_' || ch >= 128; };
    const auto start = rest.find_first_not_of(L' ');
    if (start == std::wstring_view::npos) return rest;
    auto end = start + 1;
    if (word(rest[start])) {
        while (end < rest.size() && end - start < 12 && word(rest[end])) ++end;
    }
    return rest.substr(0, end);
}

std::wstring LiveSceneSession::next_editor_snippet(int obj_idx, int indent_spaces) {
    const auto* ws = workspaces::lookup(scene_);
    if (!ws) return L"";
    const int idx = std::clamp(obj_idx, 0, 23);
    const std::wstring obj = workspaces::label(*ws, idx);
    const std::wstring base = ws->objects[static_cast<std::size_t>(idx % 4)];
    const std::wstring sym = base.substr(0, base.find(L'.'));
    const std::wstring cls = env().cluster;
    const std::wstring shard = std::to_wstring(idx / 4 + 1);
    const std::wstring ttl = std::to_wstring(30 + ((idx + editor_.query_run_count) % 6) * 15);
    const std::wstring batch = std::to_wstring(128 + ((idx + editor_.query_run_count) % 5) * 64);
    const std::wstring pad(static_cast<std::size_t>(std::clamp(indent_spaces, 0, 8)), L' ');

    std::vector<std::wstring> pool;
    using K = boss_key::LiveSceneKind;
    if (scene_ == K::idea) {
        pool = {
            pad + L"val snapshot = repository.fetchLatest(CacheKey(\"" + obj + L"\", id)) ?: return Result.empty()",
            pad + L"metrics.timer(\"" + sym + L".resolve.ms\").record(elapsedMs)",
            pad + L"cache.put(key, snapshot.copy(verified = true, shard = " + shard + L"))",
            pad + L"require(snapshot.revision >= minRevision) { \"stale revision on " + cls + L"\" }",
            pad + L"val lease = lockManager.tryAcquire(\"" + obj + L"\", timeoutMs = 180L)",
            pad + L"if (lease == null) return Result.retryAfter(backoffMs = 50L)",
            pad + L"logger.debug(\"[" + obj + L"] hydrated {} entries from shard-{}\", batch.size, " + shard + L")",
            pad + L"val checksum = Hashing.crc32c(snapshot.payload).asInt()",
            pad + L"if (checksum != snapshot.expectedCrc) throw ChecksumMismatchException(key)",
            pad + L"auditTrail.append(AuditEvent.SYNC_OK, cluster = \"" + cls + L"\", entity = \"" + obj + L"\")",
            pad + L"val pending = store.findDirtySince(cutoff, limit = " + batch + L")",
            pad + L"pending.chunked(32).forEach { chunk -> dispatcher.enqueue(chunk) }",
            pad + L"circuitBreaker.onSuccess(durationNanos = System.nanoTime() - startedAt)",
            pad + L"val headers = mapOf(\"X-Cluster\" to \"" + cls + L"\", \"X-Shard\" to \"" + shard + L"\")",
            pad + L"withContext(Dispatchers.IO) { replicaClient.replicate(key, snapshot, headers) }",
            pad + L"val delta = currentWatermark.compareAndSet(prev, nextWatermark)",
            pad + L"if (!delta) metrics.counter(\"" + sym + L".cas.contention\").increment()",
            pad + L"val ttlDuration = Duration.ofSeconds(" + ttl + L"L)",
            pad + L"rateLimiter.consumeOrThrow(tenantId = ctx.tenant, permits = 1)",
            pad + L"// Guard against split-brain writes during " + cls + L" failover",
            pad + L"val quorumAck = replicas.count { it.acknowledge(snapshot.version) } >= 2",
            pad + L"check(quorumAck) { \"quorum not reached for " + obj + L"\" }",
            pad + L"span.setAttribute(\"shard.id\", " + shard + L"L).setAttribute(\"cache.hit\", false)",
            pad + L"return Result.success(snapshot)",
        };
    } else if (scene_ == K::sql) {
        const std::wstring tbl = L"dbo." + base;
        pool = {
            L"    AND t.updated_at >= DATEADD(hour, -" + shard + L", SYSUTCDATETIME())",
            L"    AND t.cluster = '" + cls + L"' AND t.is_deleted = 0",
            L"    HAVING COUNT(*) > 10 AND SUM(t.amount) > 0",
            L"    OPTION (MAXDOP 4, RECOMPILE);",
            L"SELECT TOP (" + batch + L") id, account_id, status, updated_at FROM " + tbl + L" WITH (NOLOCK) ORDER BY id DESC;",
            L"SELECT region, PERCENTILE_CONT(0.95) WITHIN GROUP (ORDER BY latency_ms) OVER (PARTITION BY region) AS p95 FROM " + tbl + L";",
            L"CREATE NONCLUSTERED INDEX IX_" + sym + L"_Updated ON " + tbl + L" (cluster, updated_at DESC) INCLUDE (status);",
            L"UPDATE STATISTICS " + tbl + L" WITH SAMPLE 25 PERCENT;",
            L"SELECT r.session_id, r.wait_type, r.wait_time, r.cpu_time FROM sys.dm_exec_requests AS r WHERE r.blocking_session_id <> 0;",
            L"WITH ranked AS (SELECT id, ROW_NUMBER() OVER (PARTITION BY account_id ORDER BY updated_at DESC) AS rn FROM " + tbl + L")",
            L"SELECT COUNT(*) AS active_rows, MAX(updated_at) AS last_seen FROM ranked WHERE rn = 1;",
            L"SELECT qs.execution_count, qs.total_elapsed_time / 1000 AS ms, SUBSTRING(st.text, 1, 80) FROM sys.dm_exec_query_stats AS qs;",
            L"MERGE " + tbl + L" AS dst USING staging_" + sym + L" AS src ON dst.id = src.id",
            L"WHEN MATCHED AND dst.checksum <> src.checksum THEN UPDATE SET dst.status = src.status, dst.updated_at = SYSUTCDATETIME();",
            L"BEGIN TRANSACTION; -- checkpoint batch " + obj + L" on " + cls,
            L"DELETE TOP (" + batch + L") FROM " + tbl + L"_archive WHERE created_at < DATEADD(day, -90, SYSUTCDATETIME());",
            L"COMMIT TRANSACTION;",
            L"SELECT database_id, log_reuse_wait_desc, recovery_model_desc FROM sys.databases WHERE name = '" + cls + L"';",
            L"EXEC sp_whoisactive @get_plans = 1, @get_locks = 1, @filter_type = 'database', @filter = '" + cls + L"';",
            L"SELECT index_id, avg_fragmentation_in_percent, page_count FROM sys.dm_db_index_physical_stats(DB_ID(), OBJECT_ID('" + tbl + L"'), NULL, NULL, 'LIMITED');",
            L"ALTER INDEX ALL ON " + tbl + L" REORGANIZE;",
            L"SELECT wait_type, waiting_tasks_count, wait_time_ms FROM sys.dm_os_wait_stats ORDER BY wait_time_ms DESC OFFSET 0 ROWS FETCH NEXT 10 ROWS ONLY;",
            L"DECLARE @cutoff DATETIME2 = DATEADD(minute, -" + ttl + L", SYSUTCDATETIME());",
            L"GO",
        };
    } else if (scene_ == K::notebook) {
        pool = {
            L"summary = df.groupby(['region', 'pool'])['p95'].agg(['mean', 'median', 'max', 'count']).round(2)",
            L"z_score = (df['p95'] - df['p95'].mean()) / df['p95'].std(ddof=0)",
            L"anomalies = df[z_score.abs() > 2.5].sort_values('p95', ascending=False)",
            L"print(f'[" + obj + L"] detected {len(anomalies)} outliers ({len(anomalies)/max(1,len(df)):.2%})')",
            L"rolling_p95 = df.set_index('ts')['p95'].rolling('15min').quantile(0.95).dropna()",
            L"corr_matrix = df[['p95', 'cpu', 'iops', 'err_rate']].corr(method='spearman').round(3)",
            L"pivot = df.pivot_table(index='region', columns='pool', values='p95', aggfunc='mean').fillna(0.0)",
            L"df['throughput_ratio'] = (df['iops'] / df['cpu'].clip(lower=1.0)).round(3)",
            L"baseline = df[df['cluster'] == '" + cls + L"']['p95'].quantile([0.50, 0.90, 0.95, 0.99])",
            L"baseline.to_frame(name='" + sym + L"_baseline_ms')",
            L"drift = (rolling_p95.iloc[-1] - rolling_p95.median()) / max(1e-6, rolling_p95.std())",
            L"assert drift < 3.0, f'latency drift alert on " + cls + L": {drift:.2f} sigma'",
            L"top_slow = df.nlargest(15, 'p95')[['ts', 'region', 'p95', 'err_rate']]",
            L"top_slow.reset_index(drop=True)",
            L"bucketed = pd.cut(df['p95'], bins=[0, 10, 25, 50, 100, np.inf]).value_counts().sort_index()",
            L"bucketed.to_frame('samples')",
            L"hourly_err = df.set_index('ts')['err_rate'].resample('1h').mean().mul(100).round(3)",
            L"print('peak hourly error rate (%):', hourly_err.max())",
            L"clean_df = df.dropna(subset=['p95', 'iops']).query('p95 > 0 and cpu <= 100')",
            L"out_file = f'artifacts/" + obj + L"_shard" + shard + L"_report.parquet'",
            L"clean_df.to_parquet(out_file, compression='zstd', index=False)",
            L"print('exported:', out_file, 'rows=', len(clean_df))",
            L"df.groupby('region')['err_rate'].mean().sort_values(ascending=False).head(5)",
            L"summary.style.background_gradient(cmap='viridis')",
        };
    } else if (scene_ == K::jobs) {
        pool = {
            pad + L"checkpoint = load_checkpoint(db, job='" + obj + L"', shard=" + shard + L")",
            pad + L"batch_rows = fetch_pending(db, after_id=checkpoint.last_id, limit=" + batch + L")",
            pad + L"if not batch_rows: log.info('[" + obj + L"] queue drained on %s', CLUSTER); return 0",
            pad + L"started = time.monotonic()",
            pad + L"processed, skipped = 0, 0",
            pad + L"for rec in batch_rows:",
            pad + L"    if not rec.is_valid(): skipped += 1; continue",
            pad + L"    apply_transition(db, rec, cluster=CLUSTER, ttl_sec=" + ttl + L")",
            pad + L"    processed += 1",
            pad + L"save_checkpoint(db, job='" + obj + L"', last_id=batch_rows[-1].id)",
            pad + L"db.commit()",
            pad + L"elapsed_ms = (time.monotonic() - started) * 1000.0",
            pad + L"metrics.observe_batch('" + sym + L"', processed=processed, elapsed_ms=elapsed_ms)",
            pad + L"log.info('[" + obj + L"] committed %d rows (skipped=%d) in %.1f ms', processed, skipped, elapsed_ms)",
            pad + L"if skipped > 0: log.warning('[" + obj + L"] routed %d malformed rows to dead-letter', skipped)",
            pad + L"with advisory_lock(db, key='" + obj + L":shard-" + shard + L"', timeout_sec=10):",
            pad + L"    prune_expired_tokens(db, older_than_sec=" + ttl + L" * 60)",
            pad + L"verify_replica_lag(cluster=CLUSTER, max_lag_ms=250)",
            pad + L"emit_heartbeat(worker='" + obj + L"', shard=" + shard + L", status='ok')",
            pad + L"retry_budget = max(0, retry_budget - 1)",
            pad + L"# Ensure idempotent replay if worker receives SIGTERM mid-batch",
            pad + L"signal.signal(signal.SIGTERM, handle_graceful_shutdown)",
            pad + L"assert processed >= 0 and elapsed_ms < 30000.0",
            pad + L"return processed",
        };
    } else if (scene_ == K::wiki) {
        pool = {
            L"Verify standby replication lag stays below 50 ms on " + cls + L" before cutover.",
            L"Confirm all synthetic health probes return HTTP 200 across eu-central and us-east PoPs.",
            L"Check Alertmanager silence window and ensure zero firing P1/P2 alerts on " + obj + L".",
            L"Drain canary batch-" + shard + L" (25% serial) and wait 120s for connection draining.",
            L"Capture pre-change snapshot checksum and attach ticket OPS-" + std::to_wstring(480 + idx) + L".",
            L"Validate TLS certificate expiry (> 14 days remaining) and OCSP stapling on edge ingress.",
            L"Run `terraform plan -target=module." + sym + L"` and confirm zero unexpected destroys.",
            L"Compare p95/p99 latency against 7-day rolling baseline (threshold: +12% max).",
            L"Verify consumer group lag on Kafka topic `" + sym + L".events` stays below 500 messages.",
            L"Confirm Vault transit key version matches active workload deployment manifest.",
            L"Rollback trigger: revert immediately if 5xx ratio exceeds 0.25% for 2 consecutive minutes.",
            L"Post-change audit: export diff summary and sign off in #sre-change-log.",
            L"Verify ZFS pool `" + cls + L"/nvme-r10` scrub status is ONLINE with 0 checksum errors.",
            L"Inspect BGP session state on AS174/AS3356 to confirm stable prefix count (> 930k).",
            L"Confirm dead-letter queue depth for " + obj + L" remains at 0 after replay.",
            L"Rotate short-lived operator credentials once maintenance window closes.",
            L"Document observed peak CPU/memory delta in quarterly capacity sheet.",
            L"Confirm DNSSEC RRSIG validity and SOA serial propagation across all 8 anycast PoPs.",
            L"Validate PostgreSQL WAL archiving throughput and standby replay LSN parity.",
            L"Update on-call escalation runbook revision for shard-" + shard + L" owners.",
            L"Notify downstream consumers of schema compatibility mode (BACKWARD_TRANSITIVE).",
            L"Archive verification logs to S3 compliance bucket (retention: 365 days).",
            L"Confirm automated backup verification job passed with exit code 0.",
            L"Mark change record `" + obj + L"` as VERIFIED and close maintenance alert.",
        };
    } else if (scene_ == K::merge) {
        pool = {
            pad + L"// resolved: keep incoming lock-free path with fallback guard",
            pad + L"const merged = reconcileEntries(headEntry, incomingEntry, { preferLatest: true });",
            pad + L"if (merged.version < headEntry.version) throw new ConflictError('" + obj + L"');",
            pad + L"const key = normalizeKey(\"" + obj + L"\", ctx.request.id);",
            pad + L"const cached = await ctx.cache.read(key, { allowStaleMs: 150 });",
            pad + L"if (cached && cached.etag === incomingEntry.etag) return cached;",
            pad + L"Telemetry.inc(\"" + sym + L".merge.resolved\", { shard: " + shard + L" });",
            pad + L"const result = await ctx.store.compareAndSwap(key, headEntry.etag, merged);",
            pad + L"if (!result.ok) return retryWithBackoff(() => load_" + sym + L"(ctx), 3);",
            pad + L"await ctx.audit.write({ action: 'merge.commit', file: '" + obj + L"', cluster: '" + cls + L"' });",
            pad + L"const diffKeys = Object.keys(incomingEntry.meta).filter(k => headEntry.meta[k] !== incomingEntry.meta[k]);",
            pad + L"logger.info('resolved %d metadata keys on %s', diffKeys.length, '" + obj + L"');",
            pad + L"ctx.cache.set(key, merged, { ttlSec: " + ttl + L", tags: ['" + sym + L"'] });",
            pad + L"if (ctx.flags.dryRun) return { ...merged, persisted: false };",
            pad + L"const checksum = crc32c(JSON.stringify(merged.payload));",
            pad + L"if (checksum !== merged.checksum) Telemetry.inc('" + sym + L".crc.repair');",
            pad + L"const latencyMs = performance.now() - startedAt;",
            pad + L"Telemetry.histogram('" + sym + L".reconcile.ms', latencyMs);",
            pad + L"return { status: 'merged', revision: merged.version, shard: " + shard + L" };",
            pad + L"// ensure idempotency key survives partial retry across AZs",
            pad + L"const idemKey = `idem:${ctx.tenant}:${key}`;",
            pad + L"if (await ctx.dedup.seen(idemKey)) return cached ?? merged;",
            pad + L"await ctx.dedup.mark(idemKey, { ttlSec: " + ttl + L" });",
            pad + L"export const MERGE_SCHEMA_VER = " + std::to_wstring(10 + idx) + L";",
        };
    } else {
        // VS Code (TypeScript / Node.js production services)
        pool = {
            pad + L"const metric = await telemetry.sample(\"" + cls + L"\", { shard: " + shard + L", timeoutMs: 250 });",
            pad + L"if (!metric.healthy) return fallback.resolve(ctx.request.id);",
            pad + L"await ctx.cache.set(normalizeKey(\"" + obj + L"\", id), metric, { ttlSec: " + ttl + L" });",
            pad + L"audit.record('" + sym + L".sync.ok', { node: ctx.node, latencyMs: metric.p95 });",
            pad + L"const controller = new AbortController();",
            pad + L"const timer = setTimeout(() => controller.abort(), 350);",
            pad + L"try { const res = await ctx.rpc.call('" + sym + L".Fetch', req, { signal: controller.signal }); }",
            pad + L"finally { clearTimeout(timer); }",
            pad + L"const batchIds = ids.slice(0, " + batch + L").filter(Boolean);",
            pad + L"const rows = await Promise.all(batchIds.map((id) => load_" + sym + L"(ctx, id)));",
            pad + L"const valid = rows.filter((entry): entry is CacheEntry => entry !== null);",
            pad + L"if (valid.length === 0) { Telemetry.inc('" + sym + L".empty_batch'); return 0; }",
            pad + L"const span = ctx.tracer.startSpan('" + sym + L".reconcile', { shard: " + shard + L" });",
            pad + L"span.setAttribute('cluster', '" + cls + L"').setAttribute('count', valid.length);",
            pad + L"const checksum = computeDigest(valid.map((v) => v.etag).join(':'));",
            pad + L"if (checksum === prevChecksum) return valid.length;",
            pad + L"await ctx.store.upsertBatch('" + obj + L"', valid, { idempotent: true });",
            pad + L"const lagMs = Date.now() - valid[0].updatedAt;",
            pad + L"if (lagMs > 500) logger.warn('[" + obj + L"] replication lag %dms on %s', lagMs, '" + cls + L"');",
            pad + L"// Backpressure guard: shed non-critical refreshes under high load",
            pad + L"if (ctx.loadFactor > 0.85 && !req.priority) return { skipped: true, reason: 'shed' };",
            pad + L"const nextRetryMs = Math.min(2000, 40 * (2 ** attempt) + jitterMs);",
            pad + L"Telemetry.gauge('" + sym + L".active_leases', activeLeases.size);",
            pad + L"return { updated: valid.length, checksum, ttlSec: " + ttl + L" };",
        };
    }

    const int n = static_cast<int>(pool.size());
    if (editor_.snippet_obj != idx || editor_.snippet_deck.size() != static_cast<std::size_t>(n) ||
        editor_.snippet_pos >= editor_.snippet_deck.size()) {
        editor_.snippet_obj = idx;
        editor_.snippet_deck.resize(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) editor_.snippet_deck[static_cast<std::size_t>(i)] = i;
        for (int i = n - 1; i > 0; --i) {
            const int j = next_rand_int(0, i);
            std::swap(editor_.snippet_deck[static_cast<std::size_t>(i)],
                      editor_.snippet_deck[static_cast<std::size_t>(j)]);
        }
        editor_.snippet_pos = 0;
    }
    const int pick = editor_.snippet_deck[editor_.snippet_pos++];
    return pool[static_cast<std::size_t>(std::clamp(pick, 0, n - 1))];
}

bool LiveSceneSession::handle_gui_key_down(WPARAM vk) {
    using namespace live_detail;
    const auto* ws = workspaces::lookup(scene_);
    if (!ws) return false;
    const int obj = std::clamp(selected_row_[0], 0, 23);

    if (is_editor_workspace(scene_) && active_tab_ == 0) {
        if (vk == VK_ESCAPE) {
            if (editor_.dirty) {
                dismiss_editor_completion();
                editor_.dirty = false;
                return true;
            }
            return false;
        }
        if (editor_.dirty) {
            auto& lines = editor_.custom_lines[static_cast<std::size_t>(obj)];
            if (lines.empty()) lines = build_editor_lines(obj);
            const auto trim_buffer = [&]() {
                constexpr std::size_t kMaxEditorLines = 96;
                while (lines.size() > kMaxEditorLines) {
                    if (editor_.cursor_line > static_cast<int>(lines.size()) / 2) {
                        lines.erase(lines.begin());
                        editor_.cursor_line = std::max(0, editor_.cursor_line - 1);
                        editor_.scroll_line = std::max(0, editor_.scroll_line - 1);
                    } else {
                        lines.pop_back();
                    }
                }
            };
            const auto infer_indent = [&](int line_idx) -> int {
                using K = boss_key::LiveSceneKind;
                if (scene_ == K::sql || scene_ == K::notebook || scene_ == K::wiki) return 0;
                for (int i = std::clamp(line_idx, 0, static_cast<int>(lines.size()) - 1); i >= 0; --i) {
                    const auto& s = lines[static_cast<std::size_t>(i)];
                    if (s.empty()) continue;
                    int sp = 0;
                    while (sp < static_cast<int>(s.size()) && s[static_cast<std::size_t>(sp)] == L' ') ++sp;
                    const wchar_t last = s.back();
                    if (last == L'{' || last == L':') return std::min(8, sp + 4);
                    if (last == L'}') return std::max(0, sp - 4);
                    return std::clamp(sp, 0, 8);
                }
                return 4;
            };
            const auto trigger_editor_commit = [&](const std::wstring& status_suffix) {
                ++editor_.query_run_count;
                push_workspace_activity(workspaces::label(*ws, obj) + status_suffix + L" (line " + std::to_wstring(editor_.cursor_line + 1) + L")");
                if (scene_ == boss_key::LiveSceneKind::sql || scene_ == boss_key::LiveSceneKind::notebook || scene_ == boss_key::LiveSceneKind::jobs) {
                    start_live_op(scene_ == boss_key::LiveSceneKind::sql ? L"Executing SQL batch" : L"Running cell / job", ws->profile.accent, 65.0f);
                }
                trigger_visual_pulse(0, editor_.cursor_line, -1, ws->profile.accent,
                                     workspaces::label(*ws, obj) + status_suffix);
            };

            if (vk == VK_SPACE) {
                // Prevent Space from toggling global pause while actively editing code.
                return true;
            }
            if (vk == VK_UP) {
                dismiss_editor_completion();
                editor_.cursor_line = std::max(0, editor_.cursor_line - 1);
                if (editor_.cursor_line < editor_.scroll_line) editor_.scroll_line = editor_.cursor_line;
                return true;
            }
            if (vk == VK_DOWN) {
                dismiss_editor_completion();
                editor_.cursor_line = std::min(static_cast<int>(lines.size()) - 1, editor_.cursor_line + 1);
                if (editor_.cursor_line >= editor_.scroll_line + 16) editor_.scroll_line = editor_.cursor_line - 15;
                return true;
            }
            if (vk == VK_LEFT || vk == VK_HOME || vk == VK_DELETE) {
                // Keep focus inside the editor instead of switching workspace tabs.
                return true;
            }
            if (vk == VK_TAB || vk == VK_RIGHT || vk == VK_END ||
                (vk == VK_RETURN && !editor_completion().empty())) {
                const int cl = std::clamp(editor_.cursor_line, 0, static_cast<int>(lines.size()) - 1);
                if (raw_typing_mode_) {
                    if (vk == VK_TAB && lines[static_cast<std::size_t>(cl)].size() < 92)
                        lines[static_cast<std::size_t>(cl)] += L"    ";
                    return true;
                }
                if (editor_.typed_target.empty()) {
                    if (vk != VK_TAB) return true;
                    editor_.typed_target = next_editor_snippet(obj, infer_indent(cl));
                    editor_.typed_pos = 0;
                    if (!lines[static_cast<std::size_t>(cl)].empty()) {
                        lines.insert(lines.begin() + cl + 1, L"");
                        editor_.cursor_line = cl + 1;
                        trim_buffer();
                        if (editor_.cursor_line >= editor_.scroll_line + 16) editor_.scroll_line = editor_.cursor_line - 15;
                    }
                }
                const auto part = editor_completion();
                lines[static_cast<std::size_t>(editor_.cursor_line)].append(part);
                editor_.typed_pos += part.size();
                if (editor_.typed_pos == editor_.typed_target.size()) {
                    dismiss_editor_completion();
                    trigger_editor_commit(L" · completed");
                }
                return true;
            }
            if (vk == VK_BACK) {
                const int cl = std::clamp(editor_.cursor_line, 0, static_cast<int>(lines.size()) - 1);
                auto& cur_line = lines[static_cast<std::size_t>(cl)];
                if (!cur_line.empty()) {
                    cur_line.pop_back();
                    if (!raw_typing_mode_ && !editor_.typed_target.empty()) {
                        if (cur_line.empty()) {
                            editor_.typed_target.clear();
                            editor_.typed_pos = 0;
                        } else if (editor_.typed_target.starts_with(cur_line)) {
                            editor_.typed_pos = cur_line.size();
                        } else {
                            editor_.typed_target.clear();
                            editor_.typed_pos = 0;
                        }
                    }
                } else if (lines.size() > 1 && cl > 0) {
                    lines.erase(lines.begin() + cl);
                    editor_.cursor_line = cl - 1;
                    if (editor_.cursor_line < editor_.scroll_line) editor_.scroll_line = editor_.cursor_line;
                    editor_.typed_target.clear();
                    editor_.typed_pos = 0;
                }
                return true;
            }
            if (vk == VK_RETURN) {
                const int cl = std::clamp(editor_.cursor_line, 0, static_cast<int>(lines.size()) - 1);
                // Avoid stacking empty blank lines when Enter is pressed repeatedly in assisted mode.
                if (!raw_typing_mode_ && lines[static_cast<std::size_t>(cl)].empty()) {
                    trigger_editor_commit(L" · saved");
                    return true;
                }
                const std::wstring new_line = raw_typing_mode_
                    ? std::wstring(static_cast<std::size_t>(infer_indent(cl)), L' ')
                    : std::wstring{};
                lines.insert(lines.begin() + cl + 1, new_line);
                editor_.cursor_line = cl + 1;
                editor_.typed_target.clear();
                editor_.typed_pos = 0;
                trim_buffer();
                if (editor_.cursor_line >= editor_.scroll_line + 16) editor_.scroll_line = editor_.cursor_line - 15;
                trigger_editor_commit(L" · saved");
                return true;
            }
        }
        return false;
    }

    // Non-editor auxiliary formula / filter / URL bar: ONLY handles keys when explicitly clicked/focused.
    if (workspace_bar_focused_) {
        if (vk == VK_SPACE) return true;
        if (vk == VK_ESCAPE) {
            workspace_bar_focused_ = false;
            workspace_bar_input_.clear();
            active_filter_.clear();
            trigger_visual_pulse(0, -1, -1, kTextMuted, L"cleared");
            return true;
        }
        if (vk == VK_BACK) {
            if (!workspace_bar_input_.empty()) workspace_bar_input_.pop_back();
            if (scene_ != boss_key::LiveSceneKind::excel && scene_ != boss_key::LiveSceneKind::postman) {
                active_filter_ = workspace_bar_input_;
            }
            return true;
        }
        if (vk == VK_RETURN) {
            const std::wstring val = workspace_bar_input_;
            workspace_bar_focused_ = false;
            if (scene_ == boss_key::LiveSceneKind::excel && !val.empty()) {
                int num = _wtoi(val.c_str());
                if (num > 0) {
                    desk_.values[static_cast<std::size_t>(obj)] = std::clamp(num, 1, 99999);
                    push_workspace_activity(workspaces::label(*ws, obj) + L" = " + std::to_wstring(num) + L" (recalculated)");
                } else {
                    desk_.notes[static_cast<std::size_t>(obj)] = val;
                    push_workspace_activity(workspaces::label(*ws, obj) + L" note: " + val);
                }
                trigger_visual_pulse(0, obj, -1, kGreen, L"Recalculated " + workspaces::label(*ws, obj));
            } else if (scene_ == boss_key::LiveSceneKind::postman) {
                const std::wstring target_url = val.empty() ? L"/v2/metrics" : val;
                postman_last_url_ = target_url;
                ++postman_req_seq_;
                desk_.values[static_cast<std::size_t>(obj)] = std::max(4, workspace_value(obj) + next_rand_int(-4, 5));
                push_workspace_activity(L"GET " + target_url + L" -> 200 OK (" + std::to_wstring(workspace_value(obj)) + L" ms)");
                start_live_op(L"HTTP 200 OK · " + target_url, kGreen, 78.0f);
                trigger_visual_pulse(0, obj, -1, kGreen, L"200 OK (" + std::to_wstring(workspace_value(obj)) + L" ms)");
            } else {
                active_filter_ = val;
                push_workspace_activity(val.empty() ? L"Filter cleared" : (L"Filter applied: " + val));
                trigger_visual_pulse(0, obj, -1, ws->profile.accent,
                                     val.empty() ? L"Filter cleared" : (L"Filter: " + val));
            }
            workspace_bar_input_.clear();
            return true;
        }
    }
    return false;
}

bool LiveSceneSession::handle_gui_char(wchar_t ch) {
    using namespace live_detail;
    const auto* ws = workspaces::lookup(scene_);
    if (!ws) return false;
    const int obj = std::clamp(selected_row_[0], 0, 23);

    if (is_editor_workspace(scene_) && active_tab_ == 0) {
        auto& lines = editor_.custom_lines[static_cast<std::size_t>(obj)];
        if (lines.empty()) lines = build_editor_lines(obj);
        editor_.dirty = true;
        const int cl = std::clamp(editor_.cursor_line, 0, static_cast<int>(lines.size()) - 1);
        if (raw_typing_mode_) {
            if (lines[static_cast<std::size_t>(cl)].size() < 96) {
                lines[static_cast<std::size_t>(cl)].push_back(ch);
            }
            return true;
        }
        // Assisted realistic coding directly inside the active file!
        if (editor_.typed_target.empty() || editor_.typed_pos >= editor_.typed_target.size()) {
            using K = boss_key::LiveSceneKind;
            int indent = 0;
            if (scene_ != K::sql && scene_ != K::notebook && scene_ != K::wiki) {
                indent = 4;
                for (int i = cl; i >= 0; --i) {
                    const auto& s = lines[static_cast<std::size_t>(i)];
                    if (s.empty()) continue;
                    int sp = 0;
                    while (sp < static_cast<int>(s.size()) && s[static_cast<std::size_t>(sp)] == L' ') ++sp;
                    if (s.back() == L'{' || s.back() == L':') indent = std::min(8, sp + 4);
                    else if (s.back() == L'}') indent = std::max(0, sp - 4);
                    else indent = std::clamp(sp, 0, 8);
                    break;
                }
            }
            editor_.typed_target = next_editor_snippet(obj, indent);
            editor_.typed_pos = 0;
            // Reuse the current line if it is already empty (e.g. after Enter/Backspace)
            // instead of inserting duplicate blank lines.
            if (!lines[static_cast<std::size_t>(cl)].empty()) {
                lines.insert(lines.begin() + cl + 1, L"");
                editor_.cursor_line = cl + 1;
                constexpr std::size_t kMaxEditorLines = 96;
                while (lines.size() > kMaxEditorLines) {
                    if (editor_.cursor_line > static_cast<int>(lines.size()) / 2) {
                        lines.erase(lines.begin());
                        editor_.cursor_line = std::max(0, editor_.cursor_line - 1);
                        editor_.scroll_line = std::max(0, editor_.scroll_line - 1);
                    } else {
                        lines.pop_back();
                    }
                }
            }
            if (editor_.cursor_line >= editor_.scroll_line + 16) editor_.scroll_line = editor_.cursor_line - 15;
            // Skip leading indentation automatically on first keystroke so code appears immediately
            while (editor_.typed_pos < editor_.typed_target.size() && editor_.typed_target[editor_.typed_pos] == L' ') {
                lines[static_cast<std::size_t>(editor_.cursor_line)].push_back(editor_.typed_target[editor_.typed_pos++]);
            }
        }
        const int cur = std::clamp(editor_.cursor_line, 0, static_cast<int>(lines.size()) - 1);
        if (ch == L' ') {
            const auto part = editor_completion();
            lines[static_cast<std::size_t>(cur)].append(part);
            editor_.typed_pos += part.size();
        } else {
            const std::size_t burst = static_cast<std::size_t>(next_rand_int(1, 2));
            for (std::size_t i = 0; i < burst && editor_.typed_pos < editor_.typed_target.size(); ++i) {
                lines[static_cast<std::size_t>(cur)].push_back(editor_.typed_target[editor_.typed_pos++]);
            }
        }
        if (editor_.typed_pos >= editor_.typed_target.size()) {
            editor_.typed_target.clear();
            editor_.typed_pos = 0;
            ++editor_.query_run_count;
            trigger_visual_pulse(0, cur, -1, ws->profile.accent,
                                 workspaces::label(*ws, obj) + L" · line " + std::to_wstring(cur + 1));
        }
        return true;
    }

    // Inline formula / filter / URL bar ONLY accepts input when explicitly focused via click.
    // Otherwise typing always goes directly to the primary command input (console or main code editor).
    if (!workspace_bar_focused_) return false;
    if (workspace_bar_input_.size() < 72) {
        workspace_bar_input_.push_back(ch);
    }
    if (scene_ != boss_key::LiveSceneKind::excel && scene_ != boss_key::LiveSceneKind::postman) {
        active_filter_ = workspace_bar_input_;
    }
    return true;
}

void LiveSceneSession::on_key_down(WPARAM vk) {
    if (desk_.menu.x >= 0) {
        desk_.menu.x = -1;
        if (vk == VK_ESCAPE) return;
    }
    if (desk_.editing) {
        if (vk == VK_RETURN) desk_action(9);
        else if (vk == VK_ESCAPE) desk_.editing = false;
        else if (vk == VK_BACK && !desk_.draft.empty()) desk_.draft.pop_back();
        return;
    }
    if (vk == VK_F7) { change_layout((desk_.layout + 1) % 6); return; }
    if (vk == VK_F8) { desk_action(8); return; }
    if (vk == VK_OEM_3 && console_open_ && raw_typing_mode_ && (GetKeyState(VK_SHIFT)&0x8000)) return;
    if (vk == VK_OEM_3) { // ` / ~ docked terminal
        if (!console_open_ && is_editor_workspace(scene_)) dismiss_editor_completion();
        console_open_ = !console_open_;
        if (console_open_) workspace_bar_focused_ = false;
        return;
    }
    if (!console_open_ && (workspace_bar_focused_ || is_editor_workspace(scene_)) && handle_gui_key_down(vk)) {
        return;
    }
    if (!console_open_ && workspaces::lookup(scene_)) {
        if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_TAB) {
            active_tab_ = (active_tab_ + (vk == VK_LEFT ? 3 : 1)) % 4;
            trigger_visual_pulse(-1, -1, -1, live_detail::get_palette(palette_idx_).accent_primary);
            return;
        }
        if (vk == VK_UP || vk == VK_DOWN) {
            selected_row_[0] = std::clamp(selected_row_[0] + (vk == VK_UP ? -1 : 1), 0, 23);
            editor_.cursor_line = 2;
            editor_.scroll_line = 0;
            return;
        }
        if (vk == VK_RETURN) {
            console_open_ = true;
            execute_interactive_command(quick_console_command());
            return;
        }
    }
    if (vk == VK_TAB) {
        if (console_open_) {
            complete_console_input();
            return;
        }
        active_pane_ = (active_pane_ + 1) % 4;
        trigger_visual_pulse(active_pane_, -1, -1, live_detail::get_palette(palette_idx_).accent_primary);
        return;
    }
    if (vk == VK_LEFT || vk == VK_RIGHT) {
        if (!console_open_) {
            if (scene_ == boss_key::LiveSceneKind::wireshark_dpi) {
                const int br = std::clamp(active_pane_, 0, 3);
                tree_expanded_[static_cast<std::size_t>(br)] = (vk == VK_RIGHT);
                trigger_visual_pulse(1, br, -1, live_detail::kSky);
            } else if (active_pane_ == 0 && scene_node_count() > 0) {
                const int count = scene_node_count();
                selected_node_ = (selected_node_ + (vk == VK_LEFT ? count - 1 : 1)) % count;
                trigger_visual_pulse(0, -1, selected_node_, live_detail::get_palette(palette_idx_).accent_primary);
            } else {
                active_tab_ = (active_tab_ + (vk == VK_LEFT ? 10 : 1)) % 11;
                trigger_visual_pulse(-1, -1, -1, live_detail::get_palette(palette_idx_).accent_primary);
            }
        } else if (vk == VK_LEFT && cmd_cursor_from_end_ < cmd_input_.size()) {
            ++cmd_cursor_from_end_;
        } else if (vk == VK_RIGHT && cmd_cursor_from_end_ > 0) {
            --cmd_cursor_from_end_;
        }
        return;
    }
    if (console_open_ && (vk == VK_HOME || vk == VK_END || vk == VK_DELETE)) {
        if (vk == VK_HOME) cmd_cursor_from_end_ = cmd_input_.size();
        if (vk == VK_END) cmd_cursor_from_end_ = 0;
        if (vk == VK_DELETE && cmd_cursor_from_end_ > 0) {
            cmd_input_.erase(cmd_input_.size() - cmd_cursor_from_end_, 1);
            --cmd_cursor_from_end_;
            cmd_template_.clear();
            cmd_template_pos_ = 0;
        }
        return;
    }
    if (vk == VK_UP) {
        if (console_open_) {
            if (!cmd_history_.empty()) {
                if (cmd_history_pos_ < 0) cmd_history_pos_ = static_cast<int>(cmd_history_.size()) - 1;
                else cmd_history_pos_ = std::max(0, cmd_history_pos_ - 1);
                cmd_input_ = cmd_history_[static_cast<std::size_t>(cmd_history_pos_)];
                cmd_template_.clear();
                cmd_template_pos_ = 0;
                cmd_cursor_from_end_ = 0;
            }
            return;
        }
        if (active_pane_ == 0 && scene_node_count() > 0) {
            const int count = scene_node_count();
            const int step = scene_node_cols();
            selected_node_ = (selected_node_ - step + count) % count;
            trigger_visual_pulse(0, -1, selected_node_, live_detail::get_palette(palette_idx_).accent_primary);
            return;
        }
        int& r = selected_row_[static_cast<std::size_t>(active_pane_)];
        r = std::max(0, r - 1);
        int& sc = scroll_offset_[static_cast<std::size_t>(active_pane_)];
        if (r < sc) sc = r;
        trigger_visual_pulse(active_pane_, r, -1, live_detail::get_palette(palette_idx_).accent_primary);
        return;
    }
    if (vk == VK_DOWN) {
        if (console_open_) {
            if (cmd_history_pos_ < 0) return;
            if (cmd_history_pos_ >= 0 && cmd_history_pos_ + 1 < static_cast<int>(cmd_history_.size())) {
                ++cmd_history_pos_;
                cmd_input_ = cmd_history_[static_cast<std::size_t>(cmd_history_pos_)];
            } else {
                cmd_history_pos_ = -1;
                cmd_input_.clear();
            }
            cmd_template_.clear();
            cmd_template_pos_ = 0;
            cmd_cursor_from_end_ = 0;
            return;
        }
        if (active_pane_ == 0 && scene_node_count() > 0) {
            const int count = scene_node_count();
            const int step = scene_node_cols();
            selected_node_ = (selected_node_ + step) % count;
            trigger_visual_pulse(0, -1, selected_node_, live_detail::get_palette(palette_idx_).accent_primary);
            return;
        }
        int& r = selected_row_[static_cast<std::size_t>(active_pane_)];
        r = std::min(40, r + 1);
        trigger_visual_pulse(active_pane_, r, -1, live_detail::get_palette(palette_idx_).accent_primary);
        return;
    }
    if (vk == VK_SPACE && cmd_input_.empty() && !console_open_) {
        paused_ = !paused_;
        return;
    }
    if (vk == VK_RETURN) {
        if (!console_open_ && cmd_input_.empty()) {
            console_open_ = true;
            execute_interactive_command(quick_console_command());
            return;
        }
        if (!console_open_ && !cmd_input_.empty()) console_open_ = true;
        execute_interactive_command();
        return;
    }
    if (vk == VK_BACK) {
        if (cmd_input_.size() > cmd_cursor_from_end_) {
            cmd_input_.erase(cmd_input_.size() - cmd_cursor_from_end_ - 1, 1);
            if (cmd_cursor_from_end_ == 0 && cmd_template_pos_ > 0) {
                --cmd_template_pos_;
            } else {
                cmd_template_.clear();
                cmd_template_pos_ = 0;
            }
        }
        return;
    }
    if (vk == VK_ESCAPE) {
        if (console_open_) {
            console_open_ = false;
            return;
        }
        flame_zoom_depth_ = 0;
        flame_zoom_x0_ = 0.0f;
        flame_zoom_x1_ = 1.0f;
        active_filter_.clear();
        cmd_input_.clear();
        cmd_template_.clear();
        cmd_template_pos_ = 0;
        cmd_cursor_from_end_ = 0;
        return;
    }
    if (vk == VK_F2) {
        int cur = static_cast<int>(scene_);
        cur = (cur % boss_key::kLiveSceneCount) + 1;
        set_scene(static_cast<boss_key::LiveSceneKind>(cur), variant_ + 1);
        return;
    }
    if (vk == VK_F3) {
        int cur = static_cast<int>(scene_);
        cur = ((cur + boss_key::kLiveSceneCount - 2) % boss_key::kLiveSceneCount) + 1;
        set_scene(static_cast<boss_key::LiveSceneKind>(cur), variant_ + 1);
        return;
    }
    if (vk == VK_F4) {
        palette_idx_ = (palette_idx_ + 1) % live_detail::kPaletteCount;
        brushes_.clear();
        return;
    }
    if (vk == VK_F5) {
        env_idx_ = (env_idx_ + 1) % live_detail::kEnvProfileCount;
        reset_simulation_data();
        return;
    }
    if (vk == VK_F6) {
        raw_typing_mode_ = !raw_typing_mode_;
        cmd_template_.clear();
        cmd_template_pos_ = 0;
        return;
    }
}

void LiveSceneSession::on_char(wchar_t ch) {
    if (desk_.editing) {
        if (ch >= 32 && ch != 127 && desk_.draft.size() < 96) desk_.draft.push_back(ch);
        return;
    }
    if (ch == L'`' || (ch == L'~' && !(console_open_ && raw_typing_mode_))) return;
    if (ch < 32 || ch == 127) return;
    if (ch == L' ' && cmd_input_.empty() && !console_open_ && !workspace_bar_focused_ && !editor_.dirty) return;

    if (!console_open_ && (workspace_bar_focused_ || is_editor_workspace(scene_)) && handle_gui_char(ch)) {
        return;
    }

    // Open the terminal on first input.
    if (!console_open_) {
        console_open_ = true;
    }
    if (raw_typing_mode_ || (!cmd_input_.empty() && (cmd_template_.empty() || cmd_cursor_from_end_ != 0))) {
        cmd_template_.clear();
        cmd_template_pos_ = 0;
        if (cmd_input_.size() < 512) cmd_input_.insert(cmd_input_.size() - cmd_cursor_from_end_, 1, ch);
        return;
    }
    if (cmd_template_.empty() || cmd_input_.empty()) {
        cmd_template_ = next_context_command_template();
        cmd_template_pos_ = 0;
        cmd_input_.clear();
    }
    const auto burst = static_cast<std::size_t>(std::min(4, next_rand_int(1,4)));
    for (std::size_t i = 0; i < burst && cmd_template_pos_ < cmd_template_.size(); ++i) {
        cmd_input_.push_back(cmd_template_[cmd_template_pos_++]);
    }
    if (cmd_template_pos_ >= cmd_template_.size()) {
        execute_interactive_command();
    }
}

void LiveSceneSession::draw_top_chrome(const live_detail::LiveDrawCtx& ctx) {
    using namespace live_detail;
    const float h = 28.0f;
    const float clock_x = ctx.width - 235.0f;
    const auto& pal = *ctx.pal;
    const auto& e = env();
    ctx.fill_rect(0.0f, 0.0f, ctx.width, h, pal.bg_void);
    ctx.line(0.0f, h - 1.0f, ctx.width, h - 1.0f, pal.border_dim, 1.0f);

    // Authentic app-specific chrome bar (Windows Terminal tabs / Wireshark menu / Grafana nav / Proxmox header)
    if (scene_ == boss_key::LiveSceneKind::tmux_sre || scene_ == boss_key::LiveSceneKind::perf_flamegraph) {
        // Windows Terminal tab bar look (interactive tabs!)
        const wchar_t* tabs[3] = {
            e.fqdn,
            scene_ == boss_key::LiveSceneKind::tmux_sre ? L"k9s :: prod-core" : L"bpftrace / perf",
            L"journalctl -f"
        };
        float tx = 6.0f;
        for (int i = 0; i < 3; ++i) {
            const float tw = (i == 0) ? 225.0f : 148.0f;
            const bool active = (active_pane_ % 3 == i);
            const bool hov = ctx.hovered(tx, 4.0f, tw, 24.0f);
            ctx.fill_round(tx, 4.0f, tw, 24.0f, 4.0f, active ? pal.bg_panel : (hov ? pal.bg_header_active : pal.bg_header));
            if (active) ctx.draw_round(tx, 4.0f, tw, 24.0f, 4.0f, pal.border_active, 1.0f, 0.7f);
            ctx.text(tabs[i], ctx.mono_xs, tx + 10.0f, 4.0f, tw - 26.0f, 22.0f, (active || hov) ? kTextBright : kTextMuted);
            ctx.text(L"×", ctx.mono_xs, tx + tw - 18.0f, 4.0f, 14.0f, 22.0f, kTextDim, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
            ctx.add_hit(tx, 4.0f, tw, 24.0f, HitKind::select_chrome_tab, i, 0);
            tx += tw + 4.0f;
        }
        const bool plus_hov = ctx.hovered(tx + 2.0f, 4.0f, 20.0f, 22.0f);
        if (plus_hov) ctx.fill_round(tx + 2.0f, 5.0f, 20.0f, 20.0f, 3.0f, pal.bg_header_active);
        ctx.text(L"+", ctx.mono_bold, tx + 2.0f, 4.0f, 20.0f, 22.0f, plus_hov ? kTextBright : kTextMuted, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
        ctx.add_hit(tx + 2.0f, 4.0f, 20.0f, 22.0f, HitKind::toggle_console);
    } else if (scene_ == boss_key::LiveSceneKind::wireshark_dpi) {
        static constexpr const wchar_t* kMenus[] = {
            L"File", L"Edit", L"View", L"Go", L"Capture", L"Analyze", L"Statistics", L"Tools", L"Help"
        };
        float mx = 8.0f;
        for (int i = 0; i < static_cast<int>(std::size(kMenus)); ++i) {
            const float mw = static_cast<float>(std::wcslen(kMenus[i])) * 7.2f + 14.0f;
            if (mx + mw > clock_x - 20.0f) break;
            const bool hov = ctx.hovered(mx, 2.0f, mw, h - 4.0f);
            if (hov) ctx.fill_round(mx, 3.0f, mw, h - 6.0f, 2.5f, pal.bg_header_active);
            ctx.text(kMenus[i], ctx.ui_sm, mx, 0.0f, mw, h, hov ? kTextBright : kTextNormal, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
            const int act = (i == 4) ? 0 : ((i == 5) ? 1 : ((i == 6) ? 2 : 3));
            ctx.add_hit(mx, 2.0f, mw, h - 4.0f, HitKind::wireshark_menu, act, 0);
            mx += mw + 2.0f;
        }
        const float host_x = std::max(mx + 12.0f, clock_x - 380.0f);
        const float host_w = clock_x - host_x - 16.0f;
        if (host_w >= 110.0f && action_banner_.empty() && !live_op_.active) {
            ctx.text(L"eth0 (mlx5_core 25GbE) — " + std::wstring(e.fqdn), ctx.mono_xs,
                     host_x, 0.0f, host_w, h, kTextMuted, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
    } else {
        // Authentic web/NOC/enterprise console breadcrumb header
        std::wstring app_name;
        std::wstring crumb;
        switch (scene_) {
        case boss_key::LiveSceneKind::noc_grafana:
            app_name = L"Grafana"; crumb = L" / Dashboards / Production / " + std::wstring(e.cluster) + L" NOC"; break;
        case boss_key::LiveSceneKind::proxmox_ceph:
            app_name = L"Proxmox VE 8.3-1"; crumb = L"  ·  Datacenter (" + std::wstring(e.cluster) + L")  ·  root@pam"; break;
        case boss_key::LiveSceneKind::siem_soc:
            app_name = L"Wazuh SIEM 4.9"; crumb = L" / Security Events / Suricata Inline IPS (" + std::wstring(e.region) + L")"; break;
        case boss_key::LiveSceneKind::bgp_topology:
            app_name = L"NetBox / FRR"; crumb = L" / Routing / " + std::wstring(e.asn) + L" Core (" + std::wstring(e.region) + L")"; break;
        case boss_key::LiveSceneKind::postgres_kafka:
            app_name = L"DataOps DBM"; crumb = L" / PostgreSQL 16 (Patroni) + Kafka 3.8 / " + std::wstring(e.cluster); break;
        case boss_key::LiveSceneKind::argocd_gitops:
            app_name = L"Argo CD v2.13"; crumb = L" / Applications / " + std::wstring(e.cluster) + L" / prod-ledger-core"; break;
        case boss_key::LiveSceneKind::ceph_nvme_san:
            app_name = L"Ceph Dashboard"; crumb = L" / Cluster / CRUSH & NVMe-oF (" + std::wstring(e.cluster) + L")"; break;
        case boss_key::LiveSceneKind::dns_anycast:
            app_name = L"PowerDNS / GSLB"; crumb = L" / Anycast Edge (" + std::wstring(e.asn) + L") / " + std::wstring(e.domain); break;
        case boss_key::LiveSceneKind::terraform_ansible:
            app_name = L"Terraform Cloud / AWX"; crumb = L" / Workspaces / " + std::wstring(e.cluster) + L" / run-8f4a21c"; break;
        case boss_key::LiveSceneKind::otel_tracing:
            app_name = L"Grafana Tempo"; crumb = L" / Distributed Traces / eBPF Service Map (" + std::wstring(e.cluster) + L")"; break;
        case boss_key::LiveSceneKind::vault_pki_hsm:
            app_name = L"HashiCorp Vault 1.18"; crumb = L" / " + std::wstring(e.cluster) + L" / pki_int · HSM Luna"; break;
        case boss_key::LiveSceneKind::ebpf_xdp_ddos:
            app_name = L"XDP / Cilium Edge"; crumb = L" / " + std::wstring(e.fqdn) + L" / eth0 (25GbE mlx5_core)"; break;
        case boss_key::LiveSceneKind::bmc_ipmi_rack:
            app_name = L"DCIM / iDRAC9 BMC"; crumb = L" / " + std::wstring(e.region) + L" / Cage B-04 / Rack R14 (42U)"; break;
        default:
            app_name = L"Operations"; crumb = L" / " + std::wstring(e.cluster); break;
        }
        ctx.fill_rect(8.0f, 7.0f, 3.0f, 14.0f, pal.accent_primary);
        ctx.text(app_name, ctx.ui_bold, 16.0f, 0.0f, 150.0f, h, kTextBright);
        ctx.text(crumb, ctx.mono_xs, 162.0f, 0.0f, ctx.width - 440.0f, h, kTextMuted);
    }

    // Subtle right-side operational telemetry (live operation bar + banner + UTC clock)
    if (live_op_.active) {
        const float op_w = 240.0f;
        const float op_x = clock_x - op_w - 14.0f;
        ctx.fill_round(op_x, 4.0f, op_w, 20.0f, 3.0f, pal.bg_header);
        ctx.draw_round(op_x, 4.0f, op_w, 20.0f, 3.0f, live_op_.color, 1.0f, 0.65f);
        ctx.text(live_op_.label + L" " + std::to_wstring(static_cast<int>(live_op_.pct)) + L"%",
                 ctx.mono_xs, op_x + 6.0f, 4.0f, op_w - 12.0f, 14.0f, kTextBright);
        ctx.meter_bar(op_x + 6.0f, 19.0f, op_w - 12.0f, 3.0f, live_op_.pct / 100.0f, live_op_.color);
    } else if (!action_banner_.empty()) {
        const float a = std::clamp(action_banner_ttl_ / 0.6f, 0.25f, 1.0f);
        ctx.fill_round(ctx.width - 524.0f, 4.0f, 278.0f, 20.0f, 3.0f, kGreenSoft, 0.72f * a);
        ctx.draw_round(ctx.width - 524.0f, 4.0f, 278.0f, 20.0f, 3.0f, kGreen, 1.0f, 0.55f * a);
        ctx.text(action_banner_, ctx.mono_xs, ctx.width - 518.0f, 4.0f, 266.0f, 20.0f, kGreen, a, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    const bool clk_hov = ctx.hovered(clock_x, 0.0f, 142.0f, h);
    if (clk_hov) ctx.fill_round(clock_x + 4.0f, 4.0f, 136.0f, h - 8.0f, 3.0f, pal.bg_header_active);
    const std::wstring clk = current_date_iso() + L" " + current_clock_hms();
    ctx.text(clk, ctx.mono_xs, clock_x, 0.0f, 142.0f, h, clk_hov ? kTextBright : pal.accent_primary, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
    // Invisible hit regions on clock/date for quick pause or env switch if user clicks there
    ctx.add_hit(clock_x, 0.0f, 142.0f, h, HitKind::toggle_pause);
    ctx.draw_win_controls(ctx.width - 4.0f, 0.0f, h);
}

void LiveSceneSession::draw_bottom_status(const live_detail::LiveDrawCtx& ctx) {
    using namespace live_detail;
    const float h = 21.0f;
    const float y = ctx.height - h;
    const auto& pal = *ctx.pal;
    const auto& e = env();

    const bool is_tmux = (scene_ == boss_key::LiveSceneKind::tmux_sre || scene_ == boss_key::LiveSceneKind::perf_flamegraph);
    ctx.fill_rect(0.0f, y, ctx.width, h, is_tmux ? 0x102119u : pal.bg_void);
    ctx.line(0.0f, y, ctx.width, y, is_tmux ? kGreen : pal.border_dim, 1.0f, is_tmux ? 0.45f : 1.0f);

    if (console_open_) {
        const auto& profile = console_profile();
        ctx.text(std::wstring(profile.user)+L"@"+e.cluster+L"   /   "+profile.directory, ctx.mono_xs, 10.0f, y, ctx.width - 350.0f, h, profile.accent);
        ctx.add_hit(0.0f, y, ctx.width - 340.0f, h, HitKind::toggle_console);
    } else if (is_tmux && cmd_input_.empty()) {
        // Authentic interactive tmux bottom status line
        ctx.fill_rect(0.0f, y, 78.0f, h, kGreen, 0.85f);
        ctx.text(L"[0:prod]", ctx.mono_bold, 4.0f, y, 70.0f, h, 0x090C11u, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
        static constexpr const wchar_t* kTmuxWins[5] = {
            L"0:sre-cockpit", L"1:k9s-pods", L"2:journalctl", L"3:net-ss", L"4:ops-sh"
        };
        float wx = 84.0f;
        for (int i = 0; i < 5; ++i) {
            const float ww = 96.0f;
            const bool act = (i < 4 && active_pane_ == i) || (i == 4 && console_open_);
            const bool hov = ctx.hovered(wx, y, ww, h);
            if (act || hov) ctx.fill_rect(wx, y, ww, h, act ? kGreen : pal.bg_header_active, act ? 0.24f : 0.8f);
            ctx.text(std::wstring(kTmuxWins[i]) + (act ? L"*" : L""), ctx.mono_xs, wx + 4.0f, y, ww - 8.0f, h,
                     act ? kGreen : (hov ? kTextBright : kTextNormal));
            ctx.add_hit(wx, y, ww, h, HitKind::select_status_tab, i, 0);
            wx += ww + 4.0f;
        }
    } else {
        const bool hov = ctx.hovered(0.0f, y, ctx.width - 340.0f, h);
        if (hov) ctx.fill_rect(0.0f, y, 240.0f, h, pal.bg_header_active, 0.7f);
        ctx.text(L"\x0060  " + std::wstring(console_profile().title),
                 ctx.mono_xs, 10.0f, y, ctx.width - 350.0f, h, hov ? kTextBright : kTextMuted);
        ctx.add_hit(0.0f, y, ctx.width - 340.0f, h, HitKind::toggle_console);
    }

    wchar_t stat[128]{};
    const float avg_cpu = series_cpu_.empty() ? 42.0f : series_cpu_.back();
    const float avg_mem = series_mem_.empty() ? 68.0f : series_mem_.back();
    std::swprintf(stat, std::size(stat), L"\"%ls\"  CPU %.1f%%  MEM %.1f%%  LA %.2f  %ls",
                  e.region, avg_cpu, avg_mem, 1.65f + avg_cpu * 0.038f, paused_ ? L"[HOLD]" : L"TLS1.3");
    ctx.text(stat, ctx.mono_xs, ctx.width - 335.0f, y, 327.0f, h, kTextMuted, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void LiveSceneSession::draw_terminal(const live_detail::LiveDrawCtx& ctx, float ch) {
    using namespace live_detail;
    const auto& pal = *ctx.pal;
    const auto& profile = console_profile();
    const float cx = 0, cy = ctx.height - ch, cw = ctx.width;
    constexpr float header_h = 28.0f;
    constexpr float input_h = 25.0f;
    constexpr float row_h = 15.0f;

    ctx.add_hit(cx, cy, cw, ch, HitKind::none, 1);
    ctx.add_hit(cx, cy, cw - 184, header_h, HitKind::drag_console);
    ctx.fill_rect(cx, cy, cw, ch, pal.bg_void);
    ctx.fill_rect(cx, cy, cw, header_h, pal.bg_header);
    ctx.fill_rect(cx, cy, 3.0f, header_h, profile.accent);
    ctx.draw_rect(cx, cy, cw, ch, pal.border_active);
    ctx.line(cx, cy + header_h, cx + cw, cy + header_h, pal.border_dim);

    const float controls_x = cx + cw - 182.0f;
    ctx.text(profile.title, ctx.mono_bold, cx + 12.0f, cy, controls_x - cx - 18.0f, header_h, kTextBright);
    ctx.action_btn(controls_x, cy + 5.0f, 76.0f, 18.0f, profile.quick_label, profile.accent, HitKind::run_macro_cmd);
    ctx.action_btn(controls_x + 82.0f, cy + 5.0f, 66.0f, 18.0f, raw_typing_mode_ ? L"Raw F6" : L"Auto F6", kAmber,
                   HitKind::toggle_raw_input, 0, 0, !raw_typing_mode_);
    ctx.action_btn(controls_x + 154.0f, cy + 5.0f, 22.0f, 18.0f, L"×", kTextMuted, HitKind::toggle_console);

    ctx.push_clip(cx + 4.0f, cy + header_h + 1.0f, cw - 8.0f, ch - header_h - input_h - 2.0f);
    const int max_rows = std::max(1, static_cast<int>((ch - header_h - input_h - 8.0f) / row_h));
    console_visible_rows_ = max_rows;
    const int total = static_cast<int>(console_lines_.size());
    const int end_i = std::max(0, total - std::clamp(console_scroll_, 0, std::max(0, total - max_rows)));
    const int start_i = std::max(0, end_i - max_rows);
    float ly = cy + header_h + 4.0f;
    for (int i = start_i; i < end_i; ++i) {
        const auto& cl = console_lines_[static_cast<std::size_t>(i)];
        ctx.text(cl.text, ctx.mono_xs, cx + 12.0f, ly, cw - 24.0f, row_h, cl.color);
        ly += row_h;
    }
    ctx.pop_clip();

    // Prompt input line inside console
    const float py = cy + ch - input_h;
    ctx.fill_rect(cx + 1.0f, py, cw - 2.0f, input_h - 1.0f, pal.bg_panel);
    ctx.line(cx, py, cx + cw, py, pal.border_dim);
    const bool blink = (static_cast<int>(elapsed_ * 2.1f) % 2) == 0;
    const std::wstring prompt = console_prompt();
    std::wstring line = prompt + cmd_input_ + L" ";
    const auto cursor = prompt.size() + cmd_input_.size() - cmd_cursor_from_end_;
    const float input_w = cw - 72.0f;
    const auto chars_on_screen = static_cast<std::size_t>(std::max(1.0f, input_w / 7.0f));
    const auto first_char = cursor + 1 > chars_on_screen ? cursor + 1 - chars_on_screen : 0;
    if (blink) line[cursor] = L'█';
    ctx.text(std::wstring_view(line).substr(first_char), ctx.mono_sm, cx + 12.0f, py, input_w, input_h, kTextBright);
    if (first_char == 0) {
        ctx.text(prompt, ctx.mono_sm, cx + 12.0f, py, input_w, input_h, profile.accent);
    }
    ctx.action_btn(cx + cw - 54.0f, py + 4.0f, 46.0f, 17.0f, L"Run ↵", profile.accent, HitKind::run_cmd_btn);
}

float LiveSceneSession::terminal_height(float height) const noexcept {
    const float preferred = desk_.terminal_height > 0 ? desk_.terminal_height :
        std::min(241.f, 61.f + 15.f * std::floor((height * .21f - 61.f) / 15.f));
    const float limit = std::min(height * .36f, std::max(91.f, height - 560.f));
    return std::clamp(preferred, std::min(121.f, limit), limit);
}

bool LiveSceneSession::paint() {
    if (!ensure_d2d() || !target_) return false;

    zones_.clear();
    pane_rects_ = {};
    const float lw = static_cast<float>(phys_w_) / dpi_scale_;
    const float lh = static_cast<float>(phys_h_) / dpi_scale_;
    const auto& pal = live_detail::get_palette(palette_idx_);

    live_detail::LiveDrawCtx ctx;
    ctx.rt = target_.Get();
    ctx.dwrite = dwrite_.Get();
    ctx.mono_xs = mono_xs_.Get();
    ctx.mono_sm = mono_sm_.Get();
    ctx.mono_md = mono_md_.Get();
    ctx.mono_bold = mono_bold_.Get();
    ctx.ui_sm = ui_sm_.Get();
    ctx.ui_bold = ui_bold_.Get();
    ctx.pal = &pal;
    ctx.brushes = &brushes_;
    ctx.zones = &zones_;
    ctx.pane_rects = &pane_rects_;
    ctx.width = lw;
    ctx.height = lh;
    ctx.mouse_x = mouse_x_;
    ctx.mouse_y = mouse_y_;
    ctx.mouse_pressed = mouse_pressed_;

    target_->BeginDraw();
    target_->Clear(live_detail::rgba(pal.bg_void, 1.0f));

    const auto full = ctx;
    const float terminal = console_open_ ? terminal_height(lh) : 0.f;
    ctx.height -= terminal;
    const auto desk = ctx;
    if (desk_.layout == 1 || (console_open_ ? desk_.layout == 3 : desk_.layout == 4)) {
        if (lw >= 1230) ctx.width -= std::min(330.f, lw * .225f);
    } else if (desk_.layout == 2 && !console_open_ && lh >= 700) {
        ctx.height -= std::min(210.f, lh * .22f);
    }
    ctx.push_clip(0, 0, ctx.width, ctx.height);
    if (workspaces::lookup(scene_)) {
        render_workspace(ctx);
    } else {
        draw_top_chrome(ctx);
    }

    switch (scene_) {
    case boss_key::LiveSceneKind::tmux_sre:          render_tmux_sre(ctx); break;
    case boss_key::LiveSceneKind::wireshark_dpi:     render_wireshark_dpi(ctx); break;
    case boss_key::LiveSceneKind::noc_grafana:       render_noc_grafana(ctx); break;
    case boss_key::LiveSceneKind::proxmox_ceph:      render_proxmox_ceph(ctx); break;
    case boss_key::LiveSceneKind::siem_soc:          render_siem_soc(ctx); break;
    case boss_key::LiveSceneKind::bgp_topology:      render_bgp_topology(ctx); break;
    case boss_key::LiveSceneKind::postgres_kafka:    render_postgres_kafka(ctx); break;
    case boss_key::LiveSceneKind::perf_flamegraph:   render_perf_flamegraph(ctx); break;
    case boss_key::LiveSceneKind::argocd_gitops:     render_argocd_gitops(ctx); break;
    case boss_key::LiveSceneKind::ceph_nvme_san:     render_ceph_nvme_san(ctx); break;
    case boss_key::LiveSceneKind::dns_anycast:       render_dns_anycast(ctx); break;
    case boss_key::LiveSceneKind::terraform_ansible: render_terraform_ansible(ctx); break;
    case boss_key::LiveSceneKind::otel_tracing:      render_otel_tracing(ctx); break;
    case boss_key::LiveSceneKind::vault_pki_hsm:     render_vault_pki_hsm(ctx); break;
    case boss_key::LiveSceneKind::ebpf_xdp_ddos:     render_ebpf_xdp_ddos(ctx); break;
    case boss_key::LiveSceneKind::bmc_ipmi_rack:     render_bmc_ipmi_rack(ctx); break;
    default: break;
    }

    if (!workspaces::lookup(scene_)) draw_bottom_status(ctx);
    ctx.pop_clip();
    // Reuse the output panel for the terminal instead of stacking two logs.
    draw_desk(desk, full, terminal);

    if (FAILED(target_->EndDraw())) {
        brushes_.clear();
        target_.Reset();
        return false;
    }
    return true;
}

} // namespace bosskey::win

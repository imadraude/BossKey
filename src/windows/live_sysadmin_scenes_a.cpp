#include "bosskey/windows/live_sysadmin_scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cwctype>

namespace bosskey::win {

using namespace live_detail;

namespace {

[[nodiscard]] std::uint32_t load_color(float pct) noexcept {
    if (pct >= 85.0f) return kRed;
    if (pct >= 65.0f) return kAmber;
    if (pct >= 40.0f) return kSky;
    return kGreen;
}

} // namespace

// ==================== 1. MULTI-PANE TMUX SRE COCKPIT ====================
void LiveSceneSession::render_tmux_sre(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 3.0f;
    const float avail_w = ctx.width - pad * 3.0f;
    const float avail_h = bot - top - pad * 3.0f;
    const float left_w = std::floor(avail_w * 0.52f);
    const float right_w = avail_w - left_w;
    const float top_h = std::floor(avail_h * 0.54f);
    const float bot_h = avail_h - top_h;

    const float x0 = pad;
    const float x1 = pad * 2.0f + left_w;
    const float y0 = top + pad;
    const float y1 = y0 + top_h + pad;

    // --- Pane 0: btop (24-core CPU + RAM/Swap + Sortable Process Table) ---
    const wchar_t* sort_lbl = (sort_mode_ == 0) ? L"sort:cpu%" : ((sort_mode_ == 1) ? L"sort:mem%" : L"sort:pid");
    ctx.panel_box(x0, y0, left_w, top_h, L"btop :: " + std::wstring(e.fqdn) + L" (24c EPYC · 128GiB)", L"", active_pane_ == 0, 0, 78.0f);
    ctx.action_btn(x0 + left_w - 74.0f, y0 + 3.0f, 68.0f, 15.0f, sort_lbl, pal.accent_primary, HitKind::trigger_action, 6);
    {
        ctx.push_clip(x0 + 2.0f, y0 + 22.0f, left_w - 4.0f, top_h - 24.0f);
        const float px = x0 + 8.0f;
        const float pw = left_w - 16.0f;
        float cy = y0 + 26.0f;

        const int cols = 4;
        const int rows = 6;
        const float col_w = (pw - 18.0f) / static_cast<float>(cols);
        for (int i = 0; i < 24; ++i) {
            const int c = i / rows;
            const int r = i % rows;
            const float bx = px + static_cast<float>(c) * (col_w + 6.0f);
            const float by = cy + static_cast<float>(r) * 13.5f;
            const float v = cpu_cores_[static_cast<std::size_t>(i)];
            wchar_t lbl[12]{};
            std::swprintf(lbl, std::size(lbl), L"%02d", i);
            ctx.text(lbl, ctx.mono_xs, bx, by, 18.0f, 13.0f, kTextDim);
            ctx.meter_bar(bx + 19.0f, by + 3.0f, std::max(20.0f, col_w - 57.0f), 6.0f, v / 100.0f, load_color(v));
            wchar_t pv[14]{};
            std::swprintf(pv, std::size(pv), L"%4.1f%%", v);
            ctx.text(pv, ctx.mono_xs, bx + col_w - 36.0f, by, 36.0f, 13.0f, load_color(v), 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        cy += static_cast<float>(rows) * 13.5f + 5.0f;

        const float mem_pct = series_mem_.empty() ? 68.4f : series_mem_.back();
        wchar_t mem_txt[112]{};
        std::swprintf(mem_txt, std::size(mem_txt), L"Mem  %.1fG / 128G (%.1f%%)   Cache: 24.8G   Avail: %.1fG   Swap: 1.2G/16G",
                      128.0f * mem_pct / 100.0f, mem_pct, 128.0f * (1.0f - mem_pct / 100.0f));
        ctx.text(mem_txt, ctx.mono_xs, px, cy, pw, 14.0f, pal.accent_secondary);
        ctx.meter_bar(px, cy + 14.0f, pw, 5.0f, mem_pct / 100.0f, pal.accent_secondary);
        cy += 23.0f;

        // Column-aligned process table
        ctx.fill_rect(x0 + 2.0f, cy, left_w - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"PID", ctx.mono_xs, px, cy, 44.0f, 16.0f, pal.accent_primary);
        ctx.text(L"USER", ctx.mono_xs, px + 46.0f, cy, 62.0f, 16.0f, pal.accent_primary);
        ctx.text(L"RES", ctx.mono_xs, px + 110.0f, cy, 46.0f, 16.0f, pal.accent_primary);
        ctx.text(L"CPU%", ctx.mono_xs, px + 158.0f, cy, 44.0f, 16.0f, sort_mode_ == 0 ? kAmber : pal.accent_primary, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
        ctx.text(L"MEM%", ctx.mono_xs, px + 206.0f, cy, 40.0f, 16.0f, sort_mode_ == 1 ? kAmber : pal.accent_primary, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
        ctx.text(L"COMMAND", ctx.mono_xs, px + 254.0f, cy, pw - 254.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;

        std::vector<LiveProcEntry> procs = procs_;
        if (sort_mode_ == 1) {
            std::stable_sort(procs.begin(), procs.end(), [](const LiveProcEntry& a, const LiveProcEntry& b) { return a.mem > b.mem; });
        } else if (sort_mode_ == 2) {
            std::stable_sort(procs.begin(), procs.end(), [](const LiveProcEntry& a, const LiveProcEntry& b) { return a.pid < b.pid; });
        }

        const int scroll = std::clamp(scroll_offset_[0], 0, std::max(0, static_cast<int>(procs.size()) - 4));
        for (int idx = scroll; idx < static_cast<int>(procs.size()); ++idx) {
            if (cy + 16.0f > y0 + top_h - 3.0f) break;
            const auto& pr = procs[static_cast<std::size_t>(idx)];
            const bool sel = (selected_row_[0] == idx);
            const bool hov = ctx.hovered(x0 + 2.0f, cy, left_w - 4.0f, 16.0f);
            if (sel || hov) ctx.fill_rect(x0 + 2.0f, cy, left_w - 4.0f, 16.0f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((idx % 2) == 1) ctx.fill_rect(x0 + 2.0f, cy, left_w - 4.0f, 16.0f, pal.bg_row_alt);

            const float live_cpu = std::max(0.2f, pr.cpu + std::sin(elapsed_ * 2.1f + static_cast<float>(idx) * 1.6f) * 3.2f);
            wchar_t b_pid[12]{}, b_cpu[12]{}, b_mem[12]{};
            std::swprintf(b_pid, std::size(b_pid), L"%d", pr.pid);
            std::swprintf(b_cpu, std::size(b_cpu), L"%.1f", live_cpu);
            std::swprintf(b_mem, std::size(b_mem), L"%.1f", pr.mem);
            ctx.text(b_pid, ctx.mono_xs, px, cy, 44.0f, 16.0f, kCyan);
            ctx.text(pr.user, ctx.mono_xs, px + 46.0f, cy, 62.0f, 16.0f, kTextMuted);
            ctx.text(pr.res, ctx.mono_xs, px + 110.0f, cy, 46.0f, 16.0f, kTextNormal);
            ctx.text(b_cpu, ctx.mono_xs, px + 158.0f, cy, 44.0f, 16.0f, load_color(live_cpu), 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
            ctx.text(b_mem, ctx.mono_xs, px + 206.0f, cy, 40.0f, 16.0f, pr.mem > 15.0f ? kAmber : kTextNormal, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
            ctx.text(pr.cmd, ctx.mono_xs, px + 254.0f, cy, pw - 254.0f, 16.0f, sel ? kTextBright : kTextNormal);
            ctx.add_hit(x0 + 2.0f, cy, left_w - 4.0f, 16.0f, HitKind::select_row, 0, idx);
            cy += 16.0f;
        }
        ctx.pop_clip();
    }

    // --- Pane 1: k9s (Kubernetes Cluster Pods + Describe) ---
    ctx.panel_box(x1, y0, right_w, top_h, L"k9s :: pods(all) [" + std::wstring(e.cluster) + L"]", L"v1.31.2 · 3 AZ", active_pane_ == 1, 1);
    {
        ctx.push_clip(x1 + 2.0f, y0 + 22.0f, right_w - 4.0f, top_h - 24.0f);
        const float px = x1 + 8.0f;
        const float pw = right_w - 16.0f;
        float cy = y0 + 24.0f;
        // Responsive column offsets so IP never clips on 1280px screens
        const float w_ns = std::min(74.0f, pw * 0.125f);
        const float w_rdy = 28.0f;
        const float w_st = std::min(104.0f, pw * 0.175f);
        const float w_rst = 26.0f;
        const float w_res = std::min(84.0f, pw * 0.14f);
        const float w_ip = std::min(88.0f, pw * 0.145f);
        const float w_nm = std::max(100.0f, pw - (w_ns + w_rdy + w_st + w_rst + w_res + w_ip + 12.0f));
        const float c_ns = px;
        const float c_nm = c_ns + w_ns + 2.0f;
        const float c_rdy = c_nm + w_nm + 2.0f;
        const float c_st = c_rdy + w_rdy + 2.0f;
        const float c_rst = c_st + w_st + 2.0f;
        const float c_res = c_rst + w_rst + 2.0f;
        const float c_ip = c_res + w_res + 2.0f;

        ctx.fill_rect(x1 + 2.0f, cy, right_w - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"NAMESPACE", ctx.mono_xs, c_ns, cy, w_ns, 16.0f, pal.accent_primary);
        ctx.text(L"NAME", ctx.mono_xs, c_nm, cy, w_nm, 16.0f, pal.accent_primary);
        ctx.text(L"RDY", ctx.mono_xs, c_rdy, cy, w_rdy, 16.0f, pal.accent_primary);
        ctx.text(L"STATUS", ctx.mono_xs, c_st, cy, w_st, 16.0f, pal.accent_primary);
        ctx.text(L"RST", ctx.mono_xs, c_rst, cy, w_rst, 16.0f, pal.accent_primary);
        ctx.text(L"CPU/MEM", ctx.mono_xs, c_res, cy, w_res, 16.0f, pal.accent_primary);
        ctx.text(L"IP", ctx.mono_xs, c_ip, cy, w_ip, 16.0f, pal.accent_primary);
        cy += 17.0f;

        const float inspect_h = 50.0f;
        const float list_max_y = y0 + top_h - inspect_h - 3.0f;
        const int scroll = std::clamp(scroll_offset_[1], 0, std::max(0, static_cast<int>(pods_.size()) - 4));
        for (int idx = scroll; idx < static_cast<int>(pods_.size()); ++idx) {
            if (cy + 16.0f > list_max_y) break;
            const auto& pod = pods_[static_cast<std::size_t>(idx)];
            const bool sel = (selected_row_[1] == idx);
            const bool hov = ctx.hovered(x1 + 2.0f, cy, right_w - 4.0f, 16.0f);
            if (sel || hov) ctx.fill_rect(x1 + 2.0f, cy, right_w - 4.0f, 16.0f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((idx % 2) == 1) ctx.fill_rect(x1 + 2.0f, cy, right_w - 4.0f, 16.0f, pal.bg_row_alt);

            ctx.text(pod.ns, ctx.mono_xs, c_ns, cy, w_ns, 16.0f, kTextMuted);
            ctx.text(pod.name, ctx.mono_xs, c_nm, cy, w_nm, 16.0f, sel ? kTextBright : kTextNormal);
            ctx.text(pod.ready, ctx.mono_xs, c_rdy, cy, w_rdy, 16.0f, kTextNormal);
            ctx.text(pod.status, ctx.mono_xs, c_st, cy, w_st, 16.0f, pod.col);
            ctx.text(std::to_wstring(pod.restarts), ctx.mono_xs, c_rst, cy, w_rst, 16.0f, pod.restarts > 0 ? kAmber : kTextDim);
            ctx.text(pod.res, ctx.mono_xs, c_res, cy, w_res, 16.0f, kCyan);
            ctx.text(std::wstring(e.subnet) + pod.ip_s, ctx.mono_xs, c_ip, cy, w_ip, 16.0f, kTextMuted);
            ctx.add_hit(x1 + 2.0f, cy, right_w - 4.0f, 16.0f, HitKind::select_row, 1, idx);
            cy += 16.0f;
        }

        if (!pods_.empty()) {
            const int sel_idx = std::clamp(selected_row_[1], 0, static_cast<int>(pods_.size()) - 1);
            const auto& sp = pods_[static_cast<std::size_t>(sel_idx)];
            const float iy = y0 + top_h - inspect_h;
            ctx.fill_rect(x1 + 2.0f, iy, right_w - 4.0f, inspect_h - 2.0f, pal.bg_void);
            ctx.line(x1 + 2.0f, iy, x1 + right_w - 2.0f, iy, pal.border_dim);
            ctx.text(L"pod/" + sp.ns + L"/" + sp.name + L"  node=" + sp.node + L"  ip=" + e.subnet + sp.ip_s,
                     ctx.mono_bold, px, iy + 3.0f, pw, 15.0f, pal.accent_primary);
            ctx.text(L"image: registry." + std::wstring(e.domain) + L"/" + sp.ns + L":v4.18.2-sha8f9a  qos=Guaranteed",
                     ctx.mono_xs, px, iy + 18.0f, pw, 14.0f, kTextNormal);
            ctx.text(L"conditions: Initialized=True  Ready=" + std::wstring(sp.col == kGreen ? L"True" : L"False") +
                     L"  ContainersReady=" + sp.ready + L"  Seccomp=RuntimeDefault",
                     ctx.mono_xs, px, iy + 33.0f, pw, 14.0f, sp.col == kGreen ? kGreen : kAmber);
        }
        ctx.pop_clip();
    }

    // --- Pane 2: journalctl -f (supports live active_filter_) ---
    const std::wstring j_badge = active_filter_.empty() ? L"systemd-journald" : (L"grep: " + active_filter_);
    ctx.panel_box(x0, y1, left_w, bot_h, L"journalctl -f -o short-precise --no-pager", j_badge, active_pane_ == 2, 2);
    {
        ctx.push_clip(x0 + 2.0f, y1 + 22.0f, left_w - 4.0f, bot_h - 24.0f);
        const float px = x0 + 8.0f;
        const float pw = left_w - 16.0f;
        std::wstring fl = active_filter_;
        for (wchar_t& ch : fl) ch = static_cast<wchar_t>(std::towlower(ch));
        std::vector<int> matched;
        matched.reserve(logs_.size());
        for (int i = 0; i < static_cast<int>(logs_.size()); ++i) {
            if (fl.empty()) {
                matched.push_back(i);
            } else {
                const auto& l = logs_[static_cast<std::size_t>(i)];
                std::wstring hay = l.unit + L" " + l.level + L" " + l.message;
                for (wchar_t& ch : hay) ch = static_cast<wchar_t>(std::towlower(ch));
                if (hay.find(fl) != std::wstring::npos) matched.push_back(i);
            }
        }
        const int max_rows = std::max(1, static_cast<int>((bot_h - 28.0f) / 14.5f));
        const int total = static_cast<int>(matched.size());
        const int end_idx = std::max(0, total - std::clamp(scroll_offset_[2], 0, std::max(0, total - max_rows)));
        const int start_idx = std::max(0, end_idx - max_rows);
        float cy = y1 + 25.0f;
        for (int mi = start_idx; mi < end_idx; ++mi) {
            const auto& l = logs_[static_cast<std::size_t>(matched[static_cast<std::size_t>(mi)])];
            ctx.text(l.timestamp, ctx.mono_xs, px, cy, 82.0f, 14.5f, kTextDim);
            ctx.text(l.unit, ctx.mono_xs, px + 84.0f, cy, 110.0f, 14.5f, pal.accent_primary);
            ctx.text(l.level, ctx.mono_xs, px + 196.0f, cy, 38.0f, 14.5f, l.level_color);
            ctx.text(l.message, ctx.mono_xs, px + 236.0f, cy, pw - 236.0f, 14.5f,
                     l.level_color == kRed ? kRed : (l.level_color == kAmber ? kAmber : kTextNormal));
            cy += 14.5f;
        }
        ctx.pop_clip();
    }

    // --- Pane 3: iftop / ss -tupn ---
    ctx.panel_box(x1, y1, right_w, bot_h, L"iftop -i eth0 / ss -tupn (bond0 25GbE + wg0)", L"mtu 9000 · full", active_pane_ == 3, 3);
    {
        ctx.push_clip(x1 + 2.0f, y1 + 22.0f, right_w - 4.0f, bot_h - 24.0f);
        const float px = x1 + 8.0f;
        const float pw = right_w - 16.0f;
        const float chart_h = std::min(92.0f, (bot_h - 36.0f) * 0.44f);
        const float rx_gbps = series_net_rx_.empty() ? 4.2f : series_net_rx_.back();
        const float tx_gbps = series_net_tx_.empty() ? 3.1f : series_net_tx_.back();
        wchar_t net_hdr[128]{};
        std::swprintf(net_hdr, std::size(net_hdr), L"eth0  RX %.2f Gbps  TX %.2f Gbps   wg0 %.0f Mbps   rx_drop 0",
                      rx_gbps, tx_gbps, 340.0f + std::sin(elapsed_ * 1.1f) * 58.0f);
        ctx.text(net_hdr, ctx.mono_xs, px, y1 + 23.0f, pw, 14.0f, kTextBright);
        ctx.draw_series(px, y1 + 38.0f, pw, chart_h - 10.0f, series_net_rx_, 10.0f, kGreen, 1.4f, true, true, L"G");
        ctx.draw_series(px + 34.0f, y1 + 38.0f, pw - 34.0f, chart_h - 24.0f, series_net_tx_, 10.0f, pal.accent_primary, 1.2f, false, false);

        float cy = y1 + 34.0f + chart_h;
        ctx.fill_rect(x1 + 2.0f, cy, right_w - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"PROTO  STATE       LOCAL                      PEER                       RATE       PROC",
                 ctx.mono_xs, px, cy, pw, 16.0f, pal.accent_primary);
        cy += 17.0f;

        struct SockRow { const wchar_t* proto; const wchar_t* st; const wchar_t* loc; const wchar_t* peer; float base_mb; const wchar_t* proc; bool warn; };
        static constexpr SockRow kSockets[] = {
            {L"tcp", L"ESTAB",     L".12.4:443",        L"185.44.12.91:51842", 148.0f, L"envoy",     false},
            {L"tcp", L"ESTAB",     L".31.11:5432",      L".31.12:49104",        94.2f, L"postgres",  false},
            {L"tcp", L"ESTAB",     L".12.4:9092",       L".9.22:55210",         61.8f, L"kafka",     false},
            {L"tcp", L"ESTAB",     L"185.44.12.2:179",  L"185.44.12.1:42918",    0.4f, L"bird2",     false},
            {L"tcp", L"ESTAB",     L".12.4:2379",       L".12.5:38910",         12.4f, L"etcd",      false},
            {L"udp", L"UNCONN",    L".12.4:51820",      L"193.201.40.9:51820",  51.6f, L"wireguard", false},
            {L"tcp", L"ESTAB",     L".12.4:6800",       L".14.8:44192",        218.0f, L"ceph-osd",  false},
            {L"tcp", L"TIME-WAIT", L".12.4:443",        L"45.142.212.61:51924",  0.0f, L"kernel",    true},
        };
        const float rate_scale = std::clamp(rx_gbps / 4.4f, 0.45f, 2.2f);
        for (int i = 0; i < static_cast<int>(std::size(kSockets)); ++i) {
            if (cy + 15.0f > y1 + bot_h - 3.0f) break;
            const auto& sk = kSockets[static_cast<std::size_t>(i)];
            const bool sel = (selected_row_[3] == i);
            const bool hov = ctx.hovered(x1 + 2.0f, cy, right_w - 4.0f, 15.0f);
            if (sel || hov) ctx.fill_rect(x1 + 2.0f, cy, right_w - 4.0f, 15.0f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((i % 2) == 1) ctx.fill_rect(x1 + 2.0f, cy, right_w - 4.0f, 15.0f, pal.bg_row_alt);

            const std::wstring loc = (sk.loc[0] == L'.') ? (std::wstring(e.subnet) + sk.loc) : std::wstring(sk.loc);
            const std::wstring peer = (sk.peer[0] == L'.') ? (std::wstring(e.subnet) + sk.peer) : std::wstring(sk.peer);
            const float mb = (sk.base_mb <= 0.01f) ? 0.0f : std::max(0.1f, sk.base_mb * rate_scale + std::sin(elapsed_ * 1.9f + static_cast<float>(i) * 1.4f) * (sk.base_mb * 0.14f));
            wchar_t rate_s[20]{};
            if (mb <= 0.01f) std::swprintf(rate_s, std::size(rate_s), L"0B/s");
            else if (mb < 1.0f) std::swprintf(rate_s, std::size(rate_s), L"%.0fKB/s", mb * 1024.0f);
            else std::swprintf(rate_s, std::size(rate_s), L"%.1fMB/s", mb);

            wchar_t row_s[180]{};
            std::swprintf(row_s, std::size(row_s), L"%-6ls %-11ls %-26ls %-26ls %-10ls %ls",
                          sk.proto, sk.st, loc.c_str(), peer.c_str(), rate_s, sk.proc);
            ctx.text(row_s, ctx.mono_xs, px, cy, pw, 15.0f, sk.warn ? kAmber : (sel ? kTextBright : kTextNormal));
            ctx.add_hit(x1 + 2.0f, cy, right_w - 4.0f, 15.0f, HitKind::select_row, 3, i);
            cy += 15.0f;
        }
        ctx.pop_clip();
    }
}

// ==================== 2. WIRESHARK / DEEP PACKET INSPECTION ====================
void LiveSceneSession::render_wireshark_dpi(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 3.0f;
    const float w = ctx.width - pad * 2.0f;

    const float bar_y = top + 2.0f;
    const float bar_h = 24.0f;
    ctx.fill_rect(pad, bar_y, w, bar_h, pal.bg_header);
    ctx.draw_rect(pad, bar_y, w, bar_h, pal.border_dim);
    const float count_w = std::min(245.0f, w * 0.4f);
    const float field_x = pad + 6.0f;
    const float field_y = bar_y + 3.0f;
    const float field_w = w - count_w - 18.0f;
    const bool filtered = !active_filter_.empty();
    const bool hovered = ctx.hovered(field_x, field_y, field_w, 18.0f);
    ctx.fill_rect(field_x, field_y, field_w, 18.0f, filtered ? kBlueSoft : pal.bg_panel);
    ctx.draw_rect(field_x, field_y, field_w, 18.0f, filtered || hovered ? pal.accent_primary : pal.border_dim);
    ctx.text(filtered ? std::wstring_view(active_filter_) : L"Filter packets by text", ctx.mono_xs,
             field_x + 6.0f, field_y, field_w - 12.0f, 18.0f, filtered ? kTextBright : kTextMuted);
    ctx.add_hit(field_x, field_y, field_w, 18.0f, HitKind::edit_packet_filter);

    std::vector<int> matched_pkts;
    matched_pkts.reserve(packets_.size());
    std::wstring f_low = active_filter_;
    for (wchar_t& ch : f_low) ch = static_cast<wchar_t>(std::towlower(ch));
    for (int i = 0; i < static_cast<int>(packets_.size()); ++i) {
        if (f_low.empty()) {
            matched_pkts.push_back(i);
        } else {
            const auto& p = packets_[static_cast<std::size_t>(i)];
            std::wstring hay = p.src + L" " + p.dst + L" " + p.proto + L" " + p.info;
            for (wchar_t& ch : hay) ch = static_cast<wchar_t>(std::towlower(ch));
            if (hay.find(f_low) != std::wstring::npos) matched_pkts.push_back(i);
        }
    }

    wchar_t pkt_cnt[72]{};
    std::swprintf(pkt_cnt, std::size(pkt_cnt), L"Displayed: %zu / %zu", matched_pkts.size(), packets_.size());
    ctx.text(pkt_cnt, ctx.mono_xs, pad + w - count_w, bar_y, count_w - 8.0f, bar_h,
             kTextMuted, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);

    const float body_y = bar_y + bar_h + pad;
    const float body_h = bot - body_y - pad;
    const float p0_h = std::floor(body_h * 0.49f);
    const float p1_h = std::floor(body_h * 0.25f);
    const float p2_h = body_h - p0_h - p1_h - pad * 2.0f;

    // --- Pane 0: Column-aligned Packet List ---
    ctx.fill_rect(pad, body_y, w, p0_h, pal.bg_panel);
    ctx.draw_rect(pad, body_y, w, p0_h, pal.border_dim);
    {
        ctx.push_clip(pad + 1.0f, body_y + 1.0f, w - 2.0f, p0_h - 2.0f);
        float cy = body_y + 1.0f;
        ctx.fill_rect(pad + 1.0f, cy, w - 2.0f, 18.0f, pal.bg_header);
        ctx.line(pad, cy + 18.0f, pad + w, cy + 18.0f, pal.border_dim);
        const float c_no = pad + 6.0f;
        const float c_tm = pad + 66.0f;
        const float c_sr = pad + 150.0f;
        const float c_ds = pad + 290.0f;
        const float c_pr = pad + 430.0f;
        const float c_ln = pad + 506.0f;
        const float c_in = pad + 558.0f;
        ctx.text(L"No.", ctx.mono_bold, c_no, cy, 56.0f, 18.0f, kTextNormal); ctx.col_sep(c_tm - 4.0f, cy, p0_h);
        ctx.text(L"Time", ctx.mono_bold, c_tm, cy, 78.0f, 18.0f, kTextNormal); ctx.col_sep(c_sr - 4.0f, cy, p0_h);
        ctx.text(L"Source", ctx.mono_bold, c_sr, cy, 134.0f, 18.0f, kTextNormal); ctx.col_sep(c_ds - 4.0f, cy, p0_h);
        ctx.text(L"Destination", ctx.mono_bold, c_ds, cy, 134.0f, 18.0f, kTextNormal); ctx.col_sep(c_pr - 4.0f, cy, p0_h);
        ctx.text(L"Protocol", ctx.mono_bold, c_pr, cy, 70.0f, 18.0f, kTextNormal); ctx.col_sep(c_ln - 4.0f, cy, p0_h);
        ctx.text(L"Length", ctx.mono_bold, c_ln, cy, 46.0f, 18.0f, kTextNormal); ctx.col_sep(c_in - 4.0f, cy, p0_h);
        ctx.text(L"Info", ctx.mono_bold, c_in, cy, w - (c_in - pad) - 6.0f, 18.0f, kTextNormal);
        cy += 19.0f;

        const int max_rows = std::max(1, static_cast<int>((p0_h - 22.0f) / 15.5f));
        const int total = static_cast<int>(matched_pkts.size());
        const int end_i = std::max(0, total - std::clamp(scroll_offset_[0], 0, std::max(0, total - max_rows)));
        const int start_i = std::max(0, end_i - max_rows);
        if (selected_row_[0] < start_i || selected_row_[0] >= end_i) selected_row_[0] = std::max(0, end_i - 1);

        for (int mi = start_i; mi < end_i; ++mi) {
            const int pkt_idx = matched_pkts[static_cast<std::size_t>(mi)];
            const auto& p = packets_[static_cast<std::size_t>(pkt_idx)];
            const bool sel = (selected_row_[0] == mi);
            const bool hov = ctx.hovered(pad + 1.0f, cy, w - 2.0f, 15.5f);
            ctx.fill_rect(pad + 1.0f, cy, w - 2.0f, 15.5f, sel ? pal.bg_row_sel : (hov ? pal.bg_header : p.row_tint));

            wchar_t b_no[16]{}, b_tm[20]{}, b_ln[12]{};
            std::swprintf(b_no, std::size(b_no), L"%u", p.number);
            std::swprintf(b_tm, std::size(b_tm), L"%.6f", p.rel_time);
            std::swprintf(b_ln, std::size(b_ln), L"%u", p.length);
            const std::uint32_t tc = sel ? kTextBright : kTextNormal;
            ctx.text(b_no, ctx.mono_xs, c_no, cy, 56.0f, 15.5f, kTextDim);
            ctx.text(b_tm, ctx.mono_xs, c_tm, cy, 78.0f, 15.5f, kTextMuted);
            ctx.text(p.src, ctx.mono_xs, c_sr, cy, 134.0f, 15.5f, tc);
            ctx.text(p.dst, ctx.mono_xs, c_ds, cy, 134.0f, 15.5f, tc);
            ctx.text(p.proto, ctx.mono_bold, c_pr, cy, 70.0f, 15.5f, sel ? kTextBright : p.proto_color);
            ctx.text(b_ln, ctx.mono_xs, c_ln, cy, 46.0f, 15.5f, kTextMuted);
            ctx.text(p.info, ctx.mono_xs, c_in, cy, w - (c_in - pad) - 6.0f, 15.5f, sel ? kTextBright : p.proto_color);
            ctx.add_hit(pad + 1.0f, cy, w - 2.0f, 15.5f, HitKind::select_row, 0, mi);
            cy += 15.5f;
        }
        ctx.pop_clip();
    }

    const float p1_y = body_y + p0_h + pad;
    const float p2_y = p1_y + p1_h + pad;
    ctx.fill_rect(pad, p1_y, w, p1_h, pal.bg_panel);
    ctx.draw_rect(pad, p1_y, w, p1_h, pal.border_dim);
    ctx.fill_rect(pad, p2_y, w, p2_h, pal.bg_panel);
    ctx.draw_rect(pad, p2_y, w, p2_h, pal.border_dim);
    if (matched_pkts.empty()) {
        ctx.text(L"No packets match the display filter", ctx.mono_sm,
                 pad + 8.0f, p1_y + 4.0f, w - 16.0f, 20.0f, kTextMuted);
        return;
    }
    const auto& sp = packets_[static_cast<std::size_t>(matched_pkts[static_cast<std::size_t>(selected_row_[0])])];

    // --- Pane 1: Protocol Dissection Tree (protocol-accurate per packet) ---
    {
        ctx.push_clip(pad + 2.0f, p1_y + 2.0f, w - 4.0f, p1_h - 4.0f);
        float cy = p1_y + 4.0f;
        const std::wstring l3_chain = (sp.ip_ver == 6) ? L"ipv6" : L"ip";
        const std::wstring l4_name = (sp.l4_proto == 17) ? L"UDP (17)"
                                   : ((sp.l4_proto == 89) ? L"OSPF (89)"
                                   : ((sp.l4_proto == 58) ? L"ICMPv6 (58)" : L"TCP (6)"));
        const std::wstring l4_chain = (sp.l4_proto == 17) ? L"udp"
                                    : ((sp.l4_proto == 89) ? L"ospf"
                                    : ((sp.l4_proto == 58) ? L"icmpv6" : L"tcp"));
        const std::wstring arrival = sp.arrival_time.empty() ? L"00:00:00.000" : sp.arrival_time;

        std::wstring l3_head, l3_c1, l3_c2;
        if (sp.ip_ver == 6) {
            l3_head = L"Internet Protocol Version 6, Src: " + sp.src + L", Dst: " + sp.dst;
            l3_c1 = L"    Traffic Class: 0x00 (DSCP CS0) · Flow Label: 0x00000 · Hop Limit: 255";
            l3_c2 = L"    Next Header: " + l4_name + L" · Payload Length: " + std::to_wstring(sp.length > 54 ? sp.length - 54 : 32);
        } else {
            const int ttl = (sp.l4_proto == 89) ? 1 : 64;
            l3_head = L"Internet Protocol Version 4, Src: " + sp.src + L", Dst: " + sp.dst + L", TTL: " + std::to_wstring(ttl);
            l3_c1 = L"    Flags: 0x40 (Don't Fragment) · Identification: 0x" + std::to_wstring(sp.number % 65535) + L" · Header Checksum: [verified]";
            l3_c2 = L"    Protocol: " + l4_name + L" · Total Length: " + std::to_wstring(sp.length > 14 ? sp.length - 14 : sp.length);
        }

        std::wstring l4_head, l4_c1, l4_c2;
        if (sp.l4_proto == 17) {
            l4_head = L"User Datagram Protocol, Src Port: " + std::to_wstring(sp.src_port) + L", Dst Port: " + std::to_wstring(sp.dst_port) + L" [" + sp.proto + L"]";
            l4_c1 = (sp.proto == L"DNS")
                ? L"    DNS Flags: 0x0120 Standard query · RD=1 AD=1 · Questions: 1 · Additional RRs: 1 (OPT EDNS0)"
                : L"    QUIC Short Header (1-RTT) · Key Phase: 0 · Spin Bit: 1 · Payload Len: " + std::to_wstring(sp.length > 42 ? sp.length - 42 : 48);
            l4_c2 = L"    [UDP Length: " + std::to_wstring(sp.length > 34 ? sp.length - 34 : 32) + L" · Checksum: 0x9c4e [unverified] · " + sp.info + L"]";
        } else if (sp.l4_proto == 89) {
            l4_head = L"Open Shortest Path First (OSPFv2) :: " + sp.info;
            l4_c1 = L"    OSPF Header: Version 2 · Message Type: Hello Packet (1) · Area ID: 0.0.0.0 (Backbone)";
            l4_c2 = L"    Hello Interval: 10 sec · Router Dead Interval: 40 sec · Auth Type: Cryptographic SHA-256";
        } else if (sp.l4_proto == 58) {
            l4_head = L"Internet Control Message Protocol v6 :: " + sp.info;
            l4_c1 = L"    Type: Neighbor Solicitation (135) · Code: 0 · Checksum: 0x4b18 [correct]";
            l4_c2 = L"    ICMPv6 Option (Source link-layer address : 00:1b:21:bb:84:1a)";
        } else {
            l4_head = L"Transmission Control Protocol, Src Port: " + std::to_wstring(sp.src_port) + L", Dst Port: " + std::to_wstring(sp.dst_port) + L" [" + sp.proto + L"]";
            l4_c1 = L"    Window: 65535 (scaled x128) · SACK_PERM=1 · MSS=1460 · " + sp.info;
            l4_c2 = (sp.proto == L"TLSv1.3")
                ? L"    [TLSv1.3 Record Layer: Application Data · Cipher: TLS_AES_256_GCM_SHA384 · iRTT=0.384ms]"
                : ((sp.proto == L"BGP") ? L"    [BGP-4: HoldTime=90s · RPKI ROA=Valid · Origin=IGP]"
                : L"    [SEQ/ACK analysis: Bytes in flight=2840 · iRTT=0.384ms · TCP Checksum OK]");
        }

        struct Branch { int idx; std::wstring head; std::wstring c1; std::wstring c2; };
        const std::array<Branch, 4> branches{{
            {0, L"Frame " + std::to_wstring(sp.number) + L": " + std::to_wstring(sp.length) +
                L" bytes on wire (" + std::to_wstring(sp.length * 8) + L" bits), interface eth0",
             L"    Encapsulation type: Ethernet (1) · Arrival Time: " + current_date_iso() + L" " + arrival,
             L"    [Protocols in frame: eth:ethertype:" + l3_chain + L":" + l4_chain + L":" + sp.proto + L"]"},
            {1, L"Ethernet II, Src: Mellanox_9e:42:10 (3c:fd:fe:9e:42:10), Dst: Intel_bb:84:1a (00:1b:21:bb:84:1a)",
             std::wstring(sp.ip_ver == 6 ? L"    Type: IPv6 (0x86DD)" : L"    Type: IPv4 (0x0800)") + L" · 802.1Q Virtual LAN, PRI: 5, ID: 240",
             L"    Frame Check Sequence: 0x84a912ef [verified]"},
            {2, l3_head, l3_c1, l3_c2},
            {3, l4_head, l4_c1, l4_c2},
        }};
        for (const auto& br : branches) {
            if (cy + 15.0f > p1_y + p1_h - 3.0f) break;
            const bool exp = tree_expanded_[static_cast<std::size_t>(br.idx)];
            if (ctx.hovered(pad + 3.0f, cy, w - 6.0f, 15.0f)) ctx.fill_rect(pad + 3.0f, cy, w - 6.0f, 15.0f, pal.bg_header);
            ctx.text((exp ? L"▾ " : L"▸ ") + br.head, ctx.mono_bold, pad + 8.0f, cy, w - 16.0f, 15.0f, kTextBright);
            ctx.add_hit(pad + 3.0f, cy, w - 6.0f, 15.0f, HitKind::toggle_tree, br.idx, 0);
            cy += 15.0f;
            if (exp) {
                if (cy + 14.0f <= p1_y + p1_h - 3.0f) { ctx.text(br.c1, ctx.mono_xs, pad + 16.0f, cy, w - 24.0f, 14.0f, pal.accent_primary); cy += 14.0f; }
                if (cy + 14.0f <= p1_y + p1_h - 3.0f) { ctx.text(br.c2, ctx.mono_xs, pad + 16.0f, cy, w - 24.0f, 14.0f, kTextMuted); cy += 14.0f; }
            }
        }
        ctx.pop_clip();
    }

    // --- Pane 2: Hex + ASCII Byte Dump ---
    {
        ctx.push_clip(pad + 2.0f, p2_y + 2.0f, w - 4.0f, p2_h - 4.0f);
        float cy = p2_y + 6.0f;
        for (int row = 0; row < 4; ++row) {
            if (cy + 16.0f > p2_y + p2_h - 3.0f) break;
            wchar_t hex_line[160]{}, ascii[20]{};
            int pos = std::swprintf(hex_line, std::size(hex_line), L"%04x   ", row * 16);
            for (int col = 0; col < 16; ++col) {
                const std::uint8_t b = sp.bytes[static_cast<std::size_t>(row * 16 + col)];
                pos += std::swprintf(hex_line + pos, std::size(hex_line) - static_cast<std::size_t>(pos),
                                     col == 7 ? L"%02x  " : L"%02x ", b);
                ascii[col] = (b >= 32 && b < 127) ? static_cast<wchar_t>(b) : L'.';
            }
            ascii[16] = L'\0';
            if (row == 0) ctx.fill_rect(pad + 54.0f, cy, 290.0f, 15.0f, pal.bg_row_sel, 0.75f);
            else if (row == 1) ctx.fill_rect(pad + 54.0f, cy, 178.0f, 15.0f, kGreenSoft, 0.75f);
            ctx.text(hex_line, ctx.mono_sm, pad + 10.0f, cy, 432.0f, 16.0f, row < 2 ? pal.accent_primary : kTextNormal);
            ctx.text(ascii, ctx.mono_sm, pad + 452.0f, cy, 180.0f, 16.0f, kAmber);
            cy += 16.5f;
        }
        ctx.pop_clip();
    }
}

// ==================== 3. NOC / GRAFANA + PROMETHEUS WALL ====================
void LiveSceneSession::render_noc_grafana(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 5.0f;
    const float w = ctx.width - pad * 2.0f;

    // Grafana variables & timepicker bar
    const float kpi_y = top + 2.0f;
    const float kpi_h = 25.0f;
    ctx.fill_rect(pad, kpi_y, w, kpi_h, pal.bg_header);
    ctx.draw_rect(pad, kpi_y, w, kpi_h, pal.border_dim);

    ctx.text(L"cluster=" + std::wstring(e.cluster) + L"   region=" + e.region + L"   ds=Prometheus-Thanos",
             ctx.mono_xs, pad + 10.0f, kpi_y, 380.0f, kpi_h, kTextNormal);

    static constexpr const wchar_t* kTfs[] = {L"Last 15m", L"Last 1h", L"Last 6h", L"Last 24h"};
    float tx = pad + w - 260.0f;
    for (int i = 0; i < 4; ++i) {
        const bool sel = (timeframe_idx_ == i);
        ctx.action_btn(tx, kpi_y + 4.0f, 60.0f, 17.0f, kTfs[i], pal.accent_primary, HitKind::select_timeframe, i, 0, sel);
        tx += 63.0f;
    }

    const float grid_y = kpi_y + kpi_h + pad;
    const float avail_h = bot - grid_y - pad;
    const float charts_h = std::floor(avail_h * 0.61f);
    const float lower_h = avail_h - charts_h - pad;

    const float cw = (w - pad * 2.0f) / 3.0f;
    const float ch = (charts_h - pad) * 0.5f;

    struct ChartSpec {
        const wchar_t* title;
        const std::vector<float>* s1;
        const std::vector<float>* s2;
        float max_v;
        std::uint32_t c1;
        std::uint32_t c2;
        const wchar_t* unit;
    };
    const ChartSpec specs[6] = {
        {L"Cluster CPU Saturation",         &series_cpu_,     nullptr,          100.0f, pal.accent_primary, 0,      L"%"},
        {L"Edge Ingress / Egress (Gbps)",   &series_net_rx_,  &series_net_tx_,  10.0f,  kGreen,             kCyan,  L"G"},
        {L"Envoy Request Latency P99 / P50",&series_lat_p99_, &series_lat_p50_, 70.0f,  kAmber,             kGreen, L"ms"},
        {L"NVMe Storage IOPS (kIOPS)",      &series_iops_,    nullptr,          100.0f, kPurple,            0,      L"k"},
        {L"Memory & Page Cache Usage",      &series_mem_,     nullptr,          100.0f, kCyan,              0,      L"%"},
        {L"HTTP 5xx Error Budget Burn",     &series_err_,     nullptr,          1.0f,   kRed,               0,      L"%"},
    };

    const int span_m = kGrafanaSpanMinutes[static_cast<std::size_t>(timeframe_idx_)];
    for (int i = 0; i < 6; ++i) {
        const int col = i % 3;
        const int row = i / 3;
        const float cx = pad + static_cast<float>(col) * (cw + pad);
        const float cy = grid_y + static_cast<float>(row) * (ch + pad);
        const auto primary = grafana_series_window(*specs[i].s1, span_m);
        const float cur = primary.back();
        const float max_s = *std::max_element(primary.begin(), primary.end());
        wchar_t badge[48]{};
        std::swprintf(badge, std::size(badge), L"cur %.1f%ls  max %.1f%ls", cur, specs[i].unit, max_s, specs[i].unit);
        ctx.panel_box(cx, cy, cw, ch, specs[i].title, badge, false, -1);
        ctx.draw_series(cx + 6.0f, cy + 26.0f, cw - 14.0f, ch - 32.0f, primary,
                        specs[i].max_v, specs[i].c1, 1.5f, true, true, specs[i].unit, span_m);
        if (specs[i].s2) {
            const auto secondary = grafana_series_window(*specs[i].s2, span_m);
            ctx.draw_series(cx + 40.0f, cy + 26.0f, cw - 48.0f, ch - 46.0f, secondary,
                            specs[i].max_v, specs[i].c2, 1.2f, false, false);
        }
    }

    // Lower Left: 36-Node Bare-Metal Matrix
    const float ly = grid_y + charts_h + pad;
    const float lw = std::floor(w * 0.54f);
    const float rw = w - lw - pad;

    ctx.panel_box(pad, ly, lw, lower_h, L"Node Exporter Fleet Matrix (36 bare-metal hosts)", L"36/36 UP", active_pane_ == 0, 0);
    {
        const int cols = 9;
        const int rows = 4;
        const float gx = pad + 8.0f;
        const float gy = ly + 26.0f;
        const float gw = lw - 16.0f;
        const float gh = lower_h - 32.0f;
        const float tw = (gw - static_cast<float>(cols - 1) * 4.0f) / static_cast<float>(cols);
        const float th = (gh - static_cast<float>(rows - 1) * 4.0f) / static_cast<float>(rows);

        for (int n = 0; n < 36; ++n) {
            const int c = n % cols;
            const int r = n / cols;
            const float nx = gx + static_cast<float>(c) * (tw + 4.0f);
            const float ny = gy + static_cast<float>(r) * (th + 4.0f);
            const float load = node_loads_[static_cast<std::size_t>(n)];
            const std::uint32_t col = load_color(load);
            const bool sel = (selected_node_ % 36 == n);
            const bool hov = ctx.hovered(nx, ny, tw, th);
            const float ps = pulse_strength(0, -1, n);
            ctx.fill_rect(nx, ny, tw, th, ps > 0.05f ? pulse_.color : col,
                          sel ? 0.36f : (hov ? 0.25f : (0.14f + ps * 0.28f)));
            ctx.draw_rect(nx, ny, tw, th, sel ? kTextBright : (hov ? pal.accent_primary : col),
                          (sel || ps > 0.1f) ? 1.5f : 1.0f, (sel || hov) ? 1.0f : 0.65f);
            wchar_t nlbl[24]{};
            std::swprintf(nlbl, std::size(nlbl), L"n%02d  %.0f%%", n + 1, load);
            ctx.text(nlbl, ctx.mono_xs, nx + 2.0f, ny, tw - 4.0f, th, (sel || hov) ? kTextBright : col, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
            ctx.add_hit(nx, ny, tw, th, HitKind::select_node, n, 0);
        }
    }

    // Lower Right: Prometheus Alertmanager (dynamic counts + clickable silence toggle)
    const float rx_x = pad + lw + pad;
    int firing_cnt = 0, pending_cnt = 0, silenced_cnt = 0;
    for (const auto& al : alerts_) {
        if (al.state == L"FIRING") ++firing_cnt;
        else if (al.state == L"PENDING") ++pending_cnt;
        else if (al.state == L"SILENCED") ++silenced_cnt;
    }
    wchar_t am_badge[64]{};
    if (firing_cnt == 0 && pending_cnt == 0) {
        std::swprintf(am_badge, std::size(am_badge), L"0 firing · %d silenced", silenced_cnt);
    } else {
        std::swprintf(am_badge, std::size(am_badge), L"%d firing · %d pending", firing_cnt, pending_cnt);
    }
    ctx.panel_box(rx_x, ly, rw, lower_h, L"Alertmanager :: Active Silences & Firing Rules", am_badge, active_pane_ == 1, 1);
    {
        ctx.push_clip(rx_x + 2.0f, ly + 22.0f, rw - 4.0f, lower_h - 24.0f);
        const int sn = selected_node_ % 36;
        const float nload = node_loads_[static_cast<std::size_t>(sn)];
        wchar_t ninfo[180]{};
        std::swprintf(ninfo, std::size(ninfo),
                      L"host=worker-%02d.%ls  cpu=%.1f%%  mem=%.1f%%  pkg_temp=%dC  nic=25GbE",
                      sn + 1, e.region, nload, std::min(96.0f, 44.0f + nload * 0.45f), 46 + static_cast<int>(nload * 0.25f));
        ctx.fill_rect(rx_x + 6.0f, ly + 25.0f, rw - 12.0f, 20.0f, pal.bg_header_active);
        ctx.text(ninfo, ctx.mono_xs, rx_x + 12.0f, ly + 25.0f, rw - 24.0f, 20.0f, pal.accent_primary);

        float ay = ly + 50.0f;
        const int a_scroll = std::clamp(scroll_offset_[1], 0, std::max(0, static_cast<int>(alerts_.size()) - 3));
        for (int i = a_scroll; i < static_cast<int>(alerts_.size()); ++i) {
            if (ay + 19.0f > ly + lower_h - 4.0f) break;
            const auto& al = alerts_[static_cast<std::size_t>(i)];
            const bool hov = ctx.hovered(rx_x + 4.0f, ay - 1.0f, rw - 8.0f, 19.0f);
            const float ps = pulse_strength(1, i, -1);
            if (hov || ps > 0.05f) ctx.fill_rect(rx_x + 4.0f, ay - 1.0f, rw - 8.0f, 19.0f, ps > 0.05f ? pulse_.color : pal.bg_header, ps > 0.05f ? (0.18f * ps) : 1.0f);
            ctx.pill(rx_x + 8.0f, ay + 1.0f, 62.0f, 16.0f, al.state,
                     al.col == kRed ? kRedSoft : (al.col == kAmber ? kAmberSoft : (al.col == kGreen ? kGreenSoft : pal.bg_void)),
                     al.col, 0.45f);
            ctx.text(al.name, ctx.mono_bold, rx_x + 76.0f, ay, 174.0f, 18.0f, al.state == L"SILENCED" ? kTextMuted : kTextBright);
            ctx.text(al.detail, ctx.mono_xs, rx_x + 252.0f, ay, rw - 260.0f, 18.0f, al.state == L"SILENCED" ? kTextDim : kTextNormal);
            ctx.add_hit(rx_x + 4.0f, ay - 1.0f, rw - 8.0f, 19.0f, HitKind::trigger_action, 9, i);
            ay += 20.0f;
        }
        ctx.pop_clip();
    }
}

// ==================== 4. PROXMOX VE / CEPH & ZFS CLUSTER ====================
void LiveSceneSession::render_proxmox_ceph(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float total_w = ctx.width - pad * 2.0f;
    const float total_h = bot - top - pad * 2.0f;
    const float tree_w = std::clamp(total_w * 0.21f, 210.0f, 270.0f);
    const float sub_w = 104.0f;
    const float main_x = pad + tree_w + pad + sub_w + pad;
    const float main_w = total_w - tree_w - sub_w - pad * 2.0f;

    // --- Left: Proxmox Server View Tree ---
    ctx.panel_box(pad, top + pad, tree_w, total_h, L"Server View", L"quorum 4/4", active_pane_ == 0, 0);
    struct TreeItem { int indent; int kind; const wchar_t* icon; const wchar_t* label; std::uint32_t col; const wchar_t* meta; };
    // kind: 0=DC, 1=HostNode, 2=VM, 3=Storage
    static constexpr TreeItem kItems[] = {
        {0, 0, L"◆", L"Datacenter",            kSky,   L"4 nodes"},
        {1, 1, L"▣", L"pve-01 (EPYC 9554)",    kGreen, L"42%"},
        {2, 2, L"▸", L"101 (k8s-ctrl-01)",     kGreen, L"8c/32G"},
        {2, 2, L"▸", L"102 (pg16-primary)",    kGreen, L"16c/64G"},
        {2, 2, L"▸", L"104 (envoy-edge-01)",   kGreen, L"8c/16G"},
        {2, 3, L"▤", L"zfs-nvme-r10",          kCyan,  L"68%"},
        {1, 1, L"▣", L"pve-02 (EPYC 9554)",    kGreen, L"51%"},
        {2, 2, L"▸", L"108 (kafka-brk-01)",    kGreen, L"8c/32G"},
        {2, 2, L"▸", L"109 (pg16-sync-rep)",   kGreen, L"16c/64G"},
        {2, 2, L"▸", L"201 (wazuh-siem)",      kAmber, L"8c/24G"},
        {2, 3, L"▤", L"ceph-rbd-prod",         kCyan,  L"54%"},
        {1, 1, L"▣", L"pve-03 (EPYC 9554)",    kGreen, L"37%"},
        {2, 2, L"▸", L"112 (clickhouse-01)",   kGreen, L"16c/64G"},
        {2, 2, L"▸", L"115 (gitlab-runner)",   kGreen, L"12c/32G"},
        {1, 1, L"▣", L"pve-04 (Backup/DR)",    kGreen, L"29%"},
        {2, 2, L"▸", L"204 (pbs-store-01)",    kSky,   L"8c/32G"},
        {2, 2, L"▸", L"209 (wg-gw-ha)",        kGreen, L"4c/8G"},
    };
    {
        ctx.push_clip(pad + 2.0f, top + pad + 22.0f, tree_w - 4.0f, total_h - 24.0f);
        float cy = top + pad + 25.0f;
        int host_ord = 0;
        const int t_scroll = std::clamp(scroll_offset_[0], 0, std::max(0, static_cast<int>(std::size(kItems)) - 6));
        for (int i = 0; i < static_cast<int>(std::size(kItems)); ++i) {
            const auto& it = kItems[static_cast<std::size_t>(i)];
            if (i < t_scroll) {
                if (it.kind == 1) ++host_ord;
                continue;
            }
            if (cy + 18.5f > top + pad + total_h - 3.0f) break;
            const bool sel = (selected_row_[0] == i);
            const bool hov = ctx.hovered(pad + 2.0f, cy, tree_w - 4.0f, 18.5f);
            if (sel || hov) ctx.fill_rect(pad + 2.0f, cy, tree_w - 4.0f, 18.5f, sel ? pal.bg_row_sel : pal.bg_header);
            const float ix = pad + 7.0f + static_cast<float>(it.indent) * 13.0f;
            ctx.text(it.icon, ctx.mono_bold, ix, cy, 13.0f, 18.5f, it.col);
            ctx.text(it.label, ctx.mono_xs, ix + 14.0f, cy, tree_w - (ix - pad) - 60.0f, 18.5f, sel ? kTextBright : kTextNormal);
            std::wstring meta_s = it.meta;
            if (it.kind == 1) {
                const float live_c = node_loads_[static_cast<std::size_t>(host_ord % 36)];
                ++host_ord;
                wchar_t mb[16]{};
                std::swprintf(mb, std::size(mb), L"%.0f%%", live_c);
                meta_s = mb;
            }
            ctx.text(meta_s, ctx.mono_xs, pad + tree_w - 52.0f, cy, 46.0f, 18.5f, kTextDim, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
            ctx.add_hit(pad + 2.0f, cy, tree_w - 4.0f, 18.5f, HitKind::select_row, 0, i);
            cy += 18.5f;
        }
        ctx.pop_clip();
    }

    // --- Middle: Proxmox Authentic Sub-Navigation Menu ---
    const float sub_x = pad + tree_w + pad;
    ctx.fill_rect(sub_x, top + pad, sub_w, total_h, pal.bg_panel);
    ctx.draw_rect(sub_x, top + pad, sub_w, total_h, pal.border_dim);
    static constexpr const wchar_t* kPveTabs[] = {
        L"Summary", L"Notes", L"Shell", L"System", L"Network", L"Certificates", L"Disks / ZFS", L"Ceph", L"Replication", L"Firewall", L"Task History"
    };
    float ty = top + pad + 6.0f;
    for (int i = 0; i < static_cast<int>(std::size(kPveTabs)); ++i) {
        const bool sel = (active_tab_ % 11 == i);
        const bool hov = ctx.hovered(sub_x + 2.0f, ty, sub_w - 4.0f, 22.0f);
        if (sel || hov) ctx.fill_rect(sub_x + 2.0f, ty, sub_w - 4.0f, 22.0f, sel ? pal.bg_row_sel : pal.bg_header_active);
        if (sel) ctx.fill_rect(sub_x + 2.0f, ty, 2.5f, 22.0f, pal.accent_primary);
        ctx.text(kPveTabs[i], ctx.ui_sm, sub_x + 10.0f, ty, sub_w - 14.0f, 22.0f, (sel || hov) ? pal.accent_primary : kTextNormal);
        ctx.add_hit(sub_x + 2.0f, ty, sub_w - 4.0f, 22.0f, HitKind::select_tab, i, 0);
        ty += 23.0f;
    }

    const int sel_item = std::clamp(selected_row_[0], 0, static_cast<int>(std::size(kItems)) - 1);
    const auto& sel_obj = kItems[static_cast<std::size_t>(sel_item)];
    const float top_pane_h = std::floor(total_h * 0.60f);
    const float bot_pane_h = total_h - top_pane_h - pad;

    const std::wstring obj_prefix = (sel_obj.kind == 2) ? L"VM " : ((sel_obj.kind == 3) ? L"Storage " : ((sel_obj.kind == 0) ? L"" : L"Node "));
    const std::wstring obj_badge = (sel_obj.kind == 2) ? L"QEMU/KVM 9.0 · running" : L"pve-kernel 6.8.12-4-pve";

    // --- Right Top: Context-aware Node/VM/Storage View ---
    ctx.panel_box(main_x, top + pad, main_w, top_pane_h,
                  obj_prefix + std::wstring(sel_obj.label) + L" — " + kPveTabs[active_tab_ % 11],
                  obj_badge, active_pane_ == 1, 1, 86.0f);
    ctx.action_btn(main_x + main_w - 82.0f, top + pad + 3.0f, 76.0f, 15.0f, L"Scrub ZFS", pal.accent_primary, HitKind::trigger_action, 4);
    {
        ctx.push_clip(main_x + 2.0f, top + pad + 22.0f, main_w - 4.0f, top_pane_h - 24.0f);
        const float px = main_x + 10.0f;
        const float pw = main_w - 20.0f;
        const int ptab = active_tab_ % 11;
        if (ptab == 1) {
            // Notes / Runbook tab
            float cy = top + pad + 28.0f;
            ctx.text(L"# Operational Runbook — " + std::wstring(e.cluster) + L" (" + sel_obj.label + L")", ctx.mono_bold, px, cy, pw, 17.0f, pal.accent_primary); cy += 22.0f;
            static constexpr const wchar_t* kNotes[] = {
                L"- Quorum: 4-node Corosync ring0 (25GbE bond0) + ring1 (10GbE mgmt) · knet crypto=aes256",
                L"- Fencing: IPMI watchdog + hardware PDU A/B dual-feed; HA group 'prod-ha' pinned to pve-01..03",
                L"- Storage: Ceph Reef 18.2.4 (24x Micron 7450 NVMe, 3x replica) + local ZFS nvme-r10 ashift=12",
                L"- Backups: PBS incremental dirty-bitmap daily 02:00 UTC (retention: 14d / 8w / 12m, Zstd)",
                L"- Maintenance window: Sundays 03:00–05:00 UTC · Change ticket required for live kernel upgrade",
                L"- On-call escalation: #sre-infra-prod · PagerDuty service PD-PVE-CORE",
            };
            for (const wchar_t* ln : kNotes) { ctx.text(ln, ctx.mono_xs, px, cy, pw, 17.0f, kTextNormal); cy += 18.0f; }
        } else if (ptab == 2) {
            // Proxmox embedded Shell tab -> live console lines!
            float cy = top + pad + 27.0f;
            ctx.text(L"root@" + std::wstring(sel_obj.label) + L":~# pveversion -v && uptime", ctx.mono_bold, px, cy, pw, 16.0f, kGreen);
            cy += 18.0f;
            const int max_l = std::max(1, static_cast<int>((top_pane_h - 52.0f) / 15.0f));
            const int total = static_cast<int>(console_lines_.size());
            const int start_i = std::max(0, total - max_l);
            for (int i = start_i; i < total; ++i) {
                ctx.text(console_lines_[static_cast<std::size_t>(i)].text, ctx.mono_xs, px, cy, pw, 15.0f, console_lines_[static_cast<std::size_t>(i)].color);
                cy += 15.0f;
            }
        } else if (ptab == 4) {
            // Proxmox Network interfaces tab
            float cy = top + pad + 28.0f;
            ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 17.0f, pal.bg_header);
            ctx.text(L"NAME     TYPE       ACTIVE  AUTOBOOT  VLAN-AWARE  CIDR / PORTS                   COMMENT", ctx.mono_xs, px, cy, pw, 17.0f, pal.accent_primary);
            cy += 19.0f;
            const std::array<std::wstring, 6> ifaces{{
                L"eno1     eth        Yes     Yes       No          25000Mb/s Full (mlx5_core)     Primary uplink A",
                L"eno2     eth        Yes     Yes       No          25000Mb/s Full (mlx5_core)     Primary uplink B",
                L"bond0    bond       Yes     Yes       No          LACP 802.3ad (eno1 eno2)       50GbE trunk",
                L"vmbr0    bridge     Yes     Yes       Yes         " + std::wstring(e.subnet) + L".12.11/24          Mgmt & K8s bridge",
                L"vmbr1    bridge     Yes     Yes       Yes         " + std::wstring(e.subnet) + L".31.11/24 (mtu9000) Ceph / SAN RDMA",
                L"wg0      wireguard  Yes     Yes       No          10.254.0.1/24                  DR tunnel",
            }};
            for (const auto& ln : ifaces) { ctx.text(ln, ctx.mono_xs, px, cy, pw, 17.0f, kTextNormal); cy += 18.0f; }
        } else if (ptab == 5) {
            // Certificates (ACME / pve-ssl) tab
            float cy = top + pad + 28.0f;
            ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 17.0f, pal.bg_header);
            ctx.text(L"FILE                    ISSUER                      SUBJECT                        VALID UNTIL", ctx.mono_xs, px, cy, pw, 17.0f, pal.accent_primary);
            cy += 19.0f;
            const std::array<std::wstring, 4> pcerts{{
                L"pve-root-ca.pem         PVE Cluster Internal CA     CN=Proxmox Virtual Env CA      2034-11-18 (OK)",
                L"pve-ssl.pem             Vault Intermediate PKI      CN=pve-01." + std::wstring(e.domain) + L"   2027-03-08 (AUTO)",
                L"pveproxy-ssl.pem        Let's Encrypt E5 (ACME)     SAN=*." + std::wstring(e.domain) + L"       2027-02-14 (71d)",
                L"corosync-knet.key       Shared AES256-GCM Key       ring0 + ring1 authenticated    Rotated 14d ago",
            }};
            for (const auto& ln : pcerts) { ctx.text(ln, ctx.mono_xs, px, cy, pw, 17.0f, kGreen); cy += 19.0f; }
        } else if (ptab == 6) {
            // Disks / ZFS NVMe table
            float cy = top + pad + 28.0f;
            ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 17.0f, pal.bg_header);
            ctx.text(L"DEVICE        MODEL                       SIZE     TEMP   WEAR   SMART      USAGE / ZPOOL", ctx.mono_xs, px, cy, pw, 17.0f, pal.accent_primary);
            cy += 19.0f;
            for (int d = 0; d < 6; ++d) {
                wchar_t dl[180]{};
                std::swprintf(dl, std::size(dl), L"/dev/nvme%dn1  Micron_7450_MTFDKCB3T8TFR   3.84 TB  %2dC    %2d%%    PASSED     %ls",
                              d, static_cast<int>(osd_temps_[static_cast<std::size_t>(d)]), 2 + d,
                              d < 4 ? L"zfs-nvme-r10 (RAIDZ2)" : L"ceph-osd bluestore");
                ctx.text(dl, ctx.mono_xs, px, cy, pw, 17.0f, d < 4 ? kCyan : kGreen);
                cy += 18.0f;
            }
            wchar_t zs[128]{};
            std::swprintf(zs, std::size(zs), L"zpool nvme-r10: ONLINE · ashift=12 · compression=lz4 · scrub %.2f%% (0 err) · ARC hit 96.4%%", zfs_scrub_pct_);
            ctx.text(zs, ctx.mono_bold, px, cy + 6.0f, pw, 17.0f, kAmber);
        } else if (ptab == 7) {
            // Ceph cluster status tab
            float cy = top + pad + 28.0f;
            ctx.pill(px, cy, 82.0f, 18.0f, L"HEALTH_OK", kGreenSoft, kGreen, 0.5f);
            ctx.text(L"Ceph Reef 18.2.4 · 3 MONs (quorum: pve-01,pve-02,pve-03) · 2 MGRs · 24/24 OSDs up+in", ctx.mono_bold, px + 90.0f, cy, pw - 90.0f, 18.0f, kTextBright);
            cy += 24.0f;
            ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 17.0f, pal.bg_header);
            ctx.text(L"POOL             ID   SIZE/MIN  PGs   USED      AVAIL     CLIENT IOPS   READ/WRITE", ctx.mono_xs, px, cy, pw, 17.0f, pal.accent_primary);
            cy += 19.0f;
            static constexpr const wchar_t* kPools[] = {
                L"rbd-prod-nvme    14   3 / 2     256   18.4 TiB  21.9 TiB  42.8 kIOPS    1.42 / 0.88 GB/s",
                L"cephfs_data      15   3 / 2     128    5.2 TiB  21.9 TiB   6.4 kIOPS    312 / 140 MB/s",
                L"k8s-csi-block    16   3 / 2     128    2.5 TiB  21.9 TiB  11.9 kIOPS    480 / 260 MB/s",
            };
            for (const wchar_t* pl : kPools) { ctx.text(pl, ctx.mono_xs, px, cy, pw, 17.0f, kTextNormal); cy += 18.0f; }
        } else if (ptab == 8) {
            // Replication tab
            float cy = top + pad + 28.0f;
            ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 17.0f, pal.bg_header);
            ctx.text(L"ID        GUEST               TARGET    SCHEDULE   LAST SYNC       DURATION  STATUS", ctx.mono_xs, px, cy, pw, 17.0f, pal.accent_primary);
            cy += 19.0f;
            const std::array<std::wstring, 4> reps{{
                L"101-0     101 (k8s-ctrl-01)   pve-02    */15       " + relative_clock_hms(310) + L"        4.2s      OK (delta 142M)",
                L"102-0     102 (pg16-primary)  pve-02    */5        " + relative_clock_hms(95)  + L"        8.8s      OK (delta 684M)",
                L"104-0     104 (envoy-edge-01) pve-03    */15       " + relative_clock_hms(420) + L"        1.9s      OK (delta 48M)",
                L"201-0     201 (wazuh-siem)    pve-04    */30       " + relative_clock_hms(890) + L"       12.4s      OK (delta 1.1G)",
            }};
            for (const auto& ln : reps) { ctx.text(ln, ctx.mono_xs, px, cy, pw, 17.0f, kGreen); cy += 18.0f; }
        } else if (ptab == 3 || ptab == 9) {
            // System Services / Firewall tab
            float cy = top + pad + 28.0f;
            ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 17.0f, pal.bg_header);
            ctx.text(ptab == 9 ? L"DIR   ACTION   PROTO   DPORT       SOURCE              COMMENT"
                               : L"UNIT / DAEMON             STATE     SUBSTATE   DESCRIPTION",
                     ctx.mono_xs, px, cy, pw, 17.0f, pal.accent_primary);
            cy += 19.0f;
            if (ptab == 9) {
                static constexpr const wchar_t* kFw[] = {
                    L"IN    ACCEPT   tcp     8006        10.240.4.0/24       PVE WebGUI / API from Ops Bastion",
                    L"IN    ACCEPT   udp     5405:5412   10.240.12.0/24      Corosync cluster knet ring0",
                    L"IN    ACCEPT   tcp     6789,3300   10.240.31.0/24      Ceph MON v1/v2 SAN fabric",
                    L"IN    ACCEPT   tcp     6800:7300   10.240.31.0/24      Ceph OSD replication",
                    L"IN    DROP     all     *           !10.240.0.0/16      Default ingress deny (logged)",
                };
                for (int i = 0; i < 5; ++i) { ctx.text(kFw[i], ctx.mono_xs, px, cy, pw, 17.0f, i == 4 ? kRed : kGreen); cy += 18.0f; }
            } else {
                static constexpr const wchar_t* kSvcs[] = {
                    L"pve-cluster.service       active    running    The Proxmox VE cluster filesystem (pmxcfs)",
                    L"corosync.service          active    running    Corosync Cluster Engine (quorate 4/4, ring0 OK)",
                    L"pve-ha-lrm.service        active    running    PVE Local HA Resource Manager Daemon",
                    L"ceph-mon@pve-01.service   active    running    Ceph cluster monitor daemon (Reef 18.2.4)",
                    L"pveproxy.service          active    running    PVE API Proxy Server (TLS 1.3)",
                    L"pve-firewall.service      active    running    Proxmox VE nftables Firewall (enabled)",
                    L"zfs-zed.service           active    running    ZFS Event Daemon (scrub active)",
                };
                for (const wchar_t* s : kSvcs) { ctx.text(s, ctx.mono_xs, px, cy, pw, 17.0f, kGreen); cy += 18.0f; }
            }
        } else if (ptab == 10) {
            // Task History tab (extended view)
            float cy = top + pad + 28.0f;
            ctx.text(L"Recent Cluster Audit & Task Log (UPIDs)", ctx.mono_bold, px, cy, pw, 16.0f, pal.accent_primary); cy += 20.0f;
            const std::array<std::wstring, 6> upids{{
                relative_clock_hms(120)  + L"  UPID:pve-04:0014A812:vzdump:102:root@pam:     RUNNING (PBS dirty-bitmap)",
                relative_clock_hms(960)  + L"  UPID:pve-01:00149C04:zfsscrub:nvme-r10:       RUNNING (0 cksum errors)",
                relative_clock_hms(2140) + L"  UPID:pve-02:00148810:qmigrate:108:ha-mgr:     OK (live downtime 18ms)",
                relative_clock_hms(3820) + L"  UPID:pve-03:00147102:cephscrub:14.3f:ceph:    OK (28412 objects clean)",
                relative_clock_hms(5400) + L"  UPID:pve-01:00145A99:zfssnap:102:root@pam:    OK (replicated to pve-04)",
                relative_clock_hms(7210) + L"  UPID:pve-02:00143E11:aptupdate:pve-02:ans:    OK (pve-kernel 6.8.12-4)",
            }};
            for (const auto& u : upids) { ctx.text(u, ctx.mono_xs, px, cy, pw, 17.0f, kTextNormal); cy += 18.0f; }
        } else {
            // Summary tab: adapts cleanly to VM vs Host/Datacenter/Storage
            const float half_w = (pw - 10.0f) * 0.5f;
            const float ch = std::max(84.0f, top_pane_h - 138.0f);
            const float cy = top + pad + 28.0f;

            ctx.text(sel_obj.kind == 2 ? L"Guest vCPU utilization & steal%" : L"CPU usage & IO delay", ctx.mono_bold, px, cy, half_w, 15.0f, pal.accent_primary);
            ctx.draw_series(px, cy + 17.0f, half_w, ch, series_cpu_, 100.0f, pal.accent_primary, 1.5f, true, true, L"%");
            ctx.draw_series(px + 34.0f, cy + 17.0f, half_w - 34.0f, ch - 14.0f, series_lat_p50_, 40.0f, kAmber, 1.2f, false, false);

            ctx.text(sel_obj.kind == 2 ? L"Guest RAM & VirtIO Balloon" : (L"Memory & ZFS ARC (" + std::wstring(e.cluster) + L")"), ctx.mono_bold, px + half_w + 10.0f, cy, half_w, 15.0f, kCyan);
            ctx.draw_series(px + half_w + 10.0f, cy + 17.0f, half_w, ch, series_mem_, 100.0f, kCyan, 1.5f, true, true, L"%");

            const float sy = cy + ch + 24.0f;
            const float sh = top + pad + top_pane_h - sy - 8.0f;
            if (sel_obj.kind == 2) {
                // Authentic VM hardware/guest cards instead of host Ceph/ZFS
                ctx.fill_rect(px, sy, half_w, sh, pal.bg_void);
                ctx.draw_rect(px, sy, half_w, sh, pal.border_dim);
                ctx.pill(px + 8.0f, sy + 7.0f, 68.0f, 16.0f, L"RUNNING", kGreenSoft, kGreen, 0.45f);
                ctx.text(L"QEMU Guest Agent active · " + std::wstring(sel_obj.meta) + L" · NUMA=1", ctx.mono_bold, px + 82.0f, sy + 7.0f, half_w - 90.0f, 16.0f, kTextBright);
                ctx.text(L"IP: " + std::wstring(e.subnet) + L".12." + std::to_wstring(100 + sel_item) + L"/24  ·  Bridge: vmbr0 (virtio-net multiqueue=8)",
                         ctx.mono_xs, px + 10.0f, sy + 29.0f, half_w - 20.0f, 15.0f, kTextNormal);
                ctx.text(L"Machine: q35-9.0 · BIOS: OVMF (UEFI) · CPU: host (EPYC-Genoa)",
                         ctx.mono_xs, px + 10.0f, sy + 46.0f, half_w - 20.0f, 14.0f, kTextMuted);

                const float zx = px + half_w + 10.0f;
                ctx.fill_rect(zx, sy, half_w, sh, pal.bg_void);
                ctx.draw_rect(zx, sy, half_w, sh, pal.border_dim);
                ctx.pill(zx + 8.0f, sy + 7.0f, 76.0f, 16.0f, L"VIRTIO-SCSI", kBlueSoft, pal.accent_primary, 0.45f);
                ctx.text(L"scsi0: ceph-rbd-prod:vm-disk-0 (discard=on, iothread=1)", ctx.mono_bold, zx + 90.0f, sy + 7.0f, half_w - 98.0f, 16.0f, kTextBright);
                wchar_t vdio[120]{};
                std::swprintf(vdio, std::size(vdio), L"Disk Read: %.1f MB/s · Write: %.1f MB/s · Snapshot: @auto-hourly",
                              180.0f + std::sin(elapsed_ * 1.3f) * 32.0f, 94.0f + std::cos(elapsed_ * 1.1f) * 18.0f);
                ctx.text(vdio, ctx.mono_xs, zx + 10.0f, sy + 29.0f, half_w - 20.0f, 15.0f, kCyan);
                ctx.meter_bar(zx + 10.0f, sy + 48.0f, half_w - 20.0f, 7.0f, 0.62f, pal.accent_primary);
            } else {
                ctx.fill_rect(px, sy, half_w, sh, pal.bg_void);
                ctx.draw_rect(px, sy, half_w, sh, pal.border_dim);
                ctx.pill(px + 8.0f, sy + 7.0f, 72.0f, 16.0f, L"HEALTH_OK", kGreenSoft, kGreen, 0.45f);
                ctx.text(L"Ceph Reef 18.2.4 · 24/24 OSDs up · 512 PGs active+clean", ctx.mono_bold, px + 86.0f, sy + 7.0f, half_w - 94.0f, 16.0f, kTextBright);
                wchar_t ceph_s[120]{};
                std::swprintf(ceph_s, std::size(ceph_s), L"Used: 26.1 / 48.0 TiB (54.4%%)  ·  %.1fk IOPS  ·  Recovery: 0 B/s",
                              series_iops_.empty() ? 48.0f : series_iops_.back());
                ctx.text(ceph_s, ctx.mono_xs, px + 10.0f, sy + 29.0f, half_w - 20.0f, 15.0f, kTextNormal);
                ctx.meter_bar(px + 10.0f, sy + 48.0f, half_w - 20.0f, 7.0f, 0.544f, kGreen);

                const float zx = px + half_w + 10.0f;
                ctx.fill_rect(zx, sy, half_w, sh, pal.bg_void);
                ctx.draw_rect(zx, sy, half_w, sh, pal.border_dim);
                ctx.pill(zx + 8.0f, sy + 7.0f, 64.0f, 16.0f, L"ONLINE", kBlueSoft, pal.accent_primary, 0.45f);
                ctx.text(L"ZFS nvme-r10 (RAIDZ2 ashift=12 lz4) · ARC Hit 96.4%", ctx.mono_bold, zx + 78.0f, sy + 7.0f, half_w - 86.0f, 16.0f, kTextBright);
                wchar_t zfs_s[120]{};
                std::swprintf(zfs_s, std::size(zfs_s), L"Scrub: %.2f%% scanned (0 repaired, 0 cksum err) · DEDUP 1.18x", zfs_scrub_pct_);
                ctx.text(zfs_s, ctx.mono_xs, zx + 10.0f, sy + 29.0f, half_w - 20.0f, 15.0f, kAmber);
                ctx.meter_bar(zx + 10.0f, sy + 48.0f, half_w - 20.0f, 7.0f, zfs_scrub_pct_ / 100.0f, kCyan);
            }
        }
        ctx.pop_clip();
    }

    // --- Right Bottom: Cluster Tasks (live relative start times) ---
    const float by = top + pad + top_pane_h + pad;
    ctx.panel_box(main_x, by, main_w, bot_pane_h, L"Tasks", L"cluster-wide", active_pane_ == 2, 2);
    {
        ctx.push_clip(main_x + 2.0f, by + 22.0f, main_w - 4.0f, bot_pane_h - 24.0f);
        float cy = by + 24.0f;
        ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"START TIME    NODE     USER        TYPE             TARGET                STATUS",
                 ctx.mono_xs, main_x + 10.0f, cy, main_w - 20.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;

        wchar_t pbs_st[64]{}, zfs_st[64]{};
        std::swprintf(pbs_st, std::size(pbs_st), L"RUNNING %.1f%% (1.42 GiB/s)", backup_pct_);
        std::swprintf(zfs_st, std::size(zfs_st), L"SCRUB %.2f%% (0 errors)", zfs_scrub_pct_);
        struct TaskRow { std::wstring time; std::wstring node; std::wstring user; std::wstring type; std::wstring tgt; std::wstring st; std::uint32_t col; };
        std::vector<TaskRow> tasks;
        tasks.reserve(pve_tasks_.size() + 7);
        for (const auto& pt : pve_tasks_) {
            tasks.push_back({pt.time, pt.node, pt.user, pt.type, pt.target, pt.status, pt.color});
        }
        tasks.push_back({relative_clock_hms(145),  L"pve-04", L"root@pam",   L"vzdump (PBS)",    L"VM 102 (pg16-primary)", pbs_st, kCyan});
        tasks.push_back({relative_clock_hms(1820), L"pve-01", L"zfs-zed",    L"zpool-scrub",     L"pool/nvme-r10",         zfs_st, kAmber});
        tasks.push_back({relative_clock_hms(2310), L"pve-02", L"ha-manager", L"qmigrate (live)", L"VM 108 -> pve-02",      L"OK (downtime 18ms)", kGreen});
        tasks.push_back({relative_clock_hms(3740), L"pve-03", L"ceph-mgr",   L"deep-scrub",      L"pg 14.3f (28412 obj)",  L"OK (0 inconsistent)", kGreen});
        tasks.push_back({relative_clock_hms(5120), L"pve-01", L"root@pam",   L"zfs-snapshot",    L"nvme-r10/vm-102@auto",  L"OK (replicated dr-02)", kGreen});
        tasks.push_back({relative_clock_hms(7490), L"pve-02", L"ansible",    L"apt-dist-upgr",   L"pve-kernel-6.8.12",     L"OK", kGreen});
        tasks.push_back({relative_clock_hms(9180), L"pve-04", L"root@pam",   L"pbs-prune-gc",    L"datastore/prod",        L"OK (freed 842 GiB)", kGreen});
        const int tk_scroll = std::clamp(scroll_offset_[2], 0, std::max(0, static_cast<int>(tasks.size()) - 4));
        for (int i = tk_scroll; i < static_cast<int>(tasks.size()); ++i) {
            if (cy + 16.5f > by + bot_pane_h - 3.0f) break;
            const auto& t = tasks[static_cast<std::size_t>(i)];
            const bool sel = (selected_row_[2] == i);
            const bool hov = ctx.hovered(main_x + 2.0f, cy, main_w - 4.0f, 16.5f);
            const float ps = pulse_strength(2, i, -1);
            if (sel || hov) ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 16.5f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((i % 2) == 1) ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 16.5f, pal.bg_row_alt);
            if (ps > 0.05f) ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 16.5f, pulse_.color, 0.20f * ps);
            wchar_t row[220]{};
            std::swprintf(row, std::size(row), L"%-13ls %-8ls %-11ls %-16ls %-21ls %ls",
                          t.time.c_str(), t.node.c_str(), t.user.c_str(), t.type.c_str(), t.tgt.c_str(), t.st.c_str());
            ctx.text(row, ctx.mono_xs, main_x + 10.0f, cy, main_w - 20.0f, 16.5f, sel ? kTextBright : t.col);
            ctx.add_hit(main_x + 2.0f, cy, main_w - 4.0f, 16.5f, HitKind::select_row, 2, i);
            cy += 16.5f;
        }
        ctx.pop_clip();
    }
}

} // namespace bosskey::win

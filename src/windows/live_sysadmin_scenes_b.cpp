#include "bosskey/windows/live_sysadmin_scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cwctype>

namespace bosskey::win {

using namespace live_detail;

// ==================== 5. SIEM / SOC FIREWALL & IDS (WAZUH / SURICATA) ====================
void LiveSceneSession::render_siem_soc(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;

    // Authentic Kibana / Wazuh KQL search bar + hits histogram (clickable filter!)
    const float kql_y = top + 2.0f;
    const float kql_h = 24.0f;
    const bool kql_hov = ctx.hovered(pad, kql_y, w - 246.0f, kql_h);
    ctx.fill_rect(pad, kql_y, w, kql_h, !active_filter_.empty() ? kBlueSoft : (kql_hov ? pal.bg_header_active : pal.bg_header));
    ctx.draw_rect(pad, kql_y, w, kql_h, (kql_hov || !active_filter_.empty()) ? pal.accent_primary : pal.border_dim);
    ctx.pill(pad + 6.0f, kql_y + 4.0f, 34.0f, 16.0f, L"KQL", kBlueSoft, pal.accent_primary, 0.5f);
    const std::wstring kql = !active_filter_.empty()
        ? (L"filter: \"" + active_filter_ + L"\" AND agent.labels.env: \"" + std::wstring(e.cluster) + L"\"")
        : (L"rule.level >= 7 AND agent.labels.env: \"" + std::wstring(e.cluster) + L"\" AND NOT rule.id: 100002");
    ctx.text(kql, ctx.mono_xs, pad + 48.0f, kql_y, w - 260.0f, kql_h, kTextBright);
    ctx.add_hit(pad, kql_y, w - 246.0f, kql_h, HitKind::edit_packet_filter);

    std::vector<int> matched_ev;
    std::wstring f_low = active_filter_;
    for (wchar_t& ch : f_low) ch = static_cast<wchar_t>(std::towlower(ch));
    for (int i = 0; i < static_cast<int>(ids_events_.size()); ++i) {
        if (f_low.empty()) {
            matched_ev.push_back(i);
        } else {
            const auto& ev = ids_events_[static_cast<std::size_t>(i)];
            std::wstring hay = ev.severity + L" " + ev.action + L" " + ev.src_ip + L" " + ev.geo + L" " + ev.signature;
            for (wchar_t& ch : hay) ch = static_cast<wchar_t>(std::towlower(ch));
            if (hay.find(f_low) != std::wstring::npos) matched_ev.push_back(i);
        }
    }
    ctx.text(L"Hits: " + std::to_wstring(matched_ev.size()) + L" / " + std::to_wstring(ids_events_.size()) + L" · Index: wazuh-alerts-4.x",
             ctx.mono_xs, pad + w - 240.0f, kql_y, 232.0f, kql_h, kTextMuted, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);

    const float hist_y = kql_y + kql_h + pad;
    const float hist_h = 46.0f;
    ctx.fill_rect(pad, hist_y, w, hist_h, pal.bg_panel);
    ctx.draw_rect(pad, hist_y, w, hist_h, pal.border_dim);
    ctx.draw_histogram(pad + 8.0f, hist_y + 5.0f, w - 16.0f, hist_h - 10.0f, series_siem_, 100.0f, pal.accent_primary);
    ctx.text(L"alerts/min (Suricata + Wazuh)", ctx.mono_xs, pad + 12.0f, hist_y + 3.0f, 190.0f, 13.0f, kTextDim);

    const float y0 = hist_y + hist_h + pad;
    const float h = bot - y0 - pad;
    const float top_h = std::floor(h * 0.56f);
    const float bot_h = h - top_h - pad;
    const float left_w = std::floor(w * 0.64f);
    const float right_w = w - left_w - pad;
    const float y1 = y0 + top_h + pad;

    // --- Top Left: Suricata / Wazuh Events Table ---
    ctx.panel_box(pad, y0, left_w, top_h, L"Suricata 7.0.8 Inline IPS :: Security Events", L"ET-PRO 48,291 sigs", active_pane_ == 0, 0);
    {
        ctx.push_clip(pad + 2.0f, y0 + 22.0f, left_w - 4.0f, top_h - 24.0f);
        float cy = y0 + 23.0f;
        ctx.fill_rect(pad + 2.0f, cy, left_w - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"TIMESTAMP", ctx.mono_xs, pad + 8.0f, cy, 62.0f, 16.0f, pal.accent_primary);
        ctx.text(L"SEV", ctx.mono_xs, pad + 72.0f, cy, 40.0f, 16.0f, pal.accent_primary);
        ctx.text(L"SID", ctx.mono_xs, pad + 114.0f, cy, 56.0f, 16.0f, pal.accent_primary);
        ctx.text(L"ACTION", ctx.mono_xs, pad + 172.0f, cy, 48.0f, 16.0f, pal.accent_primary);
        ctx.text(L"SRC IP", ctx.mono_xs, pad + 222.0f, cy, 108.0f, 16.0f, pal.accent_primary);
        ctx.text(L"GEO", ctx.mono_xs, pad + 332.0f, cy, 52.0f, 16.0f, pal.accent_primary);
        ctx.text(L"SIGNATURE", ctx.mono_xs, pad + 386.0f, cy, left_w - 392.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;

        const int max_rows = std::max(1, static_cast<int>((top_h - 44.0f) / 16.5f));
        const int scroll = std::clamp(scroll_offset_[0], 0, std::max(0, static_cast<int>(matched_ev.size()) - max_rows));
        for (int r = 0; r < max_rows && (scroll + r) < static_cast<int>(matched_ev.size()); ++r) {
            const int ev_i = matched_ev[static_cast<std::size_t>(scroll + r)];
            const auto& ev = ids_events_[static_cast<std::size_t>(ev_i)];
            const bool sel = (selected_row_[0] == scroll + r);
            const bool hov = ctx.hovered(pad + 2.0f, cy, left_w - 4.0f, 16.5f);
            ctx.fill_rect(pad + 2.0f, cy, left_w - 4.0f, 16.5f,
                          sel ? pal.bg_row_sel : (hov ? pal.bg_header : ((r % 2) == 1 ? pal.bg_row_alt : pal.bg_panel)));

            ctx.text(ev.timestamp, ctx.mono_xs, pad + 8.0f, cy, 62.0f, 16.5f, kTextDim);
            ctx.pill(pad + 72.0f, cy + 1.0f, 36.0f, 14.5f, ev.severity,
                     ev.sev_color == kRed ? kRedSoft : (ev.sev_color == kOrange || ev.sev_color == kAmber ? kAmberSoft : kBlueSoft),
                     ev.sev_color, 0.45f);
            ctx.text(ev.rule_id, ctx.mono_xs, pad + 114.0f, cy, 56.0f, 16.5f, kTextMuted);
            ctx.text(ev.action, ctx.mono_bold, pad + 172.0f, cy, 48.0f, 16.5f,
                     ev.action == L"DROP" || ev.action == L"BLOCK" ? kRed : kAmber);
            ctx.text(ev.src_ip, ctx.mono_xs, pad + 222.0f, cy, 108.0f, 16.5f, kCyan);
            ctx.text(ev.geo, ctx.mono_xs, pad + 332.0f, cy, 52.0f, 16.5f, kTextMuted);
            ctx.text(ev.signature, ctx.mono_xs, pad + 386.0f, cy, left_w - 392.0f, 16.5f, sel ? kTextBright : kTextNormal);
            ctx.add_hit(pad + 2.0f, cy, left_w - 4.0f, 16.5f, HitKind::select_row, 0, scroll + r);
            cy += 16.5f;
        }
        ctx.pop_clip();
    }

    // --- Top Right: Structured EVE-JSON Document Inspector ---
    const float rx = pad + left_w + pad;
    ctx.panel_box(rx, y0, right_w, top_h, L"Document :: /var/log/suricata/eve.json", L"MITRE T1190 / T1110", active_pane_ == 1, 1, 78.0f);
    ctx.action_btn(rx + right_w - 74.0f, y0 + 3.0f, 68.0f, 15.0f, L"+Block IP", kRed, HitKind::trigger_action, 10);
    {
        ctx.push_clip(rx + 2.0f, y0 + 22.0f, right_w - 4.0f, top_h - 24.0f);
        const float px = rx + 10.0f;
        const float pw = right_w - 20.0f;
        float jy = y0 + 26.0f;
        if (!matched_ev.empty()) {
            const int midx = std::clamp(selected_row_[0], 0, static_cast<int>(matched_ev.size()) - 1);
            const auto& ev = ids_events_[static_cast<std::size_t>(matched_ev[static_cast<std::size_t>(midx)])];
            const bool is_udp = ev.dst_port.find(L"udp") != std::wstring::npos;
            const bool is_icmp = ev.dst_port.find(L"icmp") != std::wstring::npos;
            const std::wstring flow_st = is_icmp
                ? L"icmp_echo -> logged_by_ids"
                : (is_udp
                    ? ((ev.action == L"DROP" || ev.action == L"BLOCK") ? L"udp_flow -> dropped_by_ips" : L"udp_flow -> inspected")
                    : ((ev.action == L"DROP" || ev.action == L"BLOCK") ? L"established -> reset_by_ips" : L"established -> alert_only"));
            const int ms_part = 100 + (_wtoi(ev.rule_id.c_str()) + midx * 37) % 880;
            const std::array<std::pair<std::wstring, std::wstring>, 11> kv{{
                {L"timestamp",        current_date_iso() + L"T" + ev.timestamp + L"." + std::to_wstring(ms_part) + L"Z"},
                {L"sensor.host",      e.fqdn},
                {L"event.kind",       L"alert"},
                {L"alert.signature_id", ev.rule_id},
                {L"alert.action",     ev.action},
                {L"alert.severity",   ev.severity},
                {L"source.ip",        ev.src_ip},
                {L"source.geo",       ev.geo},
                {L"destination.port", ev.dst_port},
                {L"rule.description", ev.signature},
                {L"flow.state",       flow_st},
            }};
            for (const auto& [k, v] : kv) {
                if (jy + 15.5f > y0 + top_h - 6.0f) break;
                ctx.text(L"\"" + k + L"\":", ctx.mono_xs, px, jy, 138.0f, 15.5f, pal.accent_primary);
                ctx.text(L"\"" + v + L"\"", ctx.mono_xs, px + 140.0f, jy, pw - 140.0f, 15.5f,
                         k == L"alert.action" ? (ev.action == L"ALERT" ? kAmber : kRed) : (k == L"source.ip" ? kAmber : kGreen));
                jy += 15.5f;
            }
        }
        ctx.pop_clip();
    }

    // --- Bottom Full Width: Live nftables Counters ---
    ctx.panel_box(pad, y1, w, bot_h, L"nft list table inet filter -a", L"ruleset gen 94812", active_pane_ == 2, 2);
    {
        ctx.push_clip(pad + 2.0f, y1 + 22.0f, w - 4.0f, bot_h - 24.0f);
        float cy = y1 + 23.0f;
        ctx.fill_rect(pad + 2.0f, cy, w - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"HANDLE  CHAIN        ACTION     PACKETS          BYTES            EXPRESSION",
                 ctx.mono_xs, pad + 10.0f, cy, w - 20.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;

        const int scroll = std::clamp(scroll_offset_[2], 0, std::max(0, static_cast<int>(nft_rules_.size()) - 4));
        for (int i = scroll; i < static_cast<int>(nft_rules_.size()); ++i) {
            if (cy + 15.5f > y1 + bot_h - 3.0f) break;
            const auto& r = nft_rules_[static_cast<std::size_t>(i)];
            const bool sel = (selected_row_[2] == i);
            const bool hov = ctx.hovered(pad + 2.0f, cy, w - 4.0f, 15.5f);
            if (sel || hov) ctx.fill_rect(pad + 2.0f, cy, w - 4.0f, 15.5f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((i % 2) == 1) ctx.fill_rect(pad + 2.0f, cy, w - 4.0f, 15.5f, pal.bg_row_alt);
            wchar_t row[240]{};
            std::swprintf(row, std::size(row), L"#%-6d %-12ls %-10ls %-16llu %-16llu %ls",
                          r.handle, r.chain.c_str(), r.action.c_str(),
                          static_cast<unsigned long long>(r.packets),
                          static_cast<unsigned long long>(r.bytes), r.expr.c_str());
            ctx.text(row, ctx.mono_xs, pad + 10.0f, cy, w - 20.0f, 15.5f, sel ? kTextBright : r.col);
            ctx.add_hit(pad + 2.0f, cy, w - 4.0f, 15.5f, HitKind::select_row, 2, i);
            cy += 15.5f;
        }
        ctx.pop_clip();
    }
}

// ==================== 6. NETWORK TOPOLOGY & BGP CORE ROUTING ====================
void LiveSceneSession::render_bgp_topology(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float topo_h = std::floor(h * 0.54f);
    const float bot_h = h - topo_h - pad;
    const float y0 = top + pad;
    const float y1 = y0 + topo_h + pad;

    ctx.panel_box(pad, y0, w, topo_h, L"L3 Topology :: " + std::wstring(e.asn) + L" Spine-Leaf / Transit Mesh (" + e.region + L")", L"BFD 50ms · RPKI ROV", active_pane_ == 0, 0);
    {
        ctx.push_clip(pad + 2.0f, y0 + 22.0f, w - 4.0f, topo_h - 24.0f);
        const float ox = pad + 12.0f;
        const float oy = y0 + 26.0f;
        const float gw = w - 24.0f;
        const float gh = topo_h - 32.0f;

        for (int gx = 1; gx < 14; ++gx) ctx.line(ox + gw * (static_cast<float>(gx) / 14.0f), oy, ox + gw * (static_cast<float>(gx) / 14.0f), oy + gh, pal.border_dim, 1.0f, 0.25f);
        for (int gy = 1; gy < 6; ++gy) ctx.line(ox, oy + gh * (static_cast<float>(gy) / 6.0f), ox + gw, oy + gh * (static_cast<float>(gy) / 6.0f), pal.border_dim, 1.0f, 0.25f);

        struct TopoNode { float nx; float ny; const wchar_t* name; const wchar_t* sub; std::uint32_t col; };
        const std::array<TopoNode, 8> nodes{{
            {0.25f, 0.14f, L"AS174 Cogent",    L"et-0/0/48 · 100GbE", kPurple},
            {0.75f, 0.14f, L"AS3356 Lumen",    L"et-0/0/49 · 100GbE", kPurple},
            {0.30f, 0.42f, L"cr01-core-rtr",   L"lo0 10.255.0.1",     pal.accent_primary},
            {0.70f, 0.42f, L"cr02-core-rtr",   L"lo0 10.255.0.2",     pal.accent_primary},
            {0.50f, 0.64f, L"fw-ha-pair",      L"ae0 Active/Passive", kAmber},
            {0.18f, 0.86f, L"VLAN240 K8s",     L"10.42.0.0/16",       kGreen},
            {0.50f, 0.86f, L"VLAN310 DB/SAN",  L"RDMA RoCEv2",        kCyan},
            {0.82f, 0.86f, L"VLAN400 EdgeDMZ", L"185.44.12.0/24",     kOrange},
        }};
        struct TopoLink { int a; int b; const wchar_t* rate; std::uint32_t col; };
        static constexpr TopoLink kLinks[] = {
            {0, 2, L"4.82G · 0.4ms", kPurple}, {1, 3, L"3.91G · 0.6ms", kPurple},
            {0, 3, L"1.14G · 0.8ms", kTextDim},{1, 2, L"0.92G · 0.7ms", kTextDim},
            {2, 3, L"iBGP 40G ECMP", kSky},    {2, 4, L"25G LACP",      kGreen},
            {3, 4, L"25G LACP",      kGreen},  {4, 5, L"10G VXLAN",     kGreen},
            {4, 6, L"25G RoCEv2",    kCyan},   {4, 7, L"10G DMZ",       kAmber},
        };

        auto pt_of = [&](int idx) -> D2D1_POINT_2F {
            return D2D1::Point2F(ox + nodes[static_cast<std::size_t>(idx)].nx * gw, oy + nodes[static_cast<std::size_t>(idx)].ny * gh);
        };

        for (int i = 0; i < static_cast<int>(std::size(kLinks)); ++i) {
            const auto& lk = kLinks[static_cast<std::size_t>(i)];
            const auto p0 = pt_of(lk.a), p1 = pt_of(lk.b);
            const bool down = (bgp_flapping_ && lk.a == 0);
            const std::uint32_t lcol = down ? kRed : lk.col;
            ctx.line(p0.x, p0.y, p1.x, p1.y, lcol, down ? 1.8f : 1.3f, down ? 0.9f : 0.6f);
            if (!down) {
                const float t = std::fmod(elapsed_ * (0.38f + 0.06f * static_cast<float>(i % 4)) + static_cast<float>(i) * 0.23f, 1.0f);
                ctx.circle(p0.x + (p1.x - p0.x) * t, p0.y + (p1.y - p0.y) * t, 2.2f, lcol);
            }

            const float mx = (p0.x + p1.x) * 0.5f, my = (p0.y + p1.y) * 0.5f;
            ctx.fill_rect(mx - 42.0f, my - 7.0f, 84.0f, 14.0f, pal.bg_void, 0.90f);
            ctx.text(down ? L"BFD DOWN" : lk.rate, ctx.mono_xs, mx - 42.0f, my - 7.0f, 84.0f, 14.0f, lcol, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
            const auto& nd = nodes[static_cast<std::size_t>(i)];
            const auto pt = pt_of(i);
            const float nw = 138.0f, nh = 36.0f;
            const float nx = pt.x - nw * 0.5f, ny = pt.y - nh * 0.5f;
            const bool sel = (selected_node_ % 8 == i);
            const bool hov = ctx.hovered(nx, ny, nw, nh);
            const float ps = pulse_strength(0, -1, i);
            ctx.fill_rect(nx, ny, nw, nh, sel ? pal.bg_row_sel : (hov ? pal.bg_header_active : pal.bg_header));
            if (ps > 0.05f) ctx.fill_rect(nx, ny, nw, nh, pulse_.color, 0.22f * ps);
            ctx.draw_rect(nx, ny, nw, nh, sel ? kTextBright : (hov ? pal.accent_primary : nd.col), (sel || ps > 0.1f) ? 1.6f : 1.0f);
            ctx.fill_rect(nx, ny, 3.0f, nh, (bgp_flapping_ && i == 0) ? kRed : nd.col);
            ctx.text(nd.name, ctx.mono_bold, nx + 8.0f, ny + 2.0f, nw - 12.0f, 16.0f, kTextBright);
            ctx.text((bgp_flapping_ && i == 0) ? L"Active (reconverging)" : nd.sub, ctx.mono_xs, nx + 8.0f, ny + 18.0f, nw - 12.0f, 15.0f, (bgp_flapping_ && i == 0) ? kRed : nd.col);
            ctx.add_hit(nx, ny, nw, nh, HitKind::select_node, i, 0);
        }
        // Role-specific live inspector strip for selected topology node
        const int sn_idx = selected_node_ % 8;
        const auto& snode = nodes[static_cast<std::size_t>(sn_idx)];
        std::wstring insp;
        if (sn_idx == 0) {
            insp = L"Transit Peer: AS174 Cogent (185.44.12.1)  ·  State: " + std::wstring(bgp_flapping_ ? L"ACTIVE (BFD DOWN)" : L"ESTABLISHED") +
                   L"  ·  PfxRcd: 938,412  ·  RTT: 0.42ms  ·  RPKI ROV: 99.4% Valid";
        } else if (sn_idx == 1) {
            insp = L"Transit Peer: AS3356 Lumen (193.201.40.9)  ·  State: ESTABLISHED  ·  PfxRcd: 937,885  ·  RTT: 0.61ms  ·  Hold: 90s";
        } else if (sn_idx == 2 || sn_idx == 3) {
            const float c = 22.0f + static_cast<float>(sn_idx * 4) + std::sin(elapsed_ * 1.4f + static_cast<float>(sn_idx)) * 3.0f;
            wchar_t rb[180]{};
            std::swprintf(rb, std::size(rb), L"Core Router: %ls (%ls)  ·  CPU %.1f%%  ·  ASIC %dC  ·  FIB 938k v4 / 214k v6  ·  0 CRC err  ·  Uptime 214d",
                          snode.name, snode.sub, c, 41 + sn_idx * 2);
            insp = rb;
        } else if (sn_idx == 4) {
            wchar_t fb[180]{};
            std::swprintf(fb, std::size(fb), L"Firewall HA: fw-ha-pair (Active/Standby)  ·  Sessions: %d  ·  CPS: %d/s  ·  StateSync: OK  ·  Drop: 1.4%%",
                          148200 + static_cast<int>(std::sin(elapsed_ * 1.7f) * 2400.0f),
                          4820 + static_cast<int>(std::cos(elapsed_ * 2.1f) * 320.0f));
            insp = fb;
        } else if (sn_idx == 5) {
            insp = L"VLAN240 K8s Workload Fabric  ·  CIDR: 10.42.0.0/16  ·  GW: 10.42.0.1 (VRRP)  ·  VXLAN VNI 10240  ·  Active Pods: 412";
        } else if (sn_idx == 6) {
            insp = L"VLAN310 DB/SAN RDMA Fabric  ·  CIDR: " + std::wstring(e.subnet) + L".31.0/24  ·  MTU: 9000  ·  PFC/ECN: Enabled  ·  RoCEv2 0 pause";
        } else {
            insp = L"VLAN400 Edge DMZ  ·  CIDR: 185.44.12.0/24  ·  Anycast VIP: 185.44.12.53  ·  uRPF: Strict  ·  DDoS Scrubber: Armed";
        }
        ctx.fill_rect(ox, y0 + topo_h - 21.0f, gw, 18.0f, pal.bg_void, 0.92f);
        ctx.text(insp, ctx.mono_xs, ox + 6.0f, y0 + topo_h - 21.0f, gw - 12.0f, 18.0f, (bgp_flapping_ && sn_idx == 0) ? kRed : pal.accent_primary);
        ctx.pop_clip();
    }

    const float lw = std::floor(w * 0.54f);
    const float rw = w - lw - pad;
    ctx.panel_box(pad, y1, lw, bot_h, L"BGP4 / OSPF Routing Information Base (RIB)", bgp_flapping_ ? L"RECONVERGING (AS3356)" : L"938,412 v4 · 214k v6", active_pane_ == 1, 1);
    {
        ctx.push_clip(pad + 2.0f, y1 + 22.0f, lw - 4.0f, bot_h - 24.0f);
        float cy = y1 + 23.0f;
        ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"PREFIX             NEXT-HOP        LOCPRF  MED   RPKI   AS-PATH",
                 ctx.mono_xs, pad + 8.0f, cy, lw - 16.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;
        const std::array<std::wstring, 8> routes{{
            bgp_flapping_ ? L"*> 0.0.0.0/0       193.201.40.9    180     0     VALID  3356 i  [FAILOVER]"
                          : L"*> 0.0.0.0/0       185.44.12.1     200     0     VALID  174 i",
            L"*> 10.42.0.0/16    10.255.0.1      250     10    VALID  i (OSPF E2)",
            L"*> " + std::wstring(e.subnet) + L".31.0/24  10.255.0.2      250     5     VALID  i (ECMP x2)",
            L"*> 185.44.12.0/24  0.0.0.0         300     0     VALID  local (originate)",
            L"*> 193.201.40.0/22 193.201.40.9    180     20    VALID  3356 2914 i",
            bgp_flapping_ ? L"*> 198.51.100.0/24 193.201.40.9    150     40    VALID  3356 13335 i [FAILOVER]"
                          : L"*> 198.51.100.0/24 185.44.12.1     150     40    VALID  174 3356 13335 i",
            L"*> 172.64.0.0/13   193.201.40.9    180     15    VALID  3356 13335 i",
            L"*  203.0.113.0/24  10.254.0.2      100     90    UNK    6939 15169 ?",
        }};
        const int r_scroll = std::clamp(scroll_offset_[1], 0, std::max(0, static_cast<int>(routes.size()) - 4));
        for (int i = r_scroll; i < static_cast<int>(routes.size()); ++i) {
            if (cy + 16.0f > y1 + bot_h - 22.0f) break;
            const bool sel = (selected_row_[1] == i);
            const bool hov = ctx.hovered(pad + 2.0f, cy, lw - 4.0f, 16.0f);
            const float ps = pulse_strength(1, i, -1);
            if (sel || hov) ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((i % 2) == 1) ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, pal.bg_row_alt);
            if (ps > 0.05f) ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, pulse_.color, 0.22f * ps);
            const bool failed_over = bgp_flapping_ && (i == 0 || i == 5);
            ctx.text(routes[static_cast<std::size_t>(i)], ctx.mono_xs, pad + 8.0f, cy, lw - 16.0f, 16.0f,
                     failed_over ? kAmber : (i == 7 ? kAmber : (sel ? kTextBright : kGreen)));
            ctx.add_hit(pad + 2.0f, cy, lw - 4.0f, 16.0f, HitKind::select_row, 1, i);
            cy += 16.0f;
        }
        const int sr = std::clamp(selected_row_[1], 0, static_cast<int>(routes.size()) - 1);
        ctx.fill_rect(pad + 2.0f, y1 + bot_h - 20.0f, lw - 4.0f, 18.0f, pal.bg_void);
        ctx.text(L"ROA: " + std::wstring(sr == 7 ? L"NotFound (soft-accept)" : L"Valid (vrp_asn match)") +
                 L" · Community: " + std::wstring(e.asn).substr(2) + L":1000 " + std::wstring(e.asn).substr(2) + L":240 · Origin: IGP",
                 ctx.mono_xs, pad + 8.0f, y1 + bot_h - 20.0f, lw - 16.0f, 18.0f, kTextMuted);
        ctx.pop_clip();
    }

    const float rx = pad + lw + pad;
    ctx.panel_box(rx, y1, rw, bot_h, L"vtysh :: cr01-core-rtr (" + std::wstring(e.asn) + L")", L"FRRouting 10.1", active_pane_ == 2, 2);
    {
        ctx.push_clip(rx + 2.0f, y1 + 22.0f, rw - 4.0f, bot_h - 24.0f);
        const int max_lines = std::max(1, static_cast<int>((bot_h - 30.0f) / 14.5f));
        const int total = static_cast<int>(cli_history_.size());
        const int end_i = std::max(0, total - std::clamp(scroll_offset_[2], 0, std::max(0, total - max_lines)));
        const int start_i = std::max(0, end_i - max_lines);
        float cy = y1 + 25.0f;
        for (int i = start_i; i < end_i; ++i) {
            const auto& line_str = cli_history_[static_cast<std::size_t>(i)];
            const bool is_cmd = line_str.find(L"> ") != std::wstring::npos || line_str.find(L"# ") != std::wstring::npos;
            ctx.text(line_str, ctx.mono_xs, rx + 8.0f, cy, rw - 16.0f, 14.5f, is_cmd ? pal.accent_primary : kTextNormal);
            cy += 14.5f;
        }
        ctx.pop_clip();
    }
}

// ==================== 7. POSTGRESQL / PATRONI & KAFKA CLUSTER OPS ====================
void LiveSceneSession::render_postgres_kafka(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float top_h = std::floor(h * 0.45f);
    const float bot_h = h - top_h - pad;
    const float lw = std::floor(w * 0.56f);
    const float rw = w - lw - pad;
    const float y0 = top + pad;
    const float y1 = y0 + top_h + pad;

    ctx.panel_box(pad, y0, lw, top_h, L"PostgreSQL 16.4 (Patroni HA) :: Streaming WAL Replication", L"timeline=4 · sync", active_pane_ == 0, 0);
    {
        ctx.push_clip(pad + 2.0f, y0 + 22.0f, lw - 4.0f, top_h - 24.0f);
        const float px = pad + 12.0f;
        const float pw = lw - 24.0f;
        const float ny = y0 + 30.0f;

        ctx.fill_rect(px, ny + 18.0f, 184.0f, 62.0f, kGreenSoft);
        ctx.draw_rect(px, ny + 18.0f, 184.0f, 62.0f, kGreen, 1.3f);
        ctx.pill(px + 7.0f, ny + 24.0f, 62.0f, 15.0f, L"PRIMARY", pal.bg_void, kGreen, 0.5f);
        ctx.text(L"pg16-node-01", ctx.mono_bold, px + 74.0f, ny + 24.0f, 104.0f, 15.0f, kTextBright);
        ctx.text(L"LSN: " + format_lsn(wal_lsn_), ctx.mono_xs, px + 9.0f, ny + 44.0f, 166.0f, 15.0f, kCyan);
        ctx.text(L"Conn 184/500 · Hit 99.84%", ctx.mono_xs, px + 9.0f, ny + 60.0f, 166.0f, 15.0f, kTextNormal);

        const float rx_node = px + std::min(280.0f, pw - 210.0f);
        const float pulse = std::fmod(elapsed_ * 0.85f, 1.0f);
        auto draw_wal = [&](float y_end, std::uint32_t col) {
            const float x_s = px + 184.0f, y_s = ny + 49.0f;
            ctx.line(x_s, y_s, rx_node, y_end, col, 1.4f, 0.7f);
            ctx.circle(x_s + (rx_node - x_s) * pulse, y_s + (y_end - y_s) * pulse, 2.6f, col);
        };
        draw_wal(ny + 22.0f, pal.accent_primary);
        draw_wal(ny + 80.0f, kAmber);

        ctx.fill_rect(rx_node, ny, 206.0f, 46.0f, kBlueSoft);
        ctx.draw_rect(rx_node, ny, 206.0f, 46.0f, pal.accent_primary, 1.2f);
        ctx.text(L"pg16-node-02  [SYNC]", ctx.mono_bold, rx_node + 8.0f, ny + 4.0f, 190.0f, 15.0f, pal.accent_primary);
        const std::uint64_t sync_lag = wal_lag_bytes_ / 4;
        ctx.text(L"LSN " + format_lsn(wal_lsn_ - sync_lag) + L" · -" + std::to_wstring(sync_lag) + L" B", ctx.mono_xs, rx_node + 8.0f, ny + 24.0f, 190.0f, 15.0f, kTextNormal);

        ctx.fill_rect(rx_node, ny + 58.0f, 206.0f, 46.0f, kAmberSoft);
        ctx.draw_rect(rx_node, ny + 58.0f, 206.0f, 46.0f, kAmber, 1.2f);
        ctx.text(L"pg16-dr-03  [ASYNC DR]", ctx.mono_bold, rx_node + 8.0f, ny + 62.0f, 190.0f, 15.0f, kAmber);
        ctx.text(L"LSN " + format_lsn(wal_lsn_ - wal_lag_bytes_) + L" · -" + std::to_wstring(wal_lag_bytes_) + L" B", ctx.mono_xs, rx_node + 8.0f, ny + 82.0f, 190.0f, 15.0f, kTextNormal);

        const float ty = ny + 114.0f;
        const float th = y0 + top_h - ty - 6.0f;
        if (th > 36.0f) {
            ctx.draw_series(px, ty, pw, th, series_iops_, 100.0f, kGreen, 1.4f, true, true, L"k");
        }
        ctx.pop_clip();
    }

    const float rx = pad + lw + pad;
    ctx.panel_box(rx, y0, rw, top_h, L"Apache Kafka 3.8 (KRaft) :: Consumer Group Lag", L"6 brokers · ISR 3/3", active_pane_ == 1, 1);
    {
        ctx.push_clip(rx + 2.0f, y0 + 22.0f, rw - 4.0f, top_h - 24.0f);
        const float px = rx + 10.0f, pw = rw - 20.0f;
        float cy = y0 + 27.0f;
        ctx.text(L"topic=settlement.events.v3  group=risk-engine-cg  (" + std::wstring(e.cluster) + L")", ctx.mono_bold, px, cy, pw, 15.0f, kCyan);
        cy += 19.0f;
        for (int p = 0; p < 8; ++p) {
            if (cy + 18.0f > y0 + top_h - 24.0f) break;
            const bool sel = (selected_row_[1] % 8 == p);
            const bool hov = ctx.hovered(rx + 2.0f, cy, rw - 4.0f, 17.5f);
            if (sel || hov) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 17.5f, sel ? pal.bg_row_sel : pal.bg_header);
            const float lag = kafka_lags_[static_cast<std::size_t>(p)];
            const std::uint32_t col = lag > 1000.0f ? kRed : (lag > 450.0f ? kAmber : kGreen);
            wchar_t plbl[36]{}, lval[28]{};
            std::swprintf(plbl, std::size(plbl), L"P-%02d (brk-%d)", p, (p % 6) + 1);
            std::swprintf(lval, std::size(lval), L"%5.0f msg", lag);
            ctx.text(plbl, ctx.mono_xs, px, cy, 88.0f, 16.0f, sel ? kTextBright : kTextNormal);
            ctx.meter_bar(px + 92.0f, cy + 4.0f, std::max(40.0f, pw - 172.0f), 7.0f, lag / 1800.0f, col);
            ctx.text(lval, ctx.mono_xs, px + pw - 74.0f, cy, 74.0f, 16.0f, col, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
            ctx.add_hit(rx + 2.0f, cy, rw - 4.0f, 17.5f, HitKind::select_row, 1, p);
            cy += 18.5f;
        }
        const int sp_idx = selected_row_[1] % 8;
        wchar_t kfoot[140]{};
        std::swprintf(kfoot, std::size(kfoot), L"P-%02d leader=brk-%d  ISR=[%d,%d,%d]  LEO=%llu  rate=%.1fk/s",
                      sp_idx, (sp_idx % 6) + 1, (sp_idx % 6) + 1, ((sp_idx + 1) % 6) + 1, ((sp_idx + 2) % 6) + 1,
                      static_cast<unsigned long long>(48192000ULL + static_cast<std::uint64_t>(sp_idx) * 184210ULL + tick_count_ * 37ULL),
                      14.2f + static_cast<float>(sp_idx) * 1.1f);
        ctx.fill_rect(rx + 2.0f, y0 + top_h - 21.0f, rw - 4.0f, 19.0f, pal.bg_void);
        ctx.text(kfoot, ctx.mono_xs, px, y0 + top_h - 21.0f, pw, 19.0f, kTextMuted);
        ctx.pop_clip();
    }

    ctx.panel_box(pad, y1, lw, bot_h, L"pg_stat_activity :: Active Backends", std::to_wstring(sql_queries_.size()) + L" active · 0 blocked", active_pane_ == 2, 2);
    {
        ctx.push_clip(pad + 2.0f, y1 + 22.0f, lw - 4.0f, bot_h - 24.0f);
        float cy = y1 + 23.0f;
        ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"PID     USER       STATE    WAIT_EVENT           MS      QUERY", ctx.mono_xs, pad + 8.0f, cy, lw - 16.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;
        const int q_scroll = std::clamp(scroll_offset_[2], 0, std::max(0, static_cast<int>(sql_queries_.size()) - 3));
        for (int i = q_scroll; i < static_cast<int>(sql_queries_.size()); ++i) {
            if (cy + 16.5f > y1 + bot_h - 3.0f) break;
            const auto& q = sql_queries_[static_cast<std::size_t>(i)];
            const bool sel = (selected_row_[2] == i);
            const bool hov = ctx.hovered(pad + 2.0f, cy, lw - 4.0f, 16.5f);
            const float ps = pulse_strength(2, i, -1);
            ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.5f,
                          sel ? pal.bg_row_sel : (hov ? pal.bg_header : ((i % 2) == 1 ? pal.bg_row_alt : pal.bg_panel)));
            if (ps > 0.05f) ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.5f, pulse_.color, 0.22f * ps);
            const float live_ms = q.ms + std::abs(std::sin(elapsed_ * 1.9f + static_cast<float>(i))) * 5.2f;
            wchar_t row[240]{};
            std::swprintf(row, std::size(row), L"%-7d %-10ls %-8ls %-20ls %6.1f  %ls",
                          q.pid, q.user.c_str(), q.state.c_str(), q.wait.c_str(), live_ms, q.query.c_str());
            ctx.text(row, ctx.mono_xs, pad + 8.0f, cy, lw - 16.0f, 16.5f, sel ? kTextBright : (live_ms > 80.0f ? kAmber : kTextNormal));
            ctx.add_hit(pad + 2.0f, cy, lw - 4.0f, 16.5f, HitKind::select_row, 2, i);
            cy += 16.5f;
        }
        ctx.pop_clip();
    }

    if (!sql_queries_.empty()) {
        const int sq = std::clamp(selected_row_[2], 0, static_cast<int>(sql_queries_.size()) - 1);
        const auto& selq = sql_queries_[static_cast<std::size_t>(sq)];
        const bool is_walsend = selq.query.find(L"START_REPLICATION") != std::wstring::npos;
        const bool is_vac = selq.query.find(L"autovacuum") != std::wstring::npos;
        const bool is_dml = selq.query.find(L"INSERT") != std::wstring::npos || selq.query.find(L"UPDATE") != std::wstring::npos;
        const std::wstring panel_title = is_walsend ? (L"pg_stat_replication :: pid=" + std::to_wstring(selq.pid))
                                       : (is_vac ? (L"pg_stat_progress_vacuum :: pid=" + std::to_wstring(selq.pid))
                                                 : (L"EXPLAIN (ANALYZE, BUFFERS) :: pid=" + std::to_wstring(selq.pid)));
        ctx.panel_box(rx, y1, rw, bot_h, panel_title, is_walsend ? L"streaming" : (is_vac ? L"maintenance" : L"JIT enabled"), active_pane_ == 3, 3);
        ctx.push_clip(rx + 2.0f, y1 + 22.0f, rw - 4.0f, bot_h - 24.0f);
        float cy = y1 + 26.0f;
        ctx.text(selq.query, ctx.mono_bold, rx + 10.0f, cy, rw - 20.0f, 16.0f, pal.accent_primary); cy += 19.0f;
        ctx.text(selq.plan1, ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 16.0f, kCyan); cy += 17.0f;
        ctx.text(selq.plan2, ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 16.0f, kTextNormal); cy += 17.0f;
        if (is_walsend) {
            ctx.text(L"  sent_lsn=" + format_lsn(wal_lsn_) + L"  write_lsn=" + format_lsn(wal_lsn_ - wal_lag_bytes_ / 4) + L"  sync_priority=1",
                     ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 15.0f, kTextMuted); cy += 16.0f;
            ctx.text(L"  flush_lag=0.0008s  replay_lag=0.0014s  state=streaming (SSL TLSv1.3)",
                     ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 15.0f, kTextMuted); cy += 18.0f;
            ctx.text(L"Replication Status: HEALTHY (synchronous_commit=on)", ctx.mono_bold, rx + 10.0f, cy, rw - 20.0f, 16.0f, kGreen);
        } else if (is_vac) {
            ctx.text(L"  heap_blks_total=240000  heap_blks_scanned=184200  heap_blks_vacuumed=181040",
                     ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 15.0f, kTextMuted); cy += 16.0f;
            ctx.text(L"  relfrozenxid_age=142,810,400  wal_generated=48.2 MB  io_throttle=20ms",
                     ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 15.0f, kTextMuted); cy += 18.0f;
            ctx.text(L"Vacuum Phase: scanning heap (76.7% complete · non-blocking)", ctx.mono_bold, rx + 10.0f, cy, rw - 20.0f, 16.0f, kAmber);
        } else if (is_dml) {
            ctx.text(L"  Trigger checks: 0  Lock mode: RowExclusiveLock  HOT updates: enabled",
                     ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 15.0f, kTextMuted); cy += 16.0f;
            ctx.text(L"  Buffers: shared hit=318 dirtied=14 written=0  WAL: records=250 fpi=4",
                     ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 15.0f, kTextMuted); cy += 18.0f;
            wchar_t et[96]{};
            std::swprintf(et, std::size(et), L"Planning Time: 0.142 ms  |  Execution Time: %.2f ms", selq.ms);
            ctx.text(et, ctx.mono_bold, rx + 10.0f, cy, rw - 20.0f, 16.0f, kGreen);
        } else {
            ctx.text(L"  Workers Planned: 4  Workers Launched: 4  Heap Fetches: 128", ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 15.0f, kTextMuted); cy += 16.0f;
            ctx.text(L"  Buffers: shared hit=14820 read=42 dirtied=0  I/O Timings: read=2.814ms", ctx.mono_xs, rx + 10.0f, cy, rw - 20.0f, 15.0f, kTextMuted); cy += 18.0f;
            wchar_t et[96]{};
            std::swprintf(et, std::size(et), L"Planning Time: 0.418 ms  |  Execution Time: %.2f ms", selq.ms);
            ctx.text(et, ctx.mono_bold, rx + 10.0f, cy, rw - 20.0f, 16.0f, kGreen);
        }
        ctx.pop_clip();
    }
}

// ==================== 8. KERNEL PERF FLAMEGRAPH & STRACE ====================
void LiveSceneSession::render_perf_flamegraph(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float flame_h = std::floor(h * 0.56f);
    const float bot_h = h - flame_h - pad;
    const float y0 = top + pad;
    const float y1 = y0 + flame_h + pad;

    const bool zoomed = (flame_zoom_depth_ > 0 || flame_zoom_x0_ > 0.001f || flame_zoom_x1_ < 0.999f);
    const int samples = 44200 + (variant_ % 7) * 1420 + env_idx_ * 310;
    wchar_t smp_badge[32]{};
    std::swprintf(smp_badge, std::size(smp_badge), L"%d,%03d samples", samples / 1000, samples % 1000);
    ctx.panel_box(pad, y0, w, flame_h,
                  L"perf.data :: On-CPU Flame Graph (999 Hz DWARF · Linux 6.8.12-lts)",
                  smp_badge, active_pane_ == 0, 0, zoomed ? 84.0f : 0.0f);
    if (zoomed) {
        ctx.action_btn(pad + w - 80.0f, y0 + 3.0f, 74.0f, 15.0f, L"Reset Zoom", kAmber, HitKind::flame_reset);
    }
    {
        ctx.push_clip(pad + 2.0f, y0 + 22.0f, w - 4.0f, flame_h - 24.0f);
        const float fx = pad + 8.0f;
        const float fw = w - 16.0f;
        const float base_y = y0 + flame_h - 28.0f;
        const float row_h = std::clamp((flame_h - 54.0f) / 6.0f, 20.0f, 34.0f);
        const float span = std::max(0.01f, flame_zoom_x1_ - flame_zoom_x0_);
        std::wstring hovered_sym = L"Function: all (48,920 samples, 100.00%)";

        for (std::size_t i = 0; i < flame_nodes_.size(); ++i) {
            const auto& fn = flame_nodes_[i];
            if (fn.depth < flame_zoom_depth_) continue;
            if (fn.x1 <= flame_zoom_x0_ + 0.0005f || fn.x0 >= flame_zoom_x1_ - 0.0005f) continue;

            const float nx0 = std::clamp((fn.x0 - flame_zoom_x0_) / span, 0.0f, 1.0f);
            const float nx1 = std::clamp((fn.x1 - flame_zoom_x0_) / span, 0.0f, 1.0f);
            const float rx = fx + nx0 * fw;
            const float rw = std::max(2.0f, (nx1 - nx0) * fw - 1.0f);
            const float ry = base_y - static_cast<float>(fn.depth - flame_zoom_depth_) * (row_h + 1.0f);
            if (ry < y0 + 42.0f) continue;

            const bool hov = ctx.hovered(rx, ry, rw, row_h);
            if (hov) hovered_sym = L"Function: " + fn.symbol;
            // Authentic sharp rectangular FlameGraph.pl blocks (no rounded corners)
            ctx.fill_rect(rx, ry, rw, row_h, fn.color, hov ? 1.0f : 0.88f);
            ctx.draw_rect(rx, ry, rw, row_h, hov ? kTextBright : 0x0B0D12u, 1.0f);
            if (rw > 40.0f) {
                ctx.text(fn.symbol, ctx.mono_xs, rx + 4.0f, ry, rw - 8.0f, row_h, 0x0A0C10u);
            }
            ctx.add_hit(rx, ry, rw, row_h, HitKind::flame_zoom, static_cast<int>(i), 0);
        }

        ctx.text(hovered_sym + L"   |   IPC 2.41 · L3 miss 1.82% · csw 42.1k/s",
                 ctx.mono_xs, fx, y0 + 24.0f, fw, 15.0f, kTextNormal);
        ctx.pop_clip();
    }

    const float lw = std::floor(w * 0.62f);
    const float rw = w - lw - pad;
    ctx.panel_box(pad, y1, lw, bot_h, L"strace -f -T -e trace=network,io_uring,futex -p 4182", L"attached · 16 threads", active_pane_ == 1, 1);
    {
        ctx.push_clip(pad + 2.0f, y1 + 22.0f, lw - 4.0f, bot_h - 24.0f);
        const int max_rows = std::max(1, static_cast<int>((bot_h - 28.0f) / 14.5f));
        const int total = static_cast<int>(logs_.size());
        const int end_i = std::max(0, total - std::clamp(scroll_offset_[1], 0, std::max(0, total - max_rows)));
        const int start_i = std::max(0, end_i - max_rows);
        float cy = y1 + 25.0f;
        for (int i = start_i; i < end_i; ++i) {
            const auto& l = logs_[static_cast<std::size_t>(i)];
            ctx.text(l.timestamp, ctx.mono_xs, pad + 8.0f, cy, 82.0f, 14.5f, kTextDim);
            ctx.text(l.unit, ctx.mono_xs, pad + 92.0f, cy, 66.0f, 14.5f, pal.accent_primary);
            ctx.text(l.message, ctx.mono_xs, pad + 160.0f, cy, lw - 168.0f, 14.5f, l.level_color);
            cy += 14.5f;
        }
        ctx.pop_clip();
    }

    const float rx = pad + lw + pad;
    ctx.panel_box(rx, y1, rw, bot_h, L"perf top -G --stdio", L"samples: 48K cycles", active_pane_ == 2, 2);
    {
        ctx.push_clip(rx + 2.0f, y1 + 22.0f, rw - 4.0f, bot_h - 24.0f);
        float cy = y1 + 23.0f;
        ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"OVERHEAD  SHARED OBJ       SYMBOL", ctx.mono_xs, rx + 8.0f, cy, rw - 16.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;
        struct SymRow { float pct; const wchar_t* obj; const wchar_t* sym; std::uint32_t col; };
        static constexpr SymRow kSyms[] = {
            {14.21f, L"libcrypto.so", L"[.] aesni_gcm_encrypt_avx512",     kOrange},
            {11.40f, L"postgres",     L"[.] ExecHashGetHashValue",         kSky},
            {10.14f, L"[kernel]",     L"[k] mlx5e_sq_xmit_wqe",            kRed},
            { 9.82f, L"envoy",        L"[.] hpack_decode_headers",         kGreen},
            { 8.74f, L"libcrypto.so", L"[.] fe25519_mul_asm",              kAmber},
            { 8.12f, L"[kernel]",     L"[k] io_submit_sqes",               kRed},
            { 6.91f, L"postgres",     L"[.] pg_detoast_datum_packed",      kSky},
            { 5.44f, L"[kernel]",     L"[k] nvme_poll_cq",                 kAmber},
            { 4.80f, L"[zfs]",        L"[k] zio_compress_data",            kCyan},
            { 3.92f, L"envoy",        L"[.] epoll_wait",                   kTextNormal},
        };
        for (int i = 0; i < static_cast<int>(std::size(kSyms)); ++i) {
            if (cy + 15.5f > y1 + bot_h - 3.0f) break;
            const auto& s = kSyms[static_cast<std::size_t>(i)];
            const bool sel = (selected_row_[2] == i);
            const bool hov = ctx.hovered(rx + 2.0f, cy, rw - 4.0f, 15.5f);
            if (sel || hov) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 15.5f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((i % 2) == 1) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 15.5f, pal.bg_row_alt);
            const float v = std::max(0.4f, s.pct + std::sin(elapsed_ * 2.1f + static_cast<float>(i)) * 0.6f);
            wchar_t row[160]{};
            std::swprintf(row, std::size(row), L"%6.2f%%   %-15ls  %ls", v, s.obj, s.sym);
            ctx.text(row, ctx.mono_xs, rx + 8.0f, cy, rw - 16.0f, 15.5f, sel ? kTextBright : s.col);
            ctx.add_hit(rx + 2.0f, cy, rw - 4.0f, 15.5f, HitKind::trigger_action, 15, i);
            cy += 15.5f;
        }
        ctx.pop_clip();
    }
}

} // namespace bosskey::win

#include "bosskey/windows/live_sysadmin_scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace bosskey::win {

using namespace live_detail;

// ==================== 9. ARGOCD GITOPS & KUBERNETES MESH ====================
void LiveSceneSession::render_argocd_gitops(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;

    // Authentic ArgoCD application status toolbar
    const float bar_y = top + 2.0f;
    const float bar_h = 26.0f;
    ctx.fill_rect(pad, bar_y, w, bar_h, pal.bg_header);
    ctx.draw_rect(pad, bar_y, w, bar_h, pal.border_dim);

    const std::wstring sync_lbl = argocd_syncing_
        ? (L"SYNCING " + std::to_wstring(static_cast<int>(argocd_sync_pct_)) + L"%")
        : (argocd_rev_ % 2 == 0 ? L"OutOfSync" : L"Synced");
    const std::uint32_t sync_col = argocd_syncing_ ? kCyan : (argocd_rev_ % 2 == 0 ? kAmber : kGreen);
    ctx.pill(pad + 8.0f, bar_y + 5.0f, 76.0f, 16.0f, sync_lbl, sync_col == kGreen ? kGreenSoft : kAmberSoft, sync_col, 0.5f);
    ctx.pill(pad + 90.0f, bar_y + 5.0f, 64.0f, 16.0f, L"Healthy", kGreenSoft, kGreen, 0.5f);

    wchar_t rev_txt[160]{};
    std::swprintf(rev_txt, std::size(rev_txt), L"repo=git@git.%ls:infra/k8s-prod.git  rev=%da9f  target=%ls",
                  e.domain, argocd_rev_, e.cluster);
    ctx.text(rev_txt, ctx.mono_xs, pad + 162.0f, bar_y, w - 420.0f, bar_h, kTextNormal);

    ctx.action_btn(pad + w - 246.0f, bar_y + 4.0f, 58.0f, 18.0f, L"Sync", kGreen, HitKind::trigger_action, 1, 0, argocd_syncing_);
    ctx.action_btn(pad + w - 182.0f, bar_y + 4.0f, 54.0f, 18.0f, L"Diff", pal.accent_primary, HitKind::select_tab, 0, 0, (active_tab_ % 3) == 0);
    ctx.action_btn(pad + w - 122.0f, bar_y + 4.0f, 60.0f, 18.0f, L"YAML", pal.accent_primary, HitKind::select_tab, 1, 0, (active_tab_ % 3) == 1);
    ctx.action_btn(pad + w - 56.0f,  bar_y + 4.0f, 50.0f, 18.0f, L"Evts", pal.accent_primary, HitKind::select_tab, 2, 0, (active_tab_ % 3) == 2);

    const float y0 = bar_y + bar_h + pad;
    const float h = bot - y0 - pad;
    const float lw = std::floor(w * 0.59f);
    const float rw = w - lw - pad;

    // --- Left: Kubernetes Resource Graph ---
    ctx.panel_box(pad, y0, lw, h, L"Resource Tree :: prod-ledger-core (ns: prod-core)", L"24 resources", active_pane_ == 0, 0);
    struct K8sNode { float nx; float ny; const wchar_t* kind; const wchar_t* name; const wchar_t* status; std::uint32_t col; };
    static constexpr K8sNode kTree[] = {
        {0.03f, 0.44f, L"Application",    L"prod-ledger-core",     L"Synced",     kGreen},
        {0.28f, 0.12f, L"VirtualService", L"ledger-istio-vs",      L"Synced",     kGreen},
        {0.28f, 0.34f, L"Service",        L"ledger-grpc-svc",      L"Healthy",    kGreen},
        {0.28f, 0.56f, L"Deployment",     L"ledger-engine",        L"OutOfSync",  kAmber},
        {0.28f, 0.78f, L"StatefulSet",    L"patroni-pg16",         L"Healthy",    kGreen},
        {0.56f, 0.12f, L"Gateway",        L"edge-tls-gw",          L"Healthy",    kCyan},
        {0.56f, 0.34f, L"EndpointSlice",  L"ledger-grpc-9f4k",     L"3 ready",    kGreen},
        {0.56f, 0.56f, L"ReplicaSet",     L"ledger-engine-6b4d9",  L"3/3 ready",  kGreen},
        {0.56f, 0.78f, L"PVC",            L"pgdata-patroni-0",     L"Bound 2Ti",  kCyan},
        {0.80f, 0.42f, L"Pod",            L"ledger-6b4d9-k2l8v",   L"Running",    kGreen},
        {0.80f, 0.58f, L"Pod",            L"ledger-6b4d9-m4p9q",   L"Running",    kGreen},
        {0.80f, 0.74f, L"Pod",            L"patroni-pg16-0",       L"Running",    kGreen},
    };
    static constexpr std::pair<int, int> kEdges[] = {
        {0, 1}, {0, 2}, {0, 3}, {0, 4},
        {1, 5}, {2, 6}, {3, 7}, {4, 8},
        {7, 9}, {7, 10}, {4, 11}
    };
    {
        ctx.push_clip(pad + 2.0f, y0 + 22.0f, lw - 4.0f, h - 24.0f);
        const float ox = pad + 10.0f;
        const float oy = y0 + 30.0f;
        const float gw = lw - 20.0f;
        const float gh = h - 42.0f;
        const float nw = std::clamp(gw * 0.19f, 118.0f, 152.0f);
        const float nh = 46.0f;

        auto rect_of = [&](int idx) -> D2D1_RECT_F {
            const float rx = ox + kTree[idx].nx * (gw - nw);
            const float ry = oy + kTree[idx].ny * (gh - nh);
            return D2D1::RectF(rx, ry, rx + nw, ry + nh);
        };

        // Orthogonal elbow connectors (like real ArgoCD Dagre layout)
        for (const auto& [a, b] : kEdges) {
            const auto ra = rect_of(a), rb = rect_of(b);
            const float x1 = ra.right, y1 = (ra.top + ra.bottom) * 0.5f;
            const float x2 = rb.left,  y2 = (rb.top + rb.bottom) * 0.5f;
            const float xm = (x1 + x2) * 0.5f;
            const std::uint32_t col = argocd_syncing_ ? kCyan : pal.border_dim;
            ctx.line(x1, y1, xm, y1, col, 1.2f);
            ctx.line(xm, y1, xm, y2, col, 1.2f);
            ctx.line(xm, y2, x2, y2, col, 1.2f);
        }

        for (int i = 0; i < static_cast<int>(std::size(kTree)); ++i) {
            const auto& n = kTree[static_cast<std::size_t>(i)];
            const auto r = rect_of(i);
            const bool sel = (selected_node_ % static_cast<int>(std::size(kTree)) == i);
            const bool hov = ctx.hovered(r.left, r.top, nw, nh);
            const float ps = pulse_strength(0, -1, i);
            const bool is_synced_now = (i == 3 && !argocd_syncing_ && argocd_rev_ % 2 == 1);
            const std::uint32_t col = is_synced_now ? kGreen : n.col;
            // Distinct ArgoCD rounded card with circular status badge
            ctx.fill_round(r.left, r.top, nw, nh, 5.0f, sel ? pal.bg_row_sel : (hov ? pal.bg_header_active : pal.bg_header));
            if (ps > 0.05f) ctx.fill_round(r.left, r.top, nw, nh, 5.0f, pulse_.color, 0.22f * ps);
            ctx.draw_round(r.left, r.top, nw, nh, 5.0f, sel ? kTextBright : (hov ? pal.accent_primary : col), (sel || ps > 0.1f) ? 1.6f : 1.0f);
            ctx.circle(r.right - 11.0f, r.top + 11.0f, 4.5f, col, pal.bg_void, 1.0f);
            ctx.text(n.kind, ctx.mono_xs, r.left + 8.0f, r.top + 3.0f, nw - 26.0f, 13.0f, kTextMuted);
            ctx.text(n.name, ctx.mono_bold, r.left + 8.0f, r.top + 16.0f, nw - 14.0f, 14.0f, kTextBright);
            ctx.text(is_synced_now ? L"Synced" : n.status, ctx.mono_xs, r.left + 8.0f, r.top + 30.0f, nw - 14.0f, 13.0f, col);
            ctx.add_hit(r.left, r.top, nw, nh, HitKind::select_node, i, 0);
        }

        if (argocd_syncing_) {
            ctx.meter_bar(ox, y0 + h - 12.0f, gw, 5.0f, argocd_sync_pct_ / 100.0f, kCyan);
        }
        ctx.pop_clip();
    }

    // --- Right: Resource-Specific Live YAML Manifest / Git Diff / Events ---
    const int sn = selected_node_ % static_cast<int>(std::size(kTree));
    const int tab = active_tab_ % 3;
    const float rx = pad + lw + pad;
    const wchar_t* rtitle = (tab == 0) ? L"Live Diff :: Desired vs Live State"
                                       : ((tab == 1) ? L"Live Manifest (YAML)" : L"Kubernetes Resource Events");
    ctx.panel_box(rx, y0, rw, h, std::wstring(rtitle) + L" [" + kTree[sn].name + L"]", kTree[sn].kind, active_pane_ == 1, 1);
    {
        ctx.push_clip(rx + 2.0f, y0 + 22.0f, rw - 4.0f, h - 24.0f);
        float cy = y0 + 26.0f;
        const float px = rx + 10.0f, pw = rw - 20.0f;
        const std::wstring_view skind = kTree[sn].kind;
        if (tab == 0) {
            std::vector<std::wstring> diff_lines;
            if (skind == L"VirtualService" || skind == L"Gateway") {
                diff_lines = {
                    L"--- a/mesh/prod-core/" + std::wstring(kTree[sn].name) + L".yaml",
                    L"+++ b/mesh/prod-core/" + std::wstring(kTree[sn].name) + L".yaml",
                    L"@@ -12,9 +12,11 @@ spec:",
                    L"   hosts: [\"api." + std::wstring(e.domain) + L"\"]",
                    L"   http:",
                    L"     - route:",
                    L"         - destination: { host: ledger-grpc-svc, subset: v4 }",
                    L"-          weight: 90",
                    L"+          weight: 100",
                    L"-      timeout: 3s",
                    L"+      timeout: 1.5s",
                    L"       retries: { attempts: 2, perTryTimeout: 400ms }",
                };
            } else if (skind == L"StatefulSet" || skind == L"PVC") {
                diff_lines = {
                    L"--- a/data-ops/" + std::wstring(kTree[sn].name) + L".yaml",
                    L"+++ b/data-ops/" + std::wstring(kTree[sn].name) + L".yaml",
                    L"@@ -18,8 +18,8 @@ spec:",
                    L"   storageClassName: ceph-rbd-nvme-3x",
                    L"   volumeMode: Filesystem",
                    L"   resources:",
                    L"     requests:",
                    L"-      storage: 1500Gi",
                    L"+      storage: 2048Gi",
                    L"   podManagementPolicy: OrderedReady",
                    L"   # Live state matches Git revision " + std::to_wstring(argocd_rev_) + L"a9f",
                };
            } else if (skind == L"Service" || skind == L"EndpointSlice") {
                diff_lines = {
                    L"--- a/apps/prod-core/" + std::wstring(kTree[sn].name) + L".yaml",
                    L"+++ b/apps/prod-core/" + std::wstring(kTree[sn].name) + L".yaml",
                    L"@@ -8,9 +8,10 @@ spec:",
                    L"   type: ClusterIP",
                    L"   internalTrafficPolicy: Local",
                    L"   ports:",
                    L"     - name: grpc-tls",
                    L"       port: 443",
                    L"       targetPort: 8443",
                    L"-      appProtocol: tcp",
                    L"+      appProtocol: kubernetes.io/h2c",
                };
            } else {
                diff_lines = {
                    L"--- a/apps/prod-core/" + std::wstring(kTree[sn].name) + L".yaml",
                    L"+++ b/apps/prod-core/" + std::wstring(kTree[sn].name) + L".yaml",
                    L"@@ -24,14 +24,16 @@ spec:",
                    L"   replicas: 3",
                    L"   strategy: { type: RollingUpdate, maxUnavailable: 0, maxSurge: 1 }",
                    L"   template:",
                    L"     spec:",
                    L"       containers:",
                    L"         - name: ledger-engine",
                    L"-          image: registry." + std::wstring(e.domain) + L"/prod/ledger:v4.18.1-sha2c19",
                    L"+          image: registry." + std::wstring(e.domain) + L"/prod/ledger:v4.18.2-sha8f9a",
                    L"           resources:",
                    L"             limits:",
                    L"-              cpu: \"2000m\"",
                    L"+              cpu: \"2500m\"",
                    L"               memory: \"4Gi\"",
                    L"           env:",
                    L"             - name: GRPC_MAX_CONCURRENT_STREAMS",
                    L"-              value: \"512\"",
                    L"+              value: \"1024\"",
                    L"             - name: OTEL_EXPORTER_OTLP_ENDPOINT",
                    L"               value: \"http://otel-collector.monitoring:4317\"",
                };
            }
            const int d_scroll = std::clamp(scroll_offset_[1], 0, std::max(0, static_cast<int>(diff_lines.size()) - 6));
            for (int di = d_scroll; di < static_cast<int>(diff_lines.size()); ++di) {
                const auto& ln = diff_lines[static_cast<std::size_t>(di)];
                if (cy + 15.5f > y0 + h - 4.0f) break;
                const wchar_t c0 = ln.empty() ? L' ' : ln[0];
                if (c0 == L'+') ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 15.5f, kGreenSoft, 0.75f);
                else if (c0 == L'-') ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 15.5f, kRedSoft, 0.75f);
                const std::uint32_t col = (c0 == L'+') ? kGreen : ((c0 == L'-') ? kRed : ((c0 == L'@') ? kCyan : kTextNormal));
                ctx.text(ln, ctx.mono_xs, px, cy, pw, 15.5f, col);
                cy += 15.5f;
            }
        } else if (tab == 1) {
            const std::wstring api_ver = (skind == L"Application") ? L"argoproj.io/v1alpha1"
                                       : ((skind == L"VirtualService" || skind == L"Gateway") ? L"networking.istio.io/v1beta1"
                                       : ((skind == L"EndpointSlice") ? L"discovery.k8s.io/v1"
                                       : ((skind == L"Service" || skind == L"PVC" || skind == L"Pod") ? L"v1" : L"apps/v1")));
            const std::wstring spec_k1 = (skind == L"VirtualService") ? L"  gateways[0]:" : ((skind == L"PVC") ? L"  storageClassName:" : ((skind == L"Service") ? L"  clusterIP:" : L"  serviceAccountName:"));
            const std::wstring spec_v1 = (skind == L"VirtualService") ? L"edge-tls-gw" : ((skind == L"PVC") ? L"ceph-rbd-nvme-3x" : ((skind == L"Service") ? (std::wstring(e.subnet) + L".96.44") : L"sa-ledger-mtls"));
            const std::wstring spec_k2 = (skind == L"VirtualService") ? L"  tls.mode:" : ((skind == L"PVC") ? L"  capacity.storage:" : ((skind == L"Service") ? L"  ports[0]:" : L"  securityContext.runAsNonRoot:"));
            const std::wstring spec_v2 = (skind == L"VirtualService") ? L"ISTIO_MUTUAL (TLS 1.3)" : ((skind == L"PVC") ? L"2048Gi (ReadWriteOnce)" : ((skind == L"Service") ? L"443/TCP -> 8443 (h2c)" : L"true (readOnlyRootFs=true)"));
            const std::wstring st_k = (skind == L"PVC") ? L"  phase:" : ((skind == L"Pod") ? L"  podIP:" : L"  health.status:");
            const std::wstring st_v = (skind == L"PVC") ? L"Bound (vol-ceph-4918)" : ((skind == L"Pod") ? (std::wstring(e.subnet) + L".4.88 (Running)") : kTree[sn].status);
            const std::array<std::pair<std::wstring, std::wstring>, 14> yaml{{
                {L"apiVersion:", api_ver},
                {L"kind:", kTree[sn].kind},
                {L"metadata:", L""},
                {L"  name:", kTree[sn].name},
                {L"  namespace:", L"prod-core"},
                {L"  resourceVersion:", std::to_wstring(948120400 + sn * 41)},
                {L"  annotations:", L""},
                {L"    argocd.argoproj.io/tracking-id:", L"prod-ledger-core:" + std::wstring(kTree[sn].kind)},
                {L"spec:", L""},
                {spec_k1, spec_v1},
                {spec_k2, spec_v2},
                {L"status:", L""},
                {L"  observedGeneration:", std::to_wstring(12 + sn * 3)},
                {st_k, st_v},
            }};
            for (const auto& [k, v] : yaml) {
                if (cy + 15.5f > y0 + h - 4.0f) break;
                ctx.text(k, ctx.mono_xs, px, cy, 210.0f, 15.5f, pal.accent_primary);
                ctx.text(v, ctx.mono_xs, px + 212.0f, cy, pw - 212.0f, 15.5f, kGreen);
                cy += 15.5f;
            }
        } else {
            const int max_rows = std::max(1, static_cast<int>((h - 32.0f) / 15.5f));
            const int total = static_cast<int>(logs_.size());
            const int end_i = std::max(0, total - std::clamp(scroll_offset_[1], 0, std::max(0, total - max_rows)));
            const int start_i = std::max(0, end_i - max_rows);
            for (int i = start_i; i < end_i; ++i) {
                const auto& l = logs_[static_cast<std::size_t>(i)];
                ctx.text(l.timestamp + L"  " + l.unit + L"  " + l.message, ctx.mono_xs, px, cy, pw, 15.5f, l.level_color);
                cy += 15.5f;
            }
        }
        ctx.pop_clip();
    }
}

// ==================== 10. CEPH CRUSH MAP & NVME-OF SAN ====================
void LiveSceneSession::render_ceph_nvme_san(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float top_h = std::floor(h * 0.56f);
    const float bot_h = h - top_h - pad;
    const float lw = std::floor(w * 0.60f);
    const float rw = w - lw - pad;
    const float y0 = top + pad;
    const float y1 = y0 + top_h + pad;

    // --- Top Left: 24 NVMe OSD CRUSH Matrix (4 Racks x 6 NVMe Bays) ---
    ctx.panel_box(pad, y0, lw, top_h, L"Ceph CRUSH Map :: 24 NVMe OSDs across 4 Failure Domains (" + std::wstring(e.cluster) + L")", L"HEALTH_OK · 512 PGs", active_pane_ == 0, 0, 90.0f);
    ctx.action_btn(pad + lw - 86.0f, y0 + 3.0f, 80.0f, 15.0f, L"Deep-Scrub", pal.accent_primary, HitKind::trigger_action, 4);
    {
        const float ox = pad + 10.0f, oy = y0 + 28.0f;
        const float gw = lw - 20.0f, gh = top_h - 36.0f;
        const float rack_w = (gw - 18.0f) / 4.0f;
        const float bay_h = (gh - 24.0f) / 6.0f;
        for (int rack = 0; rack < 4; ++rack) {
            const float rx = ox + static_cast<float>(rack) * (rack_w + 6.0f);
            ctx.fill_rect(rx, oy, rack_w, 18.0f, pal.bg_header);
            ctx.draw_rect(rx, oy, rack_w, gh, pal.border_dim);
            wchar_t rlbl[32]{};
            std::swprintf(rlbl, std::size(rlbl), L"rack-a%d (host-%02d)", rack + 1, rack + 1);
            ctx.text(rlbl, ctx.mono_bold, rx + 6.0f, oy, rack_w - 12.0f, 18.0f, pal.accent_primary);

            for (int bay = 0; bay < 6; ++bay) {
                const int osd = rack * 6 + bay;
                const float by = oy + 21.0f + static_cast<float>(bay) * bay_h;
                const float temp = osd_temps_[static_cast<std::size_t>(osd)];
                const float iops = osd_iops_[static_cast<std::size_t>(osd)];
                const std::uint32_t col = temp > 55.0f ? kAmber : kGreen;
                const bool sel = (selected_node_ % 24 == osd);
                const bool hov = ctx.hovered(rx + 4.0f, by, rack_w - 8.0f, bay_h - 4.0f);
                const float ps = pulse_strength(0, -1, osd);
                ctx.fill_rect(rx + 4.0f, by, rack_w - 8.0f, bay_h - 4.0f, sel ? pal.bg_row_sel : (hov ? pal.bg_header_active : pal.bg_void));
                if (ps > 0.05f) ctx.fill_rect(rx + 4.0f, by, rack_w - 8.0f, bay_h - 4.0f, pulse_.color, 0.24f * ps);
                ctx.draw_rect(rx + 4.0f, by, rack_w - 8.0f, bay_h - 4.0f, sel ? kTextBright : (hov ? pal.accent_primary : col), (sel || ps > 0.1f) ? 1.5f : 1.0f, (sel || hov) ? 1.0f : 0.65f);
                ctx.fill_rect(rx + 4.0f, by, 3.0f, bay_h - 4.0f, col);
                wchar_t ol[48]{}, om[48]{};
                std::swprintf(ol, std::size(ol), L"osd.%-2d  /dev/nvme%dn1", osd, bay);
                std::swprintf(om, std::size(om), L"%.0fC  %.1fk IOPS  up+in", temp, iops);
                ctx.text(ol, ctx.mono_bold, rx + 11.0f, by + 2.0f, rack_w - 18.0f, 14.0f, kTextBright);
                ctx.text(om, ctx.mono_xs, rx + 11.0f, by + 16.0f, rack_w - 18.0f, 13.0f, col);
                ctx.add_hit(rx + 4.0f, by, rack_w - 8.0f, bay_h - 4.0f, HitKind::select_node, osd, 0);
            }
        }
    }

    // --- Top Right: smartctl / nvme smart-log Inspector (per-OSD unique SMART data) ---
    const int sosd = selected_node_ % 24;
    const float rx = pad + lw + pad;
    ctx.panel_box(rx, y0, rw, top_h, L"nvme smart-log :: osd." + std::to_wstring(sosd) + L" (/dev/nvme" + std::to_wstring(sosd % 6) + L"n1)", L"PCIe Gen4 x4", active_pane_ == 1, 1);
    {
        ctx.push_clip(rx + 2.0f, y0 + 22.0f, rw - 4.0f, top_h - 24.0f);
        const float px = rx + 10.0f, pw = rw - 20.0f;
        float cy = y0 + 27.0f;
        const int read_tb = 68 + ((sosd * 17 + variant_ * 5) % 124);
        const int writ_tb = 38 + ((sosd * 13 + variant_ * 3) % 86);
        const int poh = 8420 + ((sosd * 431 + variant_ * 119) % 10800);
        const int pgs_on = 58 + (sosd * 7) % 15;
        wchar_t t_str[48]{}, iops_str[48]{}, wear_str[40]{}, ser_str[48]{}, rd_str[48]{}, wr_str[48]{}, poh_str[32]{}, pg_str[48]{};
        std::swprintf(t_str, std::size(t_str), L"%.1f C (Warning: 72 C)", osd_temps_[static_cast<std::size_t>(sosd)]);
        std::swprintf(iops_str, std::size(iops_str), L"%.1fk ops/s (lat %.2fms)", osd_iops_[static_cast<std::size_t>(sosd)], 0.18f + (sosd % 5) * 0.03f);
        std::swprintf(wear_str, std::size(wear_str), L"%d%% (Spare: 100%%)", 1 + (writ_tb / 18));
        std::swprintf(ser_str, std::size(ser_str), L"234844A%02X%02X9B", (sosd + 11) * 7 % 256, (sosd + 3) * 19 % 256);
        std::swprintf(rd_str, std::size(rd_str), L"%d,%03d,411 [%d.%d TB]", read_tb * 2, (sosd * 137) % 999, read_tb, sosd % 10);
        std::swprintf(wr_str, std::size(wr_str), L"%d,%03d,882 [%d.%d TB]", writ_tb * 2, (sosd * 211) % 999, writ_tb, (sosd * 3) % 10);
        std::swprintf(poh_str, std::size(poh_str), L"%d,%03d hrs", poh / 1000, poh % 1000);
        std::swprintf(pg_str, std::size(pg_str), L"%d active+clean (weight 3.49)", pgs_on);
        const std::array<std::pair<const wchar_t*, std::wstring>, 13> smart{{
            {L"Model Number",          L"Micron_7450_MTFDKCC3T8TFR (3.84 TB)"},
            {L"Serial / Firmware",     std::wstring(ser_str) + L" · E2MU200"},
            {L"CRUSH Location",        L"root=default rack=rack-a" + std::to_wstring(sosd / 6 + 1) + L" host=osd-0" + std::to_wstring(sosd / 6 + 1)},
            {L"Temperature",           t_str},
            {L"Live Queue IOPS",       iops_str},
            {L"Percentage Used",       wear_str},
            {L"Data Units Read",       rd_str},
            {L"Data Units Written",    wr_str},
            {L"Power On Hours",        poh_str},
            {L"Media & Data Errors",   L"0"},
            {L"PGs on OSD",            pg_str},
            {L"Scrub Status",          L"deep-scrub " + std::to_wstring(static_cast<int>(zfs_scrub_pct_)) + L"%"},
            {L"NVMe-oF Target",        L"nqn.2026-01.corp.san:rdma-rocev2-p" + std::to_wstring(sosd / 6 + 1)},
        }};
        for (const auto& [k, v] : smart) {
            if (cy + 16.5f > y0 + top_h - 4.0f) break;
            ctx.text(k, ctx.mono_xs, px, cy, 146.0f, 16.5f, kTextMuted);
            ctx.text(v, ctx.mono_xs, px + 148.0f, cy, pw - 148.0f, 16.5f,
                     std::wstring_view(k) == L"Temperature" && osd_temps_[static_cast<std::size_t>(sosd)] > 55.0f ? kAmber : kTextBright);
            cy += 16.5f;
        }
        ctx.pop_clip();
    }

    // --- Bottom Left: SAN Read vs Write IOPS Graph (no more nonsensical CPU series!) ---
    ctx.panel_box(pad, y1, lw, bot_h, L"Cluster Read / Write IOPS (kIOPS · Cyan=Rd, Green=Wr)", L"RDMA 25GbE RoCEv2", active_pane_ == 2, 2);
    std::vector<float> write_iops;
    write_iops.reserve(series_iops_.size());
    for (std::size_t i = 0; i < series_iops_.size(); ++i) {
        const float wv = series_iops_[i] * (0.42f + 0.12f * std::sin(static_cast<float>(i) * 0.25f));
        write_iops.push_back(std::clamp(wv, 4.0f, 95.0f));
    }
    ctx.draw_series(pad + 8.0f, y1 + 26.0f, lw - 16.0f, bot_h - 32.0f, series_iops_, 100.0f, kCyan, 1.5f, true, true, L"k");
    ctx.draw_series(pad + 42.0f, y1 + 26.0f, lw - 50.0f, bot_h - 46.0f, write_iops, 100.0f, kGreen, 1.3f, false, false);

    // --- Bottom Right: Ceph Pool Table (clickable + live IOPS jitter) ---
    ctx.panel_box(rx, y1, rw, bot_h, L"ceph osd pool stats / df", L"5 pools · rep 3x", active_pane_ == 3, 3);
    {
        ctx.push_clip(rx + 2.0f, y1 + 22.0f, rw - 4.0f, bot_h - 24.0f);
        float cy = y1 + 23.0f;
        ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"POOL              PGs  RULE     USED      %USED  CLIENT IO", ctx.mono_xs, rx + 8.0f, cy, rw - 16.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;
        struct PoolRow { const wchar_t* name; int pgs; const wchar_t* rule; const wchar_t* used; const wchar_t* pct; float base_k; };
        static constexpr PoolRow kPools[] = {
            {L"rbd-prod-k8s",    256, L"nvme_3x", L"14.2 TiB", L"56.1%", 31.4f},
            {L"pg16-wal-nvme",   128, L"nvme_3x", L" 4.8 TiB", L"41.2%", 14.8f},
            {L"cephfs-data",      64, L"ec_4_2",  L" 5.4 TiB", L"48.0%",  4.1f},
            {L"cephfs-metadata",  32, L"nvme_3x", L" 118 GiB", L" 8.4%",  2.2f},
            {L"rgw-s3-index",     32, L"nvme_3x", L" 412 GiB", L"14.6%",  1.9f},
        };
        for (int i = 0; i < static_cast<int>(std::size(kPools)); ++i) {
            if (cy + 17.0f > y1 + bot_h - 3.0f) break;
            const auto& pl = kPools[static_cast<std::size_t>(i)];
            const bool sel = (selected_row_[3] == i);
            const bool hov = ctx.hovered(rx + 2.0f, cy, rw - 4.0f, 17.0f);
            if (sel || hov) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 17.0f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((i % 2) == 1) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 17.0f, pal.bg_row_alt);
            const float live_k = std::max(0.4f, pl.base_k + std::sin(elapsed_ * 1.6f + static_cast<float>(i) * 1.3f) * (pl.base_k * 0.12f));
            wchar_t row[160]{};
            std::swprintf(row, std::size(row), L"%-17ls %3d  %-8ls %8ls  %5ls  %4.1fk op/s",
                          pl.name, pl.pgs, pl.rule, pl.used, pl.pct, live_k);
            ctx.text(row, ctx.mono_xs, rx + 8.0f, cy, rw - 16.0f, 17.0f, sel ? kTextBright : (i == 0 ? kCyan : kTextNormal));
            ctx.add_hit(rx + 2.0f, cy, rw - 4.0f, 17.0f, HitKind::select_row, 3, i);
            cy += 17.0f;
        }
        ctx.pop_clip();
    }
}

// ==================== 11. ANYCAST DNS / GSLB & DNSSEC CONTROL ====================
void LiveSceneSession::render_dns_anycast(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float top_h = std::floor(h * 0.44f);
    const float bot_h = h - top_h - pad;
    const float y0 = top + pad;
    const float y1 = y0 + top_h + pad;

    // --- Top: 8 Global Anycast Edge PoP Nodes ---
    ctx.panel_box(pad, y0, w, top_h, L"Global Anycast DNS / GSLB Edge Fleet :: VIP 185.44.12.53/32 (" + std::wstring(e.asn) + L")", L"DNSSEC ECDSAP256", active_pane_ == 0, 0, 96.0f);
    ctx.action_btn(pad + w - 92.0f, y0 + 3.0f, 86.0f, 15.0f, L"Reload Zone", pal.accent_primary, HitKind::trigger_action, 5);
    struct PopSpec { const wchar_t* code; const wchar_t* city; const wchar_t* vip; const wchar_t* tag; };
    static constexpr PopSpec kPops[8] = {
        {L"FRA1", L"Frankfurt DE",  L"185.44.12.53",  L"fra1-pop"},
        {L"AMS2", L"Amsterdam NL",  L"185.44.12.53",  L"ams2-pop"},
        {L"LON1", L"London UK",     L"185.44.12.53",  L"lon1-pop"},
        {L"WAW1", L"Warsaw PL",     L"185.44.12.53",  L"waw1-pop"},
        {L"IAD2", L"Ashburn US",    L"198.51.100.53", L"iad2-pop"},
        {L"NYC3", L"New York US",   L"198.51.100.53", L"ord1-pop"},
        {L"SIN1", L"Singapore SG",  L"203.0.113.53",  L"sin1-pop"},
        {L"NRT1", L"Tokyo JP",      L"203.0.113.53",  L"nrt1-pop"},
    };
    const int spop = selected_node_ % 8;
    {
        const float ox = pad + 10.0f, oy = y0 + 28.0f;
        const float gw = w - 20.0f, gh = top_h - 36.0f;
        const float cw = (gw - 21.0f) / 4.0f;
        const float ch = (gh - 8.0f) * 0.5f;
        const int rrl_pop = (variant_ + 5) % 8;

        for (int i = 0; i < 8; ++i) {
            const float cx = ox + static_cast<float>(i % 4) * (cw + 7.0f);
            const float cy = oy + static_cast<float>(i / 4) * (ch + 8.0f);
            const float qps = dns_qps_[static_cast<std::size_t>(i)];
            const float rtt = dns_rtts_[static_cast<std::size_t>(i)];
            const bool sel = (spop == i);
            const bool hov = ctx.hovered(cx, cy, cw, ch);
            const float ps = pulse_strength(0, -1, i);
            const bool rrl = (i == rrl_pop || rtt > 18.0f);
            ctx.fill_rect(cx, cy, cw, ch, sel ? pal.bg_row_sel : (hov ? pal.bg_header_active : pal.bg_void));
            if (ps > 0.05f) ctx.fill_rect(cx, cy, cw, ch, pulse_.color, 0.22f * ps);
            ctx.draw_rect(cx, cy, cw, ch, sel ? kTextBright : (hov ? pal.accent_primary : pal.border_dim), (sel || ps > 0.1f) ? 1.5f : 1.0f);
            ctx.fill_rect(cx, cy, 3.0f, ch, rrl ? kAmber : kGreen);
            ctx.text(std::wstring(kPops[i].code) + L" · " + kPops[i].city, ctx.mono_bold, cx + 9.0f, cy + 4.0f, cw - 82.0f, 16.0f, kTextBright);
            ctx.pill(cx + cw - 72.0f, cy + 4.0f, 66.0f, 15.0f, rrl ? L"RRL SLIP" : L"BGP UP", rrl ? kAmberSoft : kGreenSoft, rrl ? kAmber : kGreen, 0.4f);
            wchar_t s1[80]{}, s2[80]{};
            std::swprintf(s1, std::size(s1), L"QPS: %.1fk/s   RTT: %.2fms   Cache: 98.%d%%", qps, rtt, 2 + (i % 7));
            std::swprintf(s2, std::size(s2), L"Anycast %ls  ·  DoT/DoH3 active", kPops[i].vip);
            ctx.text(s1, ctx.mono_xs, cx + 9.0f, cy + 23.0f, cw - 16.0f, 15.0f, pal.accent_primary);
            ctx.text(s2, ctx.mono_xs, cx + 9.0f, cy + 39.0f, cw - 16.0f, 14.0f, kTextMuted);
            ctx.meter_bar(cx + 9.0f, cy + ch - 11.0f, cw - 18.0f, 5.0f, qps / 100.0f, rrl ? kAmber : kCyan);
            ctx.add_hit(cx, cy, cw, ch, HitKind::select_node, i, 0);
        }
    }

    // --- Bottom Left: DNSSEC Authoritative Zone Records (live incrementing serial) ---
    const float lw = std::floor(w * 0.54f);
    const float rw = w - lw - pad;
    const std::wstring ser_s = std::to_wstring(dns_zone_serial_);
    ctx.panel_box(pad, y1, lw, bot_h, L"Zone :: " + std::wstring(e.domain) + L" (Serial " + ser_s + L" · NSEC3)", L"PowerDNS Auth 4.9", active_pane_ == 1, 1);
    {
        ctx.push_clip(pad + 2.0f, y1 + 22.0f, lw - 4.0f, bot_h - 24.0f);
        float cy = y1 + 23.0f;
        ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"NAME                      TTL   TYPE   RDATA", ctx.mono_xs, pad + 8.0f, cy, lw - 16.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;
        const std::array<std::wstring, 10> recs{{
            L"@                         3600  SOA    ns1." + std::wstring(e.domain) + L". hostmaster " + ser_s + L" 900 300",
            L"@                         3600  NS     ns1." + std::wstring(e.domain) + L". / ns2." + e.domain + L".",
            L"api                       60    A      185.44.12.53  (GSLB weighted geo-fra)",
            L"api                       60    AAAA   2a01:4f8:c010:240::53",
            L"api                       300   HTTPS  1 . alpn=\"h3,h2\" ipv4hint=185.44.12.53",
            L"_grpc._tcp.ledger         60    SRV    10 50 443 ledger-gw." + std::wstring(e.domain) + L".",
            L"@                         3600  CAA    0 issue \"letsencrypt.org; validationmethods=dns-01\"",
            L"_443._tcp.api             3600  TLSA   3 1 1 8f4a21c9b012e44108a9f77c20194e8b",
            L"@                         3600  DNSKEY 257 3 13 mdsswUyr3DPW132mOi8V9xESWE8jTo0dxCjjnopKl+GqJxp",
            L"api                       60    RRSIG  A 13 3 60 20261223120000 20261209110000 41920",
        }};
        const int rec_scroll = std::clamp(scroll_offset_[1], 0, std::max(0, static_cast<int>(recs.size()) - 5));
        for (int i = rec_scroll; i < static_cast<int>(recs.size()); ++i) {
            if (cy + 16.0f > y1 + bot_h - 22.0f) break;
            const bool sel = (selected_row_[1] == i);
            const bool hov = ctx.hovered(pad + 2.0f, cy, lw - 4.0f, 16.0f);
            const float ps = pulse_strength(-1, i, -1);
            ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, sel ? pal.bg_row_sel : (hov ? pal.bg_header : ((i % 2) == 1 ? pal.bg_row_alt : pal.bg_panel)));
            if (ps > 0.05f) ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, pulse_.color, 0.20f * ps);
            ctx.text(recs[static_cast<std::size_t>(i)], ctx.mono_xs, pad + 8.0f, cy, lw - 16.0f, 16.0f,
                     i >= 8 ? kCyan : (sel ? kTextBright : kTextNormal));
            ctx.add_hit(pad + 2.0f, cy, lw - 4.0f, 16.0f, HitKind::select_row, 1, i);
            cy += 16.0f;
        }
        ctx.fill_rect(pad + 2.0f, y1 + bot_h - 20.0f, lw - 4.0f, 18.0f, pal.bg_void);
        ctx.text(L"DNSSEC Validation: AD=1 · ZSK KeyTag=41920 (ECDSAP256SHA256) · NSEC3 Opt-Out=0 · Serial=" + ser_s,
                 ctx.mono_xs, pad + 8.0f, y1 + bot_h - 20.0f, lw - 16.0f, 18.0f, kGreen);
        ctx.pop_clip();
    }

    // --- Bottom Right: Live dnstap Query Stream (highlights selected PoP) ---
    const float rx = pad + lw + pad;
    ctx.panel_box(rx, y1, rw, bot_h, L"dnstap-read :: Focus " + std::wstring(kPops[spop].code) + L" (" + kPops[spop].city + L")", L"RRL slip=2 · DoH3", active_pane_ == 2, 2);
    {
        ctx.push_clip(rx + 2.0f, y1 + 22.0f, rw - 4.0f, bot_h - 24.0f);
        wchar_t pop_hdr[140]{};
        std::swprintf(pop_hdr, std::size(pop_hdr), L"PoP %ls · VIP %ls · QPS %.1fk/s · RTT %.2fms · DoH3 44%% · RRL drop %d/s",
                      kPops[spop].code, kPops[spop].vip, dns_qps_[static_cast<std::size_t>(spop)], dns_rtts_[static_cast<std::size_t>(spop)],
                      12 + spop * 9);
        ctx.fill_rect(rx + 4.0f, y1 + 24.0f, rw - 8.0f, 17.0f, pal.bg_header_active);
        ctx.text(pop_hdr, ctx.mono_xs, rx + 8.0f, y1 + 24.0f, rw - 16.0f, 17.0f, pal.accent_primary);

        const int max_rows = std::max(1, static_cast<int>((bot_h - 46.0f) / 14.5f));
        const int total = static_cast<int>(logs_.size());
        const int end_i = std::max(0, total - std::clamp(scroll_offset_[2], 0, std::max(0, total - max_rows)));
        const int start_i = std::max(0, end_i - max_rows);
        float cy = y1 + 44.0f;
        for (int i = start_i; i < end_i; ++i) {
            const auto& l = logs_[static_cast<std::size_t>(i)];
            const bool match_pop = (l.unit == kPops[spop].tag);
            if (match_pop) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 14.5f, pal.bg_row_sel, 0.55f);
            ctx.text(l.timestamp, ctx.mono_xs, rx + 8.0f, cy, 80.0f, 14.5f, kTextDim);
            ctx.text(l.unit, ctx.mono_xs, rx + 90.0f, cy, 62.0f, 14.5f, match_pop ? kCyan : pal.accent_primary);
            ctx.text(l.level, ctx.mono_xs, rx + 154.0f, cy, 42.0f, 14.5f, l.level_color);
            ctx.text(l.message, ctx.mono_xs, rx + 198.0f, cy, rw - 206.0f, 14.5f, match_pop ? kTextBright : kTextNormal);
            cy += 14.5f;
        }
        ctx.pop_clip();
    }
}

// ==================== 12. TERRAFORM IAC PLAN & ANSIBLE ROLLOUT ====================
void LiveSceneSession::render_terraform_ansible(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float top_h = std::floor(h * 0.45f);
    const float bot_h = h - top_h - pad;
    const float lw = std::floor(w * 0.52f);
    const float rw = w - lw - pad;
    const float y0 = top + pad;
    const float y1 = y0 + top_h + pad;

    // --- Top Left: Terraform Module Dependency DAG ---
    const std::wstring tf_badge = tf_running_
        ? (L"Applying " + std::to_wstring(static_cast<int>(tf_apply_pct_)) + L"%")
        : (tf_applied_once_ ? L"Applied: +3 ~4 -0" : L"Plan: +3 ~4 -0");
    ctx.panel_box(pad, y0, lw, top_h, L"Terraform 1.9.8 :: State Graph (" + std::wstring(e.cluster) + L")", tf_badge, active_pane_ == 0, 0, 92.0f);
    ctx.action_btn(pad + lw - 88.0f, y0 + 3.0f, 82.0f, 15.0f, tf_running_ ? L"Applying…" : L"Apply Batch", kGreen, HitKind::trigger_action, 2, 0, tf_running_);
    struct ModNode { float nx; float ny; const wchar_t* name; const wchar_t* diff; const wchar_t* filter_key; std::uint32_t col; };
    static constexpr ModNode kMods[6] = {
        {0.04f, 0.38f, L"module.vpc_core",    L"0 changes",  L"vpc_core",    kGreen},
        {0.36f, 0.14f, L"module.eks_prod",    L"+2 ~1 chg",  L"eks_prod",    kAmber},
        {0.36f, 0.64f, L"module.rds_patroni", L"~1 param",   L"rds_patroni", kAmber},
        {0.68f, 0.14f, L"module.envoy_alb",   L"+1 rule",    L"envoy_alb",   kGreen},
        {0.68f, 0.42f, L"module.waf_v2",      L"~2 cidrs",   L"waf_v2",      kAmber},
        {0.68f, 0.72f, L"module.dns_anycast", L"0 changes",  L"dns_anycast", kCyan},
    };
    const int smod = selected_node_ % 6;
    {
        static constexpr std::pair<int, int> kDeps[] = {{0, 1}, {0, 2}, {1, 3}, {1, 4}, {3, 5}, {4, 5}};
        const float ox = pad + 10.0f, oy = y0 + 28.0f, gw = lw - 20.0f, gh = top_h - 36.0f;
        const float nw = std::clamp(gw * 0.27f, 124.0f, 166.0f), nh = 40.0f;
        auto rof = [&](int i) { return D2D1::RectF(ox + kMods[i].nx * (gw - nw), oy + kMods[i].ny * (gh - nh), ox + kMods[i].nx * (gw - nw) + nw, oy + kMods[i].ny * (gh - nh) + nh); };
        for (const auto& [a, b] : kDeps) {
            const auto ra = rof(a), rb = rof(b);
            const bool hi = (a == smod || b == smod);
            ctx.line(ra.right, (ra.top + ra.bottom) * 0.5f, rb.left, (rb.top + rb.bottom) * 0.5f, hi ? pal.accent_primary : pal.border_dim, hi ? 1.8f : 1.2f);
        }
        for (int i = 0; i < 6; ++i) {
            const auto r = rof(i);
            const bool sel = (smod == i);
            const bool hov = ctx.hovered(r.left, r.top, nw, nh);
            const float ps = pulse_strength(0, -1, i);
            const std::uint32_t mcol = tf_applied_once_ ? kGreen : kMods[i].col;
            ctx.fill_rect(r.left, r.top, nw, nh, sel ? pal.bg_row_sel : (hov ? pal.bg_header_active : pal.bg_void));
            if (ps > 0.05f) ctx.fill_rect(r.left, r.top, nw, nh, pulse_.color, 0.22f * ps);
            ctx.draw_rect(r.left, r.top, nw, nh, sel ? kTextBright : (hov ? pal.accent_primary : mcol), (sel || ps > 0.1f) ? 1.6f : 1.0f);
            ctx.fill_rect(r.left, r.top, nw, 2.5f, mcol); // Top accent bar (visually distinct from ArgoCD/BGP)
            ctx.text(kMods[i].name, ctx.mono_bold, r.left + 8.0f, r.top + 6.0f, nw - 12.0f, 15.0f, kTextBright);
            ctx.text(tf_applied_once_ ? L"in sync (0 drift)" : kMods[i].diff, ctx.mono_xs, r.left + 8.0f, r.top + 22.0f, nw - 12.0f, 14.0f, mcol);
            ctx.add_hit(r.left, r.top, nw, nh, HitKind::select_node, i, 0);
        }
    }

    // --- Top Right: Authentic Ansible AWX Playbook Execution Table (distinct from Grafana/Ceph tile grids) ---
    const float rx = pad + lw + pad;
    int done_hosts = 0;
    for (float hp : host_deploy_pct_) if (hp >= 99.9f) ++done_hosts;
    wchar_t awx_b[48]{};
    std::swprintf(awx_b, std::size(awx_b), L"%d/24 hosts ok · 0 fail", done_hosts);
    ctx.panel_box(rx, y0, rw, top_h, L"Ansible AWX :: Playbook site.yml (serial=25% · forks=8)", awx_b, active_pane_ == 1, 1);
    {
        ctx.push_clip(rx + 2.0f, y0 + 22.0f, rw - 4.0f, top_h - 24.0f);
        const float px = rx + 8.0f, pw = rw - 16.0f;
        float cy = y0 + 25.0f;
        // Fleet rollout aggregate progress bar
        const float fleet_pct = static_cast<float>(done_hosts) / 24.0f;
        wchar_t flt[96]{};
        std::swprintf(flt, std::size(flt), L"PLAY [prod_edge_fleet]  batch=%d/4  elapsed=%.0fs  overall=%.0f%%",
                      std::min(4, 1 + done_hosts / 6), elapsed_ + 42.0f, fleet_pct * 100.0f);
        ctx.text(flt, ctx.mono_bold, px, cy, pw, 15.0f, pal.accent_primary);
        ctx.meter_bar(px, cy + 16.0f, pw, 5.0f, fleet_pct, tf_running_ ? kCyan : kGreen);
        cy += 25.0f;

        ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"TASK [ROLE : STEP]                          OK   CHG  STATUS", ctx.mono_xs, px, cy, pw, 16.0f, pal.accent_primary);
        cy += 17.0f;

        struct TaskSpec { const wchar_t* name; int ok_b; int chg_b; int min_hosts; };
        static constexpr TaskSpec kTasks[] = {
            {L"precheck : verify systemd & kernel 6.8",   24,  0,  0},
            {L"envoy : drain active listeners (30s)",     24,  6,  4},
            {L"nftables : render atomic threat_feed",     24, 18,  8},
            {L"vault_agent : rotate mTLS cert bundle",    24, 24, 12},
            {L"systemd : reload envoy-edge & bird2",      24, 16, 16},
            {L"healthcheck : assert HTTP/2 200 & p99",    24,  0, 20},
            {L"notify : update consul & pagerduty",       24,  1, 24},
        };
        const int t_scroll = std::clamp(scroll_offset_[1], 0, std::max(0, static_cast<int>(std::size(kTasks)) - 4));
        for (int i = t_scroll; i < static_cast<int>(std::size(kTasks)); ++i) {
            if (cy + 17.5f > y0 + top_h - 4.0f) break;
            const auto& tk = kTasks[static_cast<std::size_t>(i)];
            const bool sel = (selected_row_[1] == i);
            const bool hov = ctx.hovered(rx + 2.0f, cy, rw - 4.0f, 17.5f);
            const float ps = pulse_strength(1, i, -1);
            if (sel || hov) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 17.5f, sel ? pal.bg_row_sel : pal.bg_header);
            else if ((i % 2) == 1) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 17.5f, pal.bg_row_alt);
            if (ps > 0.05f) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 17.5f, pulse_.color, 0.20f * ps);

            const bool finished = (done_hosts >= tk.min_hosts + 4) || (done_hosts == 24);
            const bool running = !finished && (done_hosts >= tk.min_hosts);
            const int ok_n = finished ? tk.ok_b : (running ? std::min(tk.ok_b, done_hosts) : 0);
            const int chg_n = finished ? tk.chg_b : (running ? std::min(tk.chg_b, std::max(0, done_hosts - 2)) : 0);
            const wchar_t* st = finished ? L"OK" : (running ? L"RUNNING" : L"QUEUED");
            const std::uint32_t scol = finished ? kGreen : (running ? kCyan : kTextDim);

            wchar_t tline[160]{};
            std::swprintf(tline, std::size(tline), L"%-42ls %3d   %3d  %ls", tk.name, ok_n, chg_n, st);
            ctx.text(tline, ctx.mono_xs, px, cy, pw, 17.5f, sel ? kTextBright : scol);
            ctx.add_hit(rx + 2.0f, cy, rw - 4.0f, 17.5f, HitKind::select_row, 1, i);
            cy += 17.5f;
        }
        ctx.pop_clip();
    }

    // --- Bottom: Syntax-Highlighted Terraform Plan (highlights selected DAG module!) ---
    ctx.panel_box(pad, y1, w, bot_h, L"terraform plan -var-file=prod.tfvars :: focus [" + std::wstring(kMods[smod].name) + L"]", L"lock: dynamodb/tfstate", active_pane_ == 2, 2);
    {
        ctx.push_clip(pad + 2.0f, y1 + 22.0f, w - 4.0f, bot_h - 24.0f);
        const int max_lines = std::max(1, static_cast<int>((bot_h - 28.0f) / 15.0f));
        const int total = static_cast<int>(tf_plan_lines_.size());
        const int end_i = std::max(0, total - std::clamp(scroll_offset_[2], 0, std::max(0, total - max_lines)));
        const int start_i = std::max(0, end_i - max_lines);
        float cy = y1 + 25.0f;
        const std::wstring_view mkey = kMods[smod].filter_key;
        for (int i = start_i; i < end_i; ++i) {
            const std::wstring& ln = tf_plan_lines_[static_cast<std::size_t>(i)];
            const bool hi_mod = ln.find(mkey) != std::wstring::npos;
            if (hi_mod) ctx.fill_rect(pad + 2.0f, cy, w - 4.0f, 15.0f, pal.bg_row_sel, 0.7f);
            std::uint32_t col = kTextNormal;
            if (ln.find(L"Apply complete!") == 0 || ln.find(L"  +") != std::wstring::npos || ln.find(L"+ \"") != std::wstring::npos) col = kGreen;
            else if (ln.find(L"  ~") != std::wstring::npos || ln.find(L"~ ") != std::wstring::npos || ln.find(L"Modifying...") != std::wstring::npos) col = kAmber;
            else if (ln.find(L"  -") != std::wstring::npos || ln.find(L"- \"") != std::wstring::npos) col = kRed;
            else if (!ln.empty() && ln[0] == L'P') col = pal.accent_primary;
            else if (ln.find(L"  #") == 0) col = hi_mod ? kCyan : kTextMuted;
            ctx.text(ln, ctx.mono_xs, pad + 10.0f, cy, w - 20.0f, 15.0f, col);
            cy += 15.0f;
        }
        ctx.pop_clip();
    }
}

} // namespace bosskey::win

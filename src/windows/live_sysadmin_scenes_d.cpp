#include "bosskey/windows/live_sysadmin_scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace bosskey::win {

using namespace live_detail;

// ==================== 13. OPENTELEMETRY TRACING & EBPF SERVICE MAP ====================
void LiveSceneSession::render_otel_tracing(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float top_h = std::floor(h * 0.42f);
    const float bot_h = h - top_h - pad;
    const float y0 = top + pad;
    const float y1 = y0 + top_h + pad;

    // --- Top: Circular eBPF Service Dependency Map (Grafana Tempo / Datadog style) ---
    ctx.panel_box(pad, y0, w, top_h, L"eBPF Service Dependency Graph :: " + std::wstring(e.cluster) + L" (OTLP gRPC 4317)", L"48.2k spans/s · 0.04% err", active_pane_ == 0, 0);
    struct SvcNode { float nx; float ny; const wchar_t* name; const wchar_t* match_pfx; const wchar_t* stat; std::uint32_t col; float err_frac; };
    static constexpr SvcNode kSvcs[7] = {
        {0.08f, 0.48f, L"envoy-edge-gw",   L"envoy",    L"14.2k rps · 1.8ms", kCyan,   0.01f},
        {0.34f, 0.24f, L"auth-grpc-v3",    L"auth",     L"8.9k rps · 18.4ms", kAmber,  0.08f},
        {0.34f, 0.72f, L"ledger-engine",   L"ledger",   L"6.4k rps · 11.2ms", kGreen,  0.00f},
        {0.62f, 0.22f, L"risk-ml-scorer",  L"risk",     L"4.1k rps · 22.8ms", kPurple, 0.02f},
        {0.62f, 0.52f, L"pg16-patroni",    L"pg16",     L"11.8k qps · 3.4ms", kSky,    0.00f},
        {0.62f, 0.80f, L"kafka-ingest",    L"kafka",    L"19.4k msg/s · 1ms", kGreen,  0.00f},
        {0.88f, 0.36f, L"redis-cluster",   L"redis",    L"84k ops/s · 0.3ms", kTeal,   0.00f},
    };
    const int ssvc = selected_node_ % 7;
    {
        static constexpr std::pair<int, int> kEdges[] = {{0, 1}, {0, 2}, {1, 3}, {1, 6}, {2, 4}, {2, 5}, {3, 4}, {3, 6}};
        const float ox = pad + 44.0f, oy = y0 + 36.0f, gw = w - 88.0f, gh = top_h - 68.0f;
        const float rad = std::clamp(top_h * 0.095f, 15.0f, 22.0f);
        auto pt_of = [&](int i) { return D2D1::Point2F(ox + kSvcs[i].nx * gw, oy + kSvcs[i].ny * gh); };

        for (int idx = 0; idx < static_cast<int>(std::size(kEdges)); ++idx) {
            const auto p0 = pt_of(kEdges[idx].first), p1 = pt_of(kEdges[idx].second);
            const bool hi = (kEdges[idx].first == ssvc || kEdges[idx].second == ssvc);
            const std::uint32_t col = hi ? kSvcs[kEdges[idx].second].col : ((idx == 0) ? kAmber : pal.border_dim);
            ctx.line(p0.x, p0.y, p1.x, p1.y, col, hi ? 1.8f : 1.2f, hi ? 0.9f : 0.65f);
            const float t = std::fmod(elapsed_ * (0.55f + 0.09f * static_cast<float>(idx % 3)) + static_cast<float>(idx) * 0.19f, 1.0f);
            ctx.circle(p0.x + (p1.x - p0.x) * t, p0.y + (p1.y - p0.y) * t, 2.3f, kSvcs[kEdges[idx].second].col);
        }
        for (int i = 0; i < 7; ++i) {
            const auto pt = pt_of(i);
            const bool sel = (ssvc == i);
            const bool hov = ctx.hovered(pt.x - 62.0f, pt.y - rad - 4.0f, 124.0f, rad * 2.0f + 32.0f);
            const float ps = pulse_strength(-1, -1, i);
            // Outer halo when selected/hovered/pulsed + circular service ring
            if (sel || hov || ps > 0.05f) {
                ctx.circle(pt.x, pt.y, rad + 4.5f, ps > 0.05f ? pulse_.color : kSvcs[i].col,
                           sel ? kTextBright : kSvcs[i].col, sel ? 1.5f : 1.1f, sel ? 0.24f : (0.14f + ps * 0.2f));
            }
            ctx.circle(pt.x, pt.y, rad, pal.bg_void, kSvcs[i].col, (sel || hov) ? 2.4f : 1.8f, 1.0f);
            ctx.circle(pt.x, pt.y, rad - 4.5f, kSvcs[i].col, 0, 0.0f, 0.20f);
            wchar_t short_id[4]{kSvcs[i].name[0], kSvcs[i].name[1], L'\0'};
            ctx.text(short_id, ctx.mono_bold, pt.x - rad, pt.y - 7.0f, rad * 2.0f, 14.0f, kTextBright, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
            // Label pill below ring
            ctx.fill_round(pt.x - 62.0f, pt.y + rad + 2.0f, 124.0f, 25.0f, 3.0f, sel ? pal.bg_row_sel : (hov ? pal.bg_header_active : pal.bg_header), 0.92f);
            ctx.text(kSvcs[i].name, ctx.mono_bold, pt.x - 60.0f, pt.y + rad + 2.0f, 120.0f, 13.0f, kTextBright, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
            ctx.text(kSvcs[i].stat, ctx.mono_xs, pt.x - 60.0f, pt.y + rad + 14.0f, 120.0f, 12.0f, kSvcs[i].col, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
            ctx.add_hit(pt.x - 62.0f, pt.y - rad - 4.0f, 124.0f, rad * 2.0f + 32.0f, HitKind::select_node, i, 0);
        }
    }

    // --- Bottom Left: Multi-Trace Jaeger / Tempo Waterfall ---
    const float lw = std::floor(w * 0.62f);
    const float rw = w - lw - pad;
    struct SpanRow {
        int depth; const wchar_t* svc; const wchar_t* op;
        float start_ms; float dur_ms; std::uint32_t col;
        const wchar_t* attr1; const wchar_t* attr2; const wchar_t* attr3;
    };
    struct TraceSpec {
        const wchar_t* btn_lbl;
        const wchar_t* op_title;
        const wchar_t* status_badge;
        float total_ms;
        std::uint32_t btn_col;
        int span_count;
        const SpanRow* spans;
    };
    static constexpr SpanRow kTrace0[] = {
        {0, L"envoy-edge",   L"ingress POST /v2/settlement/commit",  0.0f, 44.8f, kCyan,   L"http.protocol=HTTP/2  tls.cipher=TLS_AES_256_GCM", L"net.peer.ip=185.44.12.91  http.status_code=200", L"ebpf.cgroup_id=481920  envoy.upstream_cluster=ledger"},
        {1, L"auth-grpc-v3", L"grpc VerifyTokenAndQuota",            1.2f,  6.4f, kAmber,  L"rpc.system=grpc  rpc.method=VerifyTokenAndQuota",   L"auth.principal=spiffe://prod/ns/edge/sa/gw",     L"grpc.status_code=0 (OK)  jwt.kid=k2026-12"},
        {2, L"redis-cluster",L"EVALSHA rate_limit_sliding_win",      2.0f,  1.1f, kTeal,   L"db.system=redis  db.operation=EVALSHA",             L"net.peer.name=redis-02.cache.svc:6379",          L"redis.cache_hit=true  keys=1"},
        {1, L"ledger-engine",L"CommitDoubleEntryBatch",              8.1f, 34.9f, kGreen,  L"code.function=reconcileCloseBatch  batch_sz=128",   L"k8s.pod.name=ledger-engine-6b4d9-k2l8v",         L"otel.library.name=go.opentelemetry.io/otel"},
        {2, L"risk-ml-score",L"grpc EvaluateCounterpartyExposure",   9.4f, 16.2f, kPurple, L"rpc.system=grpc  model.version=risk-v4.2-onnx",     L"ml.inference_ms=13.8  device=cpu-avx512",        L"risk.decision=APPROVE  score=0.0412"},
        {3, L"redis-cluster",L"MGET exposure:ent:4102..4118",       10.8f,  1.9f, kTeal,   L"db.system=redis  db.statement=MGET (16 keys)",      L"net.sock.peer.port=6379  rtt_us=280",            L"redis.hit_ratio=1.00"},
        {2, L"pg16-patroni", L"BEGIN; INSERT finance.journal_entries",26.0f, 11.4f, kSky,   L"db.system=postgresql  db.name=ledger_prod",         L"db.sql.table=finance.journal_entries  rows=128", L"pg.sync_commit=on  rows_affected=128"},
        {3, L"pg16-patroni", L"SYNC WAL flush -> pg16-node-02",     34.2f,  2.8f, kSky,    L"pg.replication.slot=pg_eu_02_slot  sync=true",      L"pg.wal_bytes=18432  network_rtt_ms=0.82",        L"ebpf.tcp_retrans=0"},
        {2, L"kafka-ingest", L"PRODUCE settlement.events.v3 [p=4]", 38.0f,  4.2f, kGreen,  L"messaging.system=kafka  messaging.partition=4",     L"messaging.kafka.offset=918204112  acks=all",     L"compression=zstd  batch_bytes=4820"},
    };
    static constexpr SpanRow kTrace1[] = {
        {0, L"envoy-edge",   L"ingress gRPC RiskEvaluateBatch",      0.0f, 68.2f, kAmber,  L"rpc.system=grpc  http.protocol=HTTP/2",             L"net.peer.ip=10.42.8.19  grpc.status_code=0",     L"envoy.upstream_cluster=risk_ml_scorer"},
        {1, L"auth-grpc-v3", L"grpc ValidateMtlsSpiffe",             0.9f,  3.1f, kAmber,  L"auth.principal=spiffe://prod/ns/core/sa/risk",      L"tls.version=TLSv1.3  cert.valid=true",           L"grpc.status_code=0 (OK)"},
        {1, L"risk-ml-score",L"onnx::RunBatchInference (n=512)",     4.4f, 59.8f, kPurple, L"ml.model=credit-risk-v4.2  batch_size=512",         L"cpu.avx512=true  numa.node=0",                   L"perf.warning=high_tail_latency"},
        {2, L"redis-cluster",L"HMGET feature_store:vec:512",         6.1f,  4.2f, kTeal,   L"db.system=redis  db.operation=HMGET",               L"redis.hit_ratio=0.98  keys=512",                 L"net.sock.peer.port=6379"},
        {2, L"pg16-patroni", L"SELECT * FROM risk.exposures",       11.4f, 41.2f, kSky,    L"db.system=postgresql  pg.plan=BitmapHeapScan",      L"pg.buffers.hit=4120  pg.buffers.read=184",       L"db.wait_event=IO:DataFileRead"},
        {2, L"kafka-ingest", L"PRODUCE risk.audit.scores [p=2]",    58.2f,  6.1f, kGreen,  L"messaging.system=kafka  messaging.partition=2",     L"acks=all  compression=zstd",                     L"batch_bytes=12480"},
    };
    static constexpr SpanRow kTrace2[] = {
        {0, L"envoy-edge",   L"ingress POST /v2/auth/token",         0.0f, 12.4f, kGreen,  L"http.protocol=HTTP/3 (QUIC)  http.status_code=200", L"tls.cipher=TLS_AES_128_GCM_SHA256",              L"envoy.upstream_cluster=auth_grpc_v3"},
        {1, L"auth-grpc-v3", L"IssueShortLivedJwt + Ed25519Sign",    1.1f,  9.8f, kAmber,  L"jwt.alg=EdDSA  jwt.ttl=900s",                       L"hsm.pkcs11.slot=0  sign_us=420",                 L"grpc.status_code=0 (OK)"},
        {2, L"redis-cluster",L"SETEX session:tok:8f4a 900",          5.2f,  1.4f, kTeal,   L"db.system=redis  db.operation=SETEX",               L"net.peer.name=redis-01.cache.svc:6379",          L"redis.repl_ack=2/2"},
        {2, L"pg16-patroni", L"UPDATE sessions.tokens SET last_seen",7.1f,  2.6f, kSky,    L"db.system=postgresql  pg.hot_update=true",          L"pg.buffers.hit=5  pg.buffers.read=0",            L"rows_affected=1"},
    };
    static constexpr SpanRow kTrace3[] = {
        {0, L"envoy-edge",   L"ingress GET /v2/ledger/reconcile",    0.0f,118.5f, kRed,    L"http.status_code=503  envoy.flags=URX",             L"error=true  upstream_reset_before_response",     L"retry_attempts=2  backoff_ms=40"},
        {1, L"auth-grpc-v3", L"grpc VerifyAdminScope",               1.4f,  4.8f, kAmber,  L"auth.scope=ledger:reconcile:write",                 L"grpc.status_code=0 (OK)",                        L"jwt.kid=k2026-12"},
        {1, L"ledger-engine",L"ReconcileEpochFullScan [TIMEOUT]",    6.8f,109.2f, kRed,    L"error=true  otel.status_code=ERROR",                L"error.msg=context deadline exceeded (100ms)",    L"k8s.pod.name=ledger-engine-6b4d9-m4p9q"},
        {2, L"pg16-patroni", L"SELECT SUM(delta) FROM postings",     9.2f, 98.4f, kRed,    L"db.wait_event=Lock:relation  blocked_by=14940",     L"pg.buffers.read=14820  io_ms=64.2",              L"error=statement_timeout"},
        {2, L"kafka-ingest", L"PRODUCE dlq.reconcile.errors [p=0]",109.1f,  6.4f, kAmber,  L"messaging.system=kafka  topic=dlq.reconcile",       L"acks=all  retry_header=2",                       L"error_code=ERR_PG_TIMEOUT"},
    };
    const std::array<TraceSpec, 4> traces{{
        {L"T1 44ms",  L"POST /v2/settlement/commit", L"9 spans · 200", 45.0f, kGreen, 9, kTrace0},
        {L"T2 68ms",  L"gRPC RiskEvaluateBatch",     L"6 spans · SLOW", 70.0f, kAmber, 6, kTrace1},
        {L"T3 12ms",  L"POST /v2/auth/token",        L"4 spans · 200", 14.0f, kCyan,  4, kTrace2},
        {L"T4 ERR",   L"GET /v2/ledger/reconcile",   L"5 spans · 503",120.0f, kRed,   5, kTrace3},
    }};
    const int tidx = std::clamp(otel_trace_idx_, 0, 3);
    const auto& tr = traces[static_cast<std::size_t>(tidx)];

    wchar_t tr_hdr[140]{};
    std::swprintf(tr_hdr, std::size(tr_hdr), L"Trace 4bf92f3577b34da6%04x :: %ls (%.1fms)",
                  0x4700 + ((otel_trace_seq_ + tidx * 17) % 250), tr.op_title, tr.spans[0].dur_ms);
    ctx.panel_box(pad, y1, lw, bot_h, tr_hdr, tr.status_badge, active_pane_ == 1, 1, 224.0f);
    for (int i = 0; i < 4; ++i) {
        ctx.action_btn(pad + lw - 220.0f + static_cast<float>(i) * 54.0f, y1 + 3.0f, 52.0f, 15.0f,
                       traces[static_cast<std::size_t>(i)].btn_lbl, traces[static_cast<std::size_t>(i)].btn_col,
                       HitKind::trigger_action, 13, i, tidx == i);
    }
    {
        ctx.push_clip(pad + 2.0f, y1 + 22.0f, lw - 4.0f, bot_h - 24.0f);
        const float label_w = std::min(310.0f, lw * 0.44f);
        const float tl_x = pad + label_w + 6.0f;
        const float tl_w = lw - label_w - 16.0f;
        float cy = y1 + 24.0f;

        ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"SERVICE / OPERATION (focus: " + std::wstring(kSvcs[ssvc].name) + L")", ctx.mono_xs, pad + 8.0f, cy, label_w - 10.0f, 16.0f, pal.accent_primary);
        for (int t = 0; t <= 4; ++t) {
            const float rx = tl_x + tl_w * (static_cast<float>(t) / 4.0f);
            wchar_t ms[16]{};
            std::swprintf(ms, std::size(ms), L"%.0fms", tr.total_ms * (static_cast<float>(t) / 4.0f));
            ctx.text(ms, ctx.mono_xs, rx - (t == 4 ? 32.0f : 0.0f), cy, 36.0f, 16.0f, kTextDim);
            ctx.line(rx, cy + 16.0f, rx, y1 + bot_h - 4.0f, pal.border_dim, 1.0f, 0.35f);
        }
        cy += 18.0f;

        const std::wstring_view svc_pfx = kSvcs[ssvc].match_pfx;
        const int sp_scroll = std::clamp(scroll_offset_[1], 0, std::max(0, tr.span_count - 4));
        for (int i = sp_scroll; i < tr.span_count; ++i) {
            if (cy + 20.0f > y1 + bot_h - 4.0f) break;
            const auto& sp = tr.spans[i];
            const bool sel = (selected_row_[1] == i);
            const bool hov = ctx.hovered(pad + 2.0f, cy, lw - 4.0f, 19.0f);
            const float ps = pulse_strength(1, i, -1);
            const bool svc_match = std::wstring_view(sp.svc).find(svc_pfx) != std::wstring_view::npos;
            ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 19.0f,
                          sel ? pal.bg_row_sel : (hov ? pal.bg_header : (svc_match ? pal.bg_header_active : ((i % 2) == 1 ? pal.bg_row_alt : pal.bg_panel))));
            if (ps > 0.05f) ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 19.0f, pulse_.color, 0.22f * ps);
            if (svc_match) ctx.fill_rect(pad + 2.0f, cy, 3.0f, 19.0f, kSvcs[ssvc].col);
            const float indent = static_cast<float>(sp.depth) * 10.0f;
            ctx.text(std::wstring(sp.svc) + L"  " + sp.op, ctx.mono_xs, pad + 8.0f + indent, cy, label_w - 12.0f - indent, 19.0f,
                     (sel || svc_match) ? kTextBright : kTextNormal);

            const float bx = tl_x + (sp.start_ms / tr.total_ms) * tl_w;
            const float bw = std::max(4.0f, (sp.dur_ms / tr.total_ms) * tl_w);
            ctx.fill_rect(bx, cy + 4.0f, bw, 11.0f, sp.col, svc_match ? 1.0f : 0.80f);
            wchar_t dstr[16]{};
            std::swprintf(dstr, std::size(dstr), L"%.1fms", sp.dur_ms);
            ctx.text(dstr, ctx.mono_xs, std::min(bx + bw + 4.0f, tl_x + tl_w - 42.0f), cy, 44.0f, 19.0f, sp.col);
            ctx.add_hit(pad + 2.0f, cy, lw - 4.0f, 19.0f, HitKind::select_row, 1, i);
            cy += 20.0f;
        }
        ctx.pop_clip();
    }

    // --- Bottom Right: Span Attributes & eBPF Kernel Context ---
    const int ssp = std::clamp(selected_row_[1], 0, tr.span_count - 1);
    const auto& s = tr.spans[ssp];
    const float rx = pad + lw + pad;
    ctx.panel_box(rx, y1, rw, bot_h, L"Span Inspector :: " + std::wstring(s.svc), L"eBPF uprobes", active_pane_ == 2, 2);
    {
        ctx.push_clip(rx + 2.0f, y1 + 22.0f, rw - 4.0f, bot_h - 24.0f);
        const float px = rx + 10.0f, pw = rw - 20.0f;
        float cy = y1 + 26.0f;
        ctx.text(s.op, ctx.mono_bold, px, cy, pw, 16.0f, s.col); cy += 19.0f;
        wchar_t tm[80]{};
        std::swprintf(tm, std::size(tm), L"start=+%.2fms   duration=%.2fms   span_id=9f8a4c%02x%04x", s.start_ms, s.dur_ms, tidx, 0x4100 + ssp * 19);
        ctx.text(tm, ctx.mono_xs, px, cy, pw, 15.0f, kTextMuted); cy += 19.0f;
        ctx.text(L"Attributes:", ctx.mono_bold, px, cy, pw, 15.0f, pal.accent_primary); cy += 17.0f;
        ctx.text(s.attr1, ctx.mono_xs, px + 6.0f, cy, pw - 6.0f, 15.0f, s.col == kRed ? kRed : kGreen); cy += 16.0f;
        ctx.text(s.attr2, ctx.mono_xs, px + 6.0f, cy, pw - 6.0f, 15.0f, kCyan); cy += 16.0f;
        ctx.text(s.attr3, ctx.mono_xs, px + 6.0f, cy, pw - 6.0f, 15.0f, kTextNormal); cy += 20.0f;
        ctx.text(L"Resource:", ctx.mono_bold, px, cy, pw, 15.0f, pal.accent_primary); cy += 16.0f;
        ctx.text(L"k8s.cluster=" + std::wstring(e.cluster) + L"  cloud.region=" + e.region, ctx.mono_xs, px + 6.0f, cy, pw - 6.0f, 15.0f, kTextMuted);
        ctx.pop_clip();
    }
}

// ==================== 14. HASHICORP VAULT / PKI & HSM AUDIT ====================
void LiveSceneSession::render_vault_pki_hsm(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;

    // HSM / Seal status strip
    const float bar_y = top + 2.0f;
    const float bar_h = 25.0f;
    ctx.fill_rect(pad, bar_y, w, bar_h, pal.bg_header);
    ctx.draw_rect(pad, bar_y, w, bar_h, pal.border_dim);
    ctx.pill(pad + 8.0f, bar_y + 4.0f, 74.0f, 17.0f, L"UNSEALED", kGreenSoft, kGreen, 0.5f);
    wchar_t vhdr[180]{};
    std::swprintf(vhdr, std::size(vhdr), L"HSM: Thales Luna PKCS#11 (Slot 0)  ·  Raft Leader: vault-01  ·  Transit Key: v%d  ·  Active Leases: %d",
                  vault_key_ver_, vault_leases_);
    ctx.text(vhdr, ctx.mono_xs, pad + 90.0f, bar_y, w - 355.0f, bar_h, kTextBright);
    ctx.action_btn(pad + w - 256.0f, bar_y + 4.0f, 80.0f, 17.0f, L"+Issue mTLS", kGreen, HitKind::trigger_action, 11);
    ctx.action_btn(pad + w - 170.0f, bar_y + 4.0f, 60.0f, 17.0f, L"Revoke", kRed, HitKind::trigger_action, 12);
    ctx.action_btn(pad + w - 104.0f, bar_y + 4.0f, 96.0f, 17.0f, L"Rotate KMS Key", kAmber, HitKind::trigger_action, 3);

    const float y0 = bar_y + bar_h + pad;
    const float h = bot - y0 - pad;
    const float top_h = std::floor(h * 0.56f);
    const float bot_h = h - top_h - pad;
    const float lw = std::floor(w * 0.58f);
    const float rw = w - lw - pad;
    const float y1 = y0 + top_h + pad;

    // --- Top Left: Issued PKI / mTLS Workload Certificates ---
    ctx.panel_box(pad, y0, lw, top_h, L"PKI Secrets Engine (pki_int_prod) :: Active mTLS & SPIFFE Certificates", std::to_wstring(certs_.size()) + L" certs · OCSP", active_pane_ == 0, 0);
    {
        ctx.push_clip(pad + 2.0f, y0 + 22.0f, lw - 4.0f, top_h - 24.0f);
        float cy = y0 + 23.0f;
        ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"SERIAL               COMMON NAME / SAN             ALG      TTL       STATUS", ctx.mono_xs, pad + 8.0f, cy, lw - 16.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;
        const int c_scroll = std::clamp(scroll_offset_[0], 0, std::max(0, static_cast<int>(certs_.size()) - 5));
        for (int i = c_scroll; i < static_cast<int>(certs_.size()); ++i) {
            if (cy + 17.0f > y0 + top_h - 3.0f) break;
            const auto& c = certs_[static_cast<std::size_t>(i)];
            const bool sel = (selected_row_[0] == i);
            const bool hov = ctx.hovered(pad + 2.0f, cy, lw - 4.0f, 17.0f);
            const float ps = pulse_strength(0, i, -1);
            ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 17.0f, sel ? pal.bg_row_sel : (hov ? pal.bg_header : ((i % 2) == 1 ? pal.bg_row_alt : pal.bg_panel)));
            if (ps > 0.05f) ctx.fill_rect(pad + 2.0f, cy, lw - 4.0f, 17.0f, pulse_.color, 0.22f * ps);
            wchar_t row[180]{};
            std::swprintf(row, std::size(row), L"%-20ls %-29ls %-8ls %-9ls %ls",
                          c.serial.c_str(), c.cn.c_str(), c.alg.c_str(), c.ttl.c_str(), c.status.c_str());
            ctx.text(row, ctx.mono_xs, pad + 8.0f, cy, lw - 16.0f, 17.0f, sel ? kTextBright : c.col);
            ctx.add_hit(pad + 2.0f, cy, lw - 4.0f, 17.0f, HitKind::select_row, 0, i);
            cy += 17.0f;
        }
        ctx.pop_clip();
    }

    // --- Top Right: X.509 Certificate Chain & Fingerprint Inspector ---
    const float rx = pad + lw + pad;
    if (!certs_.empty()) {
        const int sc = std::clamp(selected_row_[0], 0, static_cast<int>(certs_.size()) - 1);
        const auto& cert = certs_[static_cast<std::size_t>(sc)];
        ctx.panel_box(rx, y0, rw, top_h, L"X.509 v3 Certificate Inspector", cert.alg, active_pane_ == 1, 1);
        ctx.push_clip(rx + 2.0f, y0 + 22.0f, rw - 4.0f, top_h - 24.0f);
        const float px = rx + 10.0f, pw = rw - 20.0f;
        float cy = y0 + 26.0f;
        const std::wstring sig_alg = (cert.alg == L"RSA4096") ? L"sha384WithRSAEncryption · RSA4096"
                                   : ((cert.alg == L"RSA2048") ? L"sha256WithRSAEncryption · RSA2048"
                                   : ((cert.alg == L"Ed25519") ? L"PureEd25519 (RFC 8410) · Ed25519"
                                   : ((cert.alg == L"EC-P256") ? L"ecdsa-with-SHA256 · EC-P256"
                                                               : L"ecdsa-with-SHA384 · EC-P384")));
        const std::array<std::pair<const wchar_t*, std::wstring>, 10> x509{{
            {L"Subject CN",    cert.cn},
            {L"Issuer",        L"CN=Corp Production Intermediate CA G3 (HSM)"},
            {L"Root Trust",    L"CN=Corp Offline Root CA G1 (FIPS 140-3 L3)"},
            {L"Serial",        cert.serial},
            {L"Signature",     sig_alg},
            {L"SHA-256 FP",    cert.fp},
            {L"Key Usage",     L"Digital Signature, Key Encipherment, Client/Server Auth"},
            {L"SAN URI",       L"spiffe://" + std::wstring(e.cluster) + L"/workload/" + cert.cn},
            {L"OCSP Staple",   cert.col == kRed ? L"REVOKED (keyCompromise)" : L"GOOD (verified 14s ago)"},
            {L"Transit Key",   L"transit/keys/ledger-aes256-gcm96 (v" + std::to_wstring(vault_key_ver_) + L")"},
        }};
        for (const auto& [k, v] : x509) {
            if (cy + 16.5f > y0 + top_h - 4.0f) break;
            ctx.text(k, ctx.mono_xs, px, cy, 108.0f, 16.5f, kTextMuted);
            ctx.text(v, ctx.mono_xs, px + 110.0f, cy, pw - 110.0f, 16.5f,
                     std::wstring_view(k) == L"OCSP Staple" ? cert.col : kTextBright);
            cy += 16.5f;
        }
        ctx.pop_clip();
    }

    // --- Bottom: Live Vault Audit Stream ---
    ctx.panel_box(pad, y1, w, bot_h, L"/var/log/vault/audit.log :: HMAC-SHA256 Signed Audit Stream", L"syslog + file sink", active_pane_ == 2, 2);
    {
        ctx.push_clip(pad + 2.0f, y1 + 22.0f, w - 4.0f, bot_h - 24.0f);
        const int max_rows = std::max(1, static_cast<int>((bot_h - 28.0f) / 14.5f));
        const int total = static_cast<int>(logs_.size());
        const int end_i = std::max(0, total - std::clamp(scroll_offset_[2], 0, std::max(0, total - max_rows)));
        const int start_i = std::max(0, end_i - max_rows);
        float cy = y1 + 25.0f;
        for (int i = start_i; i < end_i; ++i) {
            const auto& l = logs_[static_cast<std::size_t>(i)];
            ctx.text(l.timestamp, ctx.mono_xs, pad + 8.0f, cy, 82.0f, 14.5f, kTextDim);
            ctx.text(l.unit, ctx.mono_xs, pad + 92.0f, cy, 102.0f, 14.5f, pal.accent_primary);
            ctx.text(l.message, ctx.mono_xs, pad + 196.0f, cy, w - 206.0f, 14.5f, l.level_color);
            cy += 14.5f;
        }
        ctx.pop_clip();
    }
}

// ==================== 15. KERNEL EBPF / XDP DDOS SCRUBBER ====================
void LiveSceneSession::render_ebpf_xdp_ddos(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float p0_h = std::floor(h * 0.30f);
    const float p1_h = std::floor(h * 0.36f);
    const float p2_h = h - p0_h - p1_h - pad * 2.0f;
    const float y0 = top + pad;
    const float y1 = y0 + p0_h + pad;
    const float y2 = y1 + p1_h + pad;

    // --- Top: XDP Kernel Packet Pipeline (no button overlap + live Mpps jitter) ---
    ctx.panel_box(pad, y0, w, p0_h, L"XDP Driver-Mode Pipeline :: eth0 (mlx5_core 25GbE · prog_id=412 jited)", L"AF_XDP zero-copy", active_pane_ == 0, 0, 84.0f);
    ctx.action_btn(pad + w - 80.0f, y0 + 3.0f, 74.0f, 15.0f, L"Reset Cnt", kAmber, HitKind::trigger_action, 7);
    {
        const float ox = pad + 16.0f, cy = y0 + 28.0f + (p0_h - 34.0f) * 0.5f;
        const float bw = std::clamp((w - 130.0f) / 4.0f, 150.0f, 240.0f);
        const float bh = std::min(68.0f, p0_h - 42.0f);
        const float gap = (w - 32.0f - bw * 4.0f) / 3.0f;

        const float drop_mpps = (xdp_attack_boost_ > 0.1f ? 18.42f : 4.82f) + std::sin(elapsed_ * 2.4f) * 0.35f;
        const float pass_mpps = 9.95f + std::cos(elapsed_ * 1.9f) * 0.42f;
        const float rx_mpps = drop_mpps + pass_mpps;
        const float rx_gbps = rx_mpps * 1.18f;
        wchar_t rx_s[64]{}, drop_s[64]{}, pass_s[64]{}, drop_rate[64]{}, pass_rate[64]{};
        std::swprintf(rx_s, std::size(rx_s), L"%.2f Mpps · %.1f Gbps", rx_mpps, rx_gbps);
        std::swprintf(drop_s, std::size(drop_s), L"%llu pkts", static_cast<unsigned long long>(xdp_drop_pkts_));
        std::swprintf(pass_s, std::size(pass_s), L"%llu pkts", static_cast<unsigned long long>(xdp_pass_pkts_));
        std::swprintf(drop_rate, std::size(drop_rate), L"%.2f Mpps %ls", drop_mpps, xdp_attack_boost_ > 0.1f ? L"SYN FLOOD!" : L"SYN/UDP flood");
        std::swprintf(pass_rate, std::size(pass_rate), L"%.2f Mpps clean -> stack", pass_mpps);

        struct Stage { const wchar_t* title; std::wstring l1; std::wstring l2; std::uint32_t col; };
        const std::array<Stage, 4> stages{{
            {L"NIC RX DMA (16 RSS)", rx_s, L"mlx5e_handle_rx_cqe", kSky},
            {L"xdp_ddos_scrub (BPF)", L"LPM_TRIE + SYN-Cookie", L"avg 38ns / packet", kPurple},
            {L"XDP_DROP (Mitigated)", drop_s, drop_rate, kRed},
            {L"XDP_PASS / AF_XDP", pass_s, pass_rate, kGreen},
        }};

        for (int i = 0; i < 4; ++i) {
            const float bx = ox + static_cast<float>(i) * (bw + gap);
            const float by = cy - bh * 0.5f;
            const bool sel = (xdp_selected_stage_ == i);
            const bool hov = ctx.hovered(bx, by, bw, bh);
            const float ps = pulse_strength(0, -1, i);
            ctx.fill_rect(bx, by, bw, bh, sel ? pal.bg_row_sel : (hov ? pal.bg_header_active : pal.bg_void));
            if (ps > 0.05f) ctx.fill_rect(bx, by, bw, bh, pulse_.color, 0.24f * ps);
            ctx.draw_rect(bx, by, bw, bh, (sel || hov) ? kTextBright : stages[static_cast<std::size_t>(i)].col, (sel || ps > 0.1f) ? 1.8f : 1.3f);
            ctx.fill_rect(bx, by, 3.0f, bh, stages[static_cast<std::size_t>(i)].col);
            ctx.text(stages[static_cast<std::size_t>(i)].title, ctx.mono_bold, bx + 9.0f, by + 5.0f, bw - 14.0f, 16.0f, kTextBright);
            ctx.text(stages[static_cast<std::size_t>(i)].l1, ctx.mono_sm, bx + 9.0f, by + 23.0f, bw - 14.0f, 16.0f, stages[static_cast<std::size_t>(i)].col);
            ctx.text(stages[static_cast<std::size_t>(i)].l2, ctx.mono_xs, bx + 9.0f, by + 42.0f, bw - 14.0f, 14.0f, kTextMuted);
            ctx.add_hit(bx, by, bw, bh, HitKind::select_xdp_stage, i, 0);

            if (i < 3) {
                const float lx0 = bx + bw, lx1 = bx + bw + gap;
                ctx.line(lx0, cy, lx1, cy, stages[static_cast<std::size_t>(i + 1)].col, 1.5f);
                const float t = std::fmod(elapsed_ * 1.1f + static_cast<float>(i) * 0.31f, 1.0f);
                ctx.circle(lx0 + gap * t, cy, 2.5f, stages[static_cast<std::size_t>(i + 1)].col);
            }
        }
    }

    // --- Middle Left: 16 NIC RSS Queues / NET_RX SoftIRQ ---
    const float lw = std::floor(w * 0.52f);
    const float rw = w - lw - pad;
    ctx.panel_box(pad, y1, lw, p1_h, L"NIC RSS Queues & /proc/softirqs NET_RX Balance (rx-00..15)", L"Toeplitz Hash", active_pane_ == 1, 1);
    {
        const float ox = pad + 10.0f, oy = y1 + 28.0f, gw = lw - 20.0f, gh = p1_h - 46.0f;
        const float slot = gw / 16.0f;
        for (int q = 0; q < 16; ++q) {
            const float v = rss_queues_[static_cast<std::size_t>(q)];
            const std::uint32_t col = v > 82.0f ? kRed : (v > 62.0f ? kAmber : pal.accent_primary);
            const float qx = ox + static_cast<float>(q) * slot;
            const float bh = std::max(3.0f, (v / 100.0f) * gh);
            const bool sel = (xdp_selected_queue_ == q);
            const bool hov = ctx.hovered(qx, oy, slot, gh + 16.0f);
            if (sel || hov) ctx.fill_rect(qx + 1.0f, oy, slot - 3.0f, gh, sel ? pal.bg_row_sel : pal.bg_header, 0.55f);
            ctx.fill_rect(qx + 2.0f, oy + gh - bh, slot - 5.0f, bh, col, (sel || hov) ? 1.0f : 0.82f);
            if (sel) ctx.draw_rect(qx + 2.0f, oy + gh - bh, slot - 5.0f, bh, kTextBright, 1.1f);
            wchar_t ql[8]{};
            std::swprintf(ql, std::size(ql), L"q%02d", q);
            ctx.text(ql, ctx.mono_xs, qx, oy + gh + 2.0f, slot, 13.0f, (sel || hov) ? kTextBright : kTextDim, 1.0f, DWRITE_TEXT_ALIGNMENT_CENTER);
            ctx.add_hit(qx, oy, slot, gh + 16.0f, HitKind::select_rss_queue, q, 0);
        }
    }

    // --- Middle Right: BPF Maps Table ---
    const float rx = pad + lw + pad;
    ctx.panel_box(rx, y1, rw, p1_h, L"bpftool map show :: Kernel eBPF Maps", L"BTF verified", active_pane_ == 2, 2);
    {
        ctx.push_clip(rx + 2.0f, y1 + 22.0f, rw - 4.0f, p1_h - 24.0f);
        float cy = y1 + 23.0f;
        ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"ID   TYPE          NAME                KEY/VAL   MAX_ENTRIES  MEMLOCK", ctx.mono_xs, rx + 8.0f, cy, rw - 16.0f, 16.0f, pal.accent_primary);
        cy += 17.0f;
        static constexpr const wchar_t* kMaps[] = {
            L"104  lpm_trie      xdp_block_v4_lpm    8B / 4B   1,048,576    48.2 MiB",
            L"105  lru_hash      syn_cookie_state    12B/16B   2,097,152    96.0 MiB",
            L"106  percpu_array  xdp_verdict_cnt     4B / 16B  8            4.0 KiB",
            L"108  ringbuf       xdp_sample_events   0B / 0B   16,777,216   16.0 MiB",
            L"111  devmap_hash   af_xdp_xsks_map     4B / 4B   64           8.0 KiB",
            L"114  hash          rate_limit_cidr     8B / 24B  524,288      24.4 MiB",
        };
        for (int i = 0; i < static_cast<int>(std::size(kMaps)); ++i) {
            if (cy + 17.0f > y1 + p1_h - 3.0f) break;
            const bool sel = (selected_row_[2] == i);
            const bool hov = ctx.hovered(rx + 2.0f, cy, rw - 4.0f, 17.0f);
            const float ps = pulse_strength(2, i, -1);
            ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 17.0f, sel ? pal.bg_row_sel : (hov ? pal.bg_header : ((i % 2) == 1 ? pal.bg_row_alt : pal.bg_panel)));
            if (ps > 0.05f) ctx.fill_rect(rx + 2.0f, cy, rw - 4.0f, 17.0f, pulse_.color, 0.22f * ps);
            ctx.text(kMaps[i], ctx.mono_xs, rx + 8.0f, cy, rw - 16.0f, 17.0f, (sel || hov) ? kTextBright : kCyan);
            ctx.add_hit(rx + 2.0f, cy, rw - 4.0f, 17.0f, HitKind::select_row, 2, i);
            cy += 17.0f;
        }
        ctx.pop_clip();
    }

    // --- Bottom: Toggleable bpftool prog dump xlated / bpftool map dump ---
    const int smap = std::clamp(selected_row_[2], 0, 5);
    static constexpr const wchar_t* kMapNames[6] = {
        L"id 104 (xdp_block_v4_lpm)", L"id 105 (syn_cookie_state)", L"id 106 (xdp_verdict_cnt)",
        L"id 108 (xdp_sample_events)", L"id 111 (af_xdp_xsks_map)", L"id 114 (rate_limit_cidr)"
    };
    const std::wstring bot_title = xdp_show_map_dump_
        ? (L"bpftool map dump " + std::wstring(kMapNames[smap]))
        : L"bpftool prog dump xlated id 412 opcodes :: xdp_ddos_scrub";
    ctx.panel_box(pad, y2, w, p2_h, bot_title, xdp_show_map_dump_ ? L"live kernel map" : L"JIT 1428B · verifier OK", active_pane_ == 3, 3, 160.0f);
    ctx.action_btn(pad + w - 156.0f, y2 + 3.0f, 76.0f, 15.0f, L"prog xlated", pal.accent_primary, HitKind::trigger_action, 14, 0, !xdp_show_map_dump_);
    ctx.action_btn(pad + w - 76.0f,  y2 + 3.0f, 70.0f, 15.0f, L"map dump",    kCyan,              HitKind::trigger_action, 14, 1, xdp_show_map_dump_);
    {
        ctx.push_clip(pad + 2.0f, y2 + 22.0f, w - 4.0f, p2_h - 24.0f);
        float cy = y2 + 25.0f;
        if (xdp_show_map_dump_) {
            std::vector<std::wstring> dump_lines;
            if (smap == 0) {
                for (const auto& cidr : xdp_blocked_cidrs_) {
                    dump_lines.push_back(L"key: 20 00 00 00 ff 00 00 00  (" + cidr + L")    value: 01 00 00 00  [XDP_DROP · CLI-BLOCK]");
                }
                dump_lines.push_back(L"key: 18 00 00 00 2d 8e d4 00  (45.142.212.0/24)    value: 01 00 00 00  [XDP_DROP · ET-PRO]");
                dump_lines.push_back(L"key: 18 00 00 00 c2 1a 87 00  (194.26.135.0/24)    value: 01 00 00 00  [XDP_DROP · RapidReset]");
                dump_lines.push_back(L"key: 20 00 00 00 5b f0 76 1d  (91.240.118.29/32)   value: 01 00 00 00  [XDP_DROP · DNS-AMP]");
                dump_lines.push_back(L"key: 18 00 00 00 67 95 1c 00  (103.149.28.0/24)    value: 01 00 00 00  [XDP_DROP · SQLi-Bot]");
                dump_lines.push_back(L"Found " + std::to_wstring(14820 + xdp_blocked_cidrs_.size()) + L" active prefixes in LPM radix trie (max 1,048,576).");
            } else if (smap == 2) {
                wchar_t l0[160]{}, l1[160]{}, l2[160]{};
                std::swprintf(l0, std::size(l0), L"key: 01 00 00 00 (XDP_DROP)      cpu00..15 sum: packets=%llu  bytes=%llu", static_cast<unsigned long long>(xdp_drop_pkts_), static_cast<unsigned long long>(xdp_drop_pkts_ * 74ULL));
                std::swprintf(l1, std::size(l1), L"key: 02 00 00 00 (XDP_PASS)      cpu00..15 sum: packets=%llu  bytes=%llu", static_cast<unsigned long long>(xdp_pass_pkts_), static_cast<unsigned long long>(xdp_pass_pkts_ * 640ULL));
                std::swprintf(l2, std::size(l2), L"key: 04 00 00 00 (XDP_REDIRECT)  cpu00..15 sum: packets=%llu  bytes=%llu", static_cast<unsigned long long>(xdp_pass_pkts_ / 7ULL), static_cast<unsigned long long>((xdp_pass_pkts_ / 7ULL) * 512ULL));
                dump_lines = {l0, l1, l2, L"Found 8 per-CPU array slots (16 cores online · lock-free)."};
            } else {
                dump_lines = {
                    L"map_id=" + std::to_wstring(104 + smap * 2) + L"  " + std::wstring(kMapNames[smap]) + L"  btf_key_type_id=412  btf_value_type_id=418",
                    L"entry[0]: key=c2 1a 87 58 01 bb 00 00   val=00 00 4a 91 00 00 01 f4  (tokens=500, ts_ns=4819204112)",
                    L"entry[1]: key=2d 8e d4 3d 00 16 00 00   val=00 00 00 00 00 00 00 00  (rate_exceeded -> DROP)",
                    L"entry[2]: key=b9 2c 0c 5b 01 bb 00 00   val=00 01 9c 20 00 00 0f a0  (syn_cookie_valid=1)",
                    L"Ring/Hash utilization: 18.4% · 0 lookup failures · 0 allocation drops.",
                };
            }
            for (const auto& ln : dump_lines) {
                if (cy + 15.0f > y2 + p2_h - 3.0f) break;
                const bool is_drop = ln.find(L"DROP") != std::wstring::npos;
                ctx.text(ln, ctx.mono_xs, pad + 10.0f, cy, w - 20.0f, 15.0f, is_drop ? kRed : kCyan);
                cy += 15.0f;
            }
        } else {
            static constexpr const wchar_t* kBpf[] = {
                L"   0: (61) r2 = *(u32 *)(r1 +0)            ; ctx->data (mlx5_core rx_desc)",
                L"   1: (61) r3 = *(u32 *)(r1 +4)            ; ctx->data_end",
                L"   2: (bf) r4 = r2  |  (07) r4 += 34       ; bounds check eth+iphdr (34B)",
                L"   4: (2d) if r4 > r3 goto pc+28           ; return XDP_PASS if truncated",
                L"   5: (71) r5 = *(u8 *)(r2 +12)            ; eth->h_proto == htons(ETH_P_IP)",
                L"   7: (61) r6 = *(u32 *)(r2 +26)           ; iph->saddr -> stack[-8]",
                L"   9: (18) r1 = map[id:104]                ; bpf_map_lookup_elem(&xdp_block_v4_lpm, &key)",
                L"  11: (85) call bpf_map_lookup_elem#1      ; O(32) radix LPM lookup",
                L"  12: (15) if r0 == 0x0 goto pc+6          ; not blacklisted -> check syn_cookie_state",
                L"  14: (b7) r0 = 1                          ; XDP_DROP (mitigated at driver ring)",
            };
            for (const wchar_t* ln : kBpf) {
                if (cy + 14.5f > y2 + p2_h - 3.0f) break;
                const bool is_drop = std::wstring_view(ln).find(L"XDP_DROP") != std::wstring_view::npos;
                const bool is_call = std::wstring_view(ln).find(L"call ") != std::wstring_view::npos;
                ctx.text(ln, ctx.mono_xs, pad + 10.0f, cy, w - 20.0f, 14.5f, is_drop ? kRed : (is_call ? kAmber : kGreen));
                cy += 14.5f;
            }
        }
        ctx.pop_clip();
    }
}

// ==================== 16. BMC / IPMI 42U RACK DCIM CONSOLE ====================
void LiveSceneSession::render_bmc_ipmi_rack(const LiveDrawCtx& ctx) {
    const auto& pal = *ctx.pal;
    const auto& e = env();
    const float top = 28.0f;
    const float bot = ctx.height - 21.0f;
    const float pad = 4.0f;
    const float w = ctx.width - pad * 2.0f;
    const float h = bot - top - pad * 2.0f;
    const float rack_w = std::clamp(w * 0.28f, 270.0f, 350.0f);
    const float main_x = pad + rack_w + pad;
    const float main_w = w - rack_w - pad;
    const float y0 = top + pad;

    // --- Left: Interactive 42U Server Rack Elevation ---
    ctx.panel_box(pad, y0, rack_w, h, L"Rack R14 (42U) :: " + std::wstring(e.region), L"Cage B-04", active_pane_ == 0, 0);
    struct RackUnit { int u; int hw_class; const wchar_t* model; const wchar_t* role; const wchar_t* ip_s; int watts; };
    // hw_class: 0=Server, 1=Switch/Router, 2=HSM, 3=PDU
    static constexpr RackUnit kUnits[16] = {
        {42, 1, L"Arista 7050SX3",    L"tor-sw-01 (25G)",   L".99.1",  195},
        {40, 1, L"Arista 7050SX3",    L"tor-sw-02 (25G)",   L".99.2",  192},
        {38, 0, L"Dell R760 (2U)",    L"pve-node-01",       L".99.11", 512},
        {36, 0, L"Dell R760 (2U)",    L"pve-node-02",       L".99.12", 540},
        {34, 0, L"Dell R760 (2U)",    L"pve-node-03",       L".99.13", 488},
        {32, 0, L"Dell R760 (2U)",    L"pve-node-04 (DR)",  L".99.14", 442},
        {30, 0, L"Supermicro 2U",     L"ceph-nvme-01",      L".99.21", 618},
        {28, 0, L"Supermicro 2U",     L"ceph-nvme-02",      L".99.22", 645},
        {26, 0, L"Supermicro 2U",     L"ceph-nvme-03",      L".99.23", 594},
        {24, 0, L"Supermicro 2U",     L"ceph-nvme-04",      L".99.24", 602},
        {22, 0, L"Dell R760xa",       L"pg16-primary-01",   L".99.31", 568},
        {20, 0, L"Dell R760xa",       L"pg16-replica-02",   L".99.32", 524},
        {18, 1, L"Juniper MX204",     L"cr01-fra-core",     L".99.41", 310},
        {16, 1, L"Juniper MX204",     L"cr02-fra-core",     L".99.42", 308},
        {14, 2, L"Thales Luna A790",  L"hsm-pki-01",        L".99.51", 118},
        {12, 3, L"APC AP8953 PDU",    L"pdu-a / pdu-b",     L".99.60",  24},
    };
    {
        const float ox = pad + 8.0f, oy = y0 + 26.0f;
        const float uh = (h - 32.0f) / 16.0f;
        for (int i = 0; i < 16; ++i) {
            const float uy = oy + static_cast<float>(i) * uh;
            const float temp = rack_temps_[static_cast<std::size_t>(i)];
            const std::uint32_t led = temp > 58.0f ? kAmber : kGreen;
            const bool sel = (selected_node_ % 16 == i);
            const bool hov = ctx.hovered(ox, uy, rack_w - 16.0f, uh - 2.0f);
            const float ps = pulse_strength(-1, -1, i);
            ctx.fill_rect(ox, uy, rack_w - 16.0f, uh - 2.0f, sel ? pal.bg_row_sel : (hov ? pal.bg_header_active : pal.bg_void));
            if (ps > 0.05f) ctx.fill_rect(ox, uy, rack_w - 16.0f, uh - 2.0f, pulse_.color, 0.24f * ps);
            ctx.draw_rect(ox, uy, rack_w - 16.0f, uh - 2.0f, sel ? kTextBright : (hov ? pal.accent_primary : pal.border_dim), (sel || ps > 0.1f) ? 1.4f : 1.0f);
            wchar_t ul[16]{}, rt[24]{};
            std::swprintf(ul, std::size(ul), L"U%02d", kUnits[i].u);
            std::swprintf(rt, std::size(rt), L"%.0fC · %dW", temp, kUnits[i].watts);
            ctx.text(ul, ctx.mono_xs, ox + 5.0f, uy, 28.0f, uh - 2.0f, kTextDim);
            ctx.circle(ox + 37.0f, uy + (uh - 2.0f) * 0.5f, 2.8f, led);
            ctx.text(kUnits[i].role, ctx.mono_bold, ox + 45.0f, uy, rack_w - 138.0f, uh - 2.0f, sel ? kTextBright : kTextNormal);
            ctx.text(rt, ctx.mono_xs, ox + rack_w - 94.0f, uy, 74.0f, uh - 2.0f, led, 1.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
            ctx.add_hit(ox, uy, rack_w - 16.0f, uh - 2.0f, HitKind::select_node, i, 0);
        }
    }

    const int su = selected_node_ % 16;
    const float top_h = std::floor(h * 0.56f);
    const float bot_h = h - top_h - pad;
    const float y1 = y0 + top_h + pad;

    // --- Right Top: Hardware-Class-Accurate IPMI/SNMP SDR Sensors + PDU Feed A/B Telemetry ---
    ctx.panel_box(main_x, y0, main_w, top_h,
                  L"IPMI / Sensor SDR :: U" + std::to_wstring(kUnits[su].u) + L" " + kUnits[su].role + L" (" + kUnits[su].model + L")",
                  L"MGMT " + std::wstring(e.subnet) + kUnits[su].ip_s, active_pane_ == 1, 1, 86.0f);
    ctx.action_btn(main_x + main_w - 82.0f, y0 + 3.0f, 76.0f, 15.0f, L"Rescan SDR", pal.accent_primary, HitKind::trigger_action, 8);
    {
        const float px = main_x + 10.0f, pw = main_w - 20.0f;
        // PDU power cards
        const float pdu_w = (pw - 10.0f) * 0.5f;
        wchar_t pa[80]{}, pb[80]{};
        std::swprintf(pa, std::size(pa), L"PDU Feed A (230V)   %.2f kW / %.1f A   PF 0.99", pdu_kw_a_, pdu_kw_a_ * 4.35f);
        std::swprintf(pb, std::size(pb), L"PDU Feed B (230V)   %.2f kW / %.1f A   PF 0.98", pdu_kw_b_, pdu_kw_b_ * 4.35f);
        ctx.fill_rect(px, y0 + 27.0f, pdu_w, 26.0f, pal.bg_void);
        ctx.draw_rect(px, y0 + 27.0f, pdu_w, 26.0f, pal.border_dim);
        ctx.text(pa, ctx.mono_xs, px + 8.0f, y0 + 27.0f, pdu_w - 16.0f, 16.0f, kGreen);
        ctx.meter_bar(px + 8.0f, y0 + 45.0f, pdu_w - 16.0f, 4.0f, pdu_kw_a_ / 7.4f, kGreen);

        ctx.fill_rect(px + pdu_w + 10.0f, y0 + 27.0f, pdu_w, 26.0f, pal.bg_void);
        ctx.draw_rect(px + pdu_w + 10.0f, y0 + 27.0f, pdu_w, 26.0f, pal.border_dim);
        ctx.text(pb, ctx.mono_xs, px + pdu_w + 18.0f, y0 + 27.0f, pdu_w - 16.0f, 16.0f, kCyan);
        ctx.meter_bar(px + pdu_w + 18.0f, y0 + 45.0f, pdu_w - 16.0f, 4.0f, pdu_kw_b_ / 7.4f, kCyan);

        // Sensor table
        float cy = y0 + 60.0f;
        ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 16.0f, pal.bg_header);
        ctx.text(L"SENSOR ID             READING        LOWER    UPPER    STATUS", ctx.mono_xs, px, cy, pw, 16.0f, pal.accent_primary);
        cy += 17.0f;

        const float base_t = rack_temps_[static_cast<std::size_t>(su)];
        wchar_t t1[24]{}, t2[24]{}, f1[24]{}, f2[24]{}, pw1[24]{}, amp1[24]{}, amp2[24]{};
        std::swprintf(t1, std::size(t1), L"%.1f C", base_t + 12.0f);
        std::swprintf(t2, std::size(t2), L"%.1f C", base_t + 14.2f);
        std::swprintf(f1, std::size(f1), L"%d RPM", 6600 + static_cast<int>(base_t * 18.0f + fan_boost_rpm_));
        std::swprintf(f2, std::size(f2), L"%d RPM", 6720 + static_cast<int>(base_t * 17.0f + fan_boost_rpm_));
        std::swprintf(pw1, std::size(pw1), L"%d W", kUnits[su].watts);
        std::swprintf(amp1, std::size(amp1), L"%.2f A", pdu_kw_a_ * 1.45f);
        std::swprintf(amp2, std::size(amp2), L"%.2f A", pdu_kw_b_ * 1.45f);

        struct SdrRow { const wchar_t* id; std::wstring val; const wchar_t* lo; const wchar_t* hi; const wchar_t* st; std::uint32_t col; };
        std::vector<SdrRow> sdr;
        const int hwc = kUnits[su].hw_class;
        if (hwc == 1) {
            // Network Switch / Core Router sensors
            sdr = {
                {L"Switch_ASIC_Temp",    t1,           L"10 C",    L"90 C",    L"ok", kGreen},
                {L"Board_Inlet_Temp",    L"22.8 C",    L"5 C",     L"48 C",    L"ok", kGreen},
                {L"QSFP28_et48_TxDOM",   L"-1.42 dBm", L"-8.0 dBm",L"+3.0 dBm",L"ok", kCyan},
                {L"QSFP28_et48_RxDOM",   L"-2.88 dBm", L"-10 dBm", L"+3.0 dBm",L"ok", kCyan},
                {L"QSFP28_et49_RxDOM",   L"-3.14 dBm", L"-10 dBm", L"+3.0 dBm",L"ok", kCyan},
                {L"FanTray_1_Tach",      f1,           L"2000",    L"16000",   L"ok", kTextNormal},
                {L"FanTray_2_Tach",      f2,           L"2000",    L"16000",   L"ok", kTextNormal},
                {L"PSU_A_B_Redundancy",  pw1,          L"40 W",    L"750 W",   L"ok", kGreen},
                {L"Port_CRC_FEC_Errors", L"0 / 0",     L"0",       L"10",      L"ok", kGreen},
            };
        } else if (hwc == 2) {
            // Thales Luna HSM sensors
            sdr = {
                {L"Crypto_ASIC_Temp",    t1,           L"10 C",    L"75 C",    L"ok", kGreen},
                {L"Chassis_Tamper_Mesh", L"CLOSED",    L"n/a",     L"n/a",     L"ok", kGreen},
                {L"FIPS_140_3_Level3",   L"ENFORCED",  L"n/a",     L"n/a",     L"ok", kCyan},
                {L"Zeroize_Batt_3V",     L"3.08 V",    L"2.70 V",  L"3.30 V",  L"ok", kGreen},
                {L"PKCS11_Sign_Queue",   L"4 ops",     L"0",       L"256",     L"ok", kTextNormal},
                {L"HSM_Fan_1_Tach",      f1,           L"1800",    L"12000",   L"ok", kCyan},
                {L"PSU_Input_Power",     pw1,          L"20 W",    L"300 W",   L"ok", kGreen},
                {L"Audit_Log_HMAC",      L"VERIFIED",  L"n/a",     L"n/a",     L"ok", kGreen},
            };
        } else if (hwc == 3) {
            // APC 3-Phase Rack PDU sensors
            sdr = {
                {L"Phase_L1_Current",    amp1,         L"0.0 A",   L"32.0 A",  L"ok", kGreen},
                {L"Phase_L2_Current",    amp2,         L"0.0 A",   L"32.0 A",  L"ok", kGreen},
                {L"Phase_L3_Current",    L"6.42 A",    L"0.0 A",   L"32.0 A",  L"ok", kGreen},
                {L"Line_Voltage_RMS",    L"231.4 V",   L"207 V",   L"253 V",   L"ok", kCyan},
                {L"Breaker_Bank_1",      L"CLOSED",    L"n/a",     L"n/a",     L"ok", kGreen},
                {L"Breaker_Bank_2",      L"CLOSED",    L"n/a",     L"n/a",     L"ok", kGreen},
                {L"Rack_Ambient_Temp",   L"21.2 C",    L"15 C",    L"32 C",    L"ok", kTextNormal},
                {L"Rack_Rel_Humidity",   L"44.5 %RH",  L"25 %",    L"65 %",    L"ok", kTextNormal},
            };
        } else {
            // Server (Dell R760 / Supermicro 2U) sensors
            sdr = {
                {L"Inlet_Temp",        L"21.5 C",  L"10 C",   L"42 C",   L"ok", kGreen},
                {L"Exhaust_Temp",      L"34.2 C",  L"10 C",   L"65 C",   L"ok", kGreen},
                {L"CPU1_Package_Temp", t1,         L"10 C",   L"85 C",   base_t > 58.0f ? L"nc" : L"ok", base_t > 58.0f ? kAmber : kGreen},
                {L"CPU2_Package_Temp", t2,         L"10 C",   L"85 C",   base_t > 58.0f ? L"nc" : L"ok", base_t > 58.0f ? kAmber : kGreen},
                {L"SYS_FAN1_TACH",     f1,         L"1200",   L"14000",  L"ok", kCyan},
                {L"SYS_FAN2_TACH",     f2,         L"1200",   L"14000",  L"ok", kCyan},
                {L"PSU1_Input_Power",  pw1,        L"20 W",   L"1400 W", L"ok", kGreen},
                {L"VR_CPU1_VDDCR",     L"1.124 V", L"0.85 V", L"1.45 V", L"ok", kTextNormal},
                {L"EDAC_DDR5_ECC_UE",  L"0 errors",L"0",      L"1",      L"ok", kGreen},
            };
        }
        const int sdr_scroll = std::clamp(scroll_offset_[1], 0, std::max(0, static_cast<int>(sdr.size()) - 5));
        for (int i = sdr_scroll; i < static_cast<int>(sdr.size()); ++i) {
            if (cy + 16.0f > y0 + top_h - 4.0f) break;
            if ((i % 2) == 1) ctx.fill_rect(main_x + 2.0f, cy, main_w - 4.0f, 16.0f, pal.bg_row_alt);
            wchar_t row[160]{};
            std::swprintf(row, std::size(row), L"%-21ls %-14ls %-8ls %-8ls %ls",
                          sdr[static_cast<std::size_t>(i)].id, sdr[static_cast<std::size_t>(i)].val.c_str(),
                          sdr[static_cast<std::size_t>(i)].lo, sdr[static_cast<std::size_t>(i)].hi,
                          sdr[static_cast<std::size_t>(i)].st);
            ctx.text(row, ctx.mono_xs, px, cy, pw, 16.0f, sdr[static_cast<std::size_t>(i)].col);
            cy += 16.0f;
        }
    }

    // --- Right Bottom: IPMI SEL & Serial-over-LAN ---
    const float sel_w = std::floor(main_w * 0.52f);
    const float sol_w = main_w - sel_w - pad;
    ctx.panel_box(main_x, y1, sel_w, bot_h, L"ipmitool sel elist :: System Event Log", std::to_wstring(sel_entries_.size()) + L" / 4096 entries", active_pane_ == 2, 2);
    {
        ctx.push_clip(main_x + 2.0f, y1 + 22.0f, sel_w - 4.0f, bot_h - 24.0f);
        float cy = y1 + 25.0f;
        const int sel_scroll = std::clamp(scroll_offset_[2], 0, std::max(0, static_cast<int>(sel_entries_.size()) - 4));
        for (int i = sel_scroll; i < static_cast<int>(sel_entries_.size()); ++i) {
            if (cy + 15.5f > y1 + bot_h - 3.0f) break;
            if ((i % 2) == 1) ctx.fill_rect(main_x + 2.0f, cy, sel_w - 4.0f, 15.5f, pal.bg_row_alt);
            const auto& entry = sel_entries_[static_cast<std::size_t>(i)];
            ctx.text(entry, ctx.mono_xs, main_x + 8.0f, cy, sel_w - 16.0f, 15.5f,
                     entry.find(L"ECC") != std::wstring::npos || entry.find(L"Override") != std::wstring::npos ? kAmber : kTextNormal);
            cy += 15.5f;
        }
        ctx.pop_clip();
    }

    const float sol_x = main_x + sel_w + pad;
    ctx.panel_box(sol_x, y1, sol_w, bot_h, L"Serial-over-LAN (ttyS1 115200 8N1)", L"SOL session active", active_pane_ == 3, 3);
    {
        ctx.push_clip(sol_x + 2.0f, y1 + 22.0f, sol_w - 4.0f, bot_h - 24.0f);
        const int max_rows = std::max(1, static_cast<int>((bot_h - 28.0f) / 14.5f));
        const int total = static_cast<int>(logs_.size());
        const int end_i = std::max(0, total - std::clamp(scroll_offset_[3], 0, std::max(0, total - max_rows)));
        const int start_i = std::max(0, end_i - max_rows);
        float cy = y1 + 25.0f;
        for (int i = start_i; i < end_i; ++i) {
            const auto& l = logs_[static_cast<std::size_t>(i)];
            ctx.text(L"[" + l.timestamp + L"] " + l.unit + L": " + l.message, ctx.mono_xs, sol_x + 8.0f, cy, sol_w - 16.0f, 14.5f, l.level_color);
            cy += 14.5f;
        }
        ctx.pop_clip();
    }
}

} // namespace bosskey::win

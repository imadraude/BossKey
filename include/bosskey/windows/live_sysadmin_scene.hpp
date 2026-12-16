#pragma once
#ifndef _WIN32
#error "bosskey/windows/live_sysadmin_scene.hpp is Windows-only"
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "bosskey/boss_key.hpp"
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bosskey::win {

// Human-readable Ukrainian labels for UI settings.
[[nodiscard]] const wchar_t* live_scene_display_name(boss_key::LiveSceneKind kind) noexcept;
[[nodiscard]] const wchar_t* live_scene_short_desc(boss_key::LiveSceneKind kind) noexcept;

namespace live_detail {

// Base accent constants (used as defaults and semantic colors).
inline constexpr std::uint32_t kBgVoid       = 0x090C11u;
inline constexpr std::uint32_t kBgBase       = 0x0D1117u;
inline constexpr std::uint32_t kBgPanel      = 0x11161Fu;
inline constexpr std::uint32_t kBgHeader     = 0x161D29u;
inline constexpr std::uint32_t kBgRowAlt     = 0x131924u;
inline constexpr std::uint32_t kBgRowSel     = 0x1C2E45u;
inline constexpr std::uint32_t kBgRowHover   = 0x182231u;
inline constexpr std::uint32_t kBorderDim    = 0x202A3Au;
inline constexpr std::uint32_t kBorderActive = 0x38BDF8u;
inline constexpr std::uint32_t kBorderGrid   = 0x1A2230u;

inline constexpr std::uint32_t kTextBright   = 0xE6EDF3u;
inline constexpr std::uint32_t kTextNormal   = 0xB8C4D4u;
inline constexpr std::uint32_t kTextMuted    = 0x768599u;
inline constexpr std::uint32_t kTextDim      = 0x4E5B6Eu;

inline constexpr std::uint32_t kGreen        = 0x22C55Eu;
inline constexpr std::uint32_t kGreenSoft    = 0x122B20u;
inline constexpr std::uint32_t kCyan         = 0x06B6D4u;
inline constexpr std::uint32_t kSky          = 0x38BDF8u;
inline constexpr std::uint32_t kBlueSoft     = 0x13263Cu;
inline constexpr std::uint32_t kAmber        = 0xF59E0Bu;
inline constexpr std::uint32_t kAmberSoft    = 0x2C2111u;
inline constexpr std::uint32_t kOrange       = 0xFB923Cu;
inline constexpr std::uint32_t kRed          = 0xEF4444u;
inline constexpr std::uint32_t kRedSoft      = 0x31151Bu;
inline constexpr std::uint32_t kPurple       = 0xA855F7u;
inline constexpr std::uint32_t kPurpleSoft   = 0x241636u;
inline constexpr std::uint32_t kTeal         = 0x14B8A6u;

struct LivePalette {
    const wchar_t* name;
    std::uint32_t bg_void;
    std::uint32_t bg_panel;
    std::uint32_t bg_header;
    std::uint32_t bg_header_active;
    std::uint32_t bg_row_alt;
    std::uint32_t bg_row_sel;
    std::uint32_t border_dim;
    std::uint32_t border_active;
    std::uint32_t accent_primary;
    std::uint32_t accent_secondary;
};

struct LiveEnvProfile {
    const wchar_t* cluster;
    const wchar_t* fqdn;
    const wchar_t* subnet;
    const wchar_t* asn;
    const wchar_t* region;
    const wchar_t* domain;
};

inline constexpr int kPaletteCount = 6;
inline constexpr int kEnvProfileCount = 8;
inline constexpr std::array<int, 4> kGrafanaSpanMinutes{15, 60, 360, 1440};
inline constexpr int kGrafanaSampleSeconds = 30;

[[nodiscard]] inline std::span<const float> grafana_series_window(
    std::span<const float> history, int span_minutes) noexcept {
    const auto count = static_cast<std::size_t>(span_minutes * 60 / kGrafanaSampleSeconds) + 1;
    return history.size() > count ? history.last(count) : history;
}

[[nodiscard]] const LivePalette& get_palette(int index) noexcept;
[[nodiscard]] const LiveEnvProfile& get_env_profile(int index) noexcept;

    enum class HitKind : int {
        none = 0,
        select_pane,
        select_row,
        select_tab,
        select_timeframe,
        toggle_pause,
        toggle_tree,
        flame_zoom,
        flame_reset,
        select_node,
        run_cmd_btn,
        cycle_scene,
        cycle_palette,
        cycle_env,
        toggle_console,
        toggle_raw_input,
        edit_packet_filter,
        trigger_action,
        run_macro_cmd,
        panel_action,
        drag_panel,
        drag_console,
        select_editor_line,
        edit_workspace_bar,
        select_chrome_tab,
        select_status_tab,
        wireshark_menu,
        select_xdp_stage,
        select_rss_queue,
    };

    enum class CursorKind : int {
        arrow = 0,
        hand,
        ibeam,
        size_ns,
        size_all,
    };

struct HitZone {
    D2D1_RECT_F rect{};
    HitKind kind = HitKind::none;
    int arg0 = 0;
    int arg1 = 0;
};

struct PacketEntry {
    std::uint32_t number = 0;
    double rel_time = 0.0;
    std::wstring arrival_time;
    std::uint8_t ip_ver = 4;
    std::uint8_t l4_proto = 6; // 6=TCP, 17=UDP, 89=OSPF, 58=ICMPv6
    std::uint16_t src_port = 0;
    std::uint16_t dst_port = 0;
    std::wstring src;
    std::wstring dst;
    std::wstring proto;
    std::uint16_t length = 0;
    std::wstring info;
    std::uint32_t row_tint = 0;
    std::uint32_t proto_color = kSky;
    std::array<std::uint8_t, 64> bytes{};
};

struct IdsEvent {
    std::wstring timestamp;
    std::wstring severity; // CRIT / HIGH / MED / LOW
    std::uint32_t sev_color = kAmber;
    std::wstring rule_id;
    std::wstring signature;
    std::wstring src_ip;
    std::wstring geo;
    std::wstring dst_port;
    std::wstring action; // DROP / BLOCK / ALERT
    std::wstring json_summary;
};

struct LogLine {
    std::wstring timestamp;
    std::wstring unit;
    std::wstring level;
    std::uint32_t level_color = kGreen;
    std::wstring message;
};

struct ConsoleLine {
    std::wstring text;
    std::uint32_t color = kTextNormal;
};

struct ConsoleProfile {
    const wchar_t* title;
    const wchar_t* user;
    const wchar_t* host_role;
    const wchar_t* directory;
    const wchar_t* quick_label;
    const wchar_t* quick_command;
    std::uint32_t accent;
    bool dock_right = false;
};

struct LiveProcEntry {
    int pid = 0;
    std::wstring user;
    std::wstring res;
    float cpu = 0.0f;
    float mem = 0.0f;
    std::wstring cmd;
};

struct LivePodEntry {
    std::wstring ns;
    std::wstring name;
    std::wstring ready;
    std::wstring status;
    std::uint32_t col = kGreen;
    int restarts = 0;
    std::wstring res;
    std::wstring ip_s;
    std::wstring node;
};

struct LiveAlertEntry {
    std::wstring state;
    std::uint32_t col = kAmber;
    std::wstring name;
    std::wstring detail;
};

struct LiveNftRule {
    int handle = 0;
    std::wstring chain;
    std::wstring action;
    std::uint32_t col = kGreen;
    std::uint64_t packets = 0;
    std::uint64_t bytes = 0;
    std::wstring expr;
};

struct LiveCertEntry {
    std::wstring serial;
    std::wstring cn;
    std::wstring alg;
    std::wstring ttl;
    std::wstring status;
    std::uint32_t col = kGreen;
    std::wstring fp;
};

struct LiveSqlQuery {
    int pid = 0;
    std::wstring user;
    std::wstring state;
    std::wstring wait;
    float ms = 0.0f;
    std::wstring query;
    std::wstring plan1;
    std::wstring plan2;
};

struct FlameNode {
    int depth = 0;
    float x0 = 0.0f; // normalized [0..1]
    float x1 = 1.0f;
    std::wstring symbol;
    float pct = 0.0f;
    std::uint32_t color = kOrange;
};

struct LiveDrawCtx {
    ID2D1HwndRenderTarget* rt = nullptr;
    IDWriteFactory* dwrite = nullptr;
    IDWriteTextFormat* mono_xs = nullptr;
    IDWriteTextFormat* mono_sm = nullptr;
    IDWriteTextFormat* mono_md = nullptr;
    IDWriteTextFormat* mono_bold = nullptr;
    IDWriteTextFormat* ui_sm = nullptr;
    IDWriteTextFormat* ui_bold = nullptr;
    const LivePalette* pal = nullptr;
    std::unordered_map<std::uint32_t, Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>>* brushes = nullptr;
    std::vector<HitZone>* zones = nullptr;
    std::array<D2D1_RECT_F, 4>* pane_rects = nullptr;
    float width = 1280.0f;
    float height = 720.0f;
    float mouse_x = -1.0f;
    float mouse_y = -1.0f;
    bool mouse_pressed = false;

    [[nodiscard]] ID2D1SolidColorBrush* brush(std::uint32_t rgb, float alpha = 1.0f) const noexcept;
    void fill_rect(float x, float y, float w, float h, std::uint32_t rgb, float alpha = 1.0f) const noexcept;
    void draw_rect(float x, float y, float w, float h, std::uint32_t rgb, float stroke = 1.0f, float alpha = 1.0f) const noexcept;
    void fill_round(float x, float y, float w, float h, float r, std::uint32_t rgb, float alpha = 1.0f) const noexcept;
    void draw_round(float x, float y, float w, float h, float r, std::uint32_t rgb, float stroke = 1.0f, float alpha = 1.0f) const noexcept;
    void line(float x1, float y1, float x2, float y2, std::uint32_t rgb, float stroke = 1.0f, float alpha = 1.0f) const noexcept;
    void circle(float cx, float cy, float r, std::uint32_t fill_rgb, std::uint32_t stroke_rgb = 0,
                float stroke_w = 0.0f, float fill_alpha = 1.0f) const noexcept;
    void text(std::wstring_view str, IDWriteTextFormat* fmt, float x, float y, float w, float h,
              std::uint32_t rgb, float alpha = 1.0f,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) const noexcept;
    void pill(float x, float y, float w, float h, std::wstring_view label,
              std::uint32_t bg_rgb, std::uint32_t fg_rgb, float border_alpha = 0.55f) const noexcept;
    void action_btn(float x, float y, float w, float h, std::wstring_view label,
                    std::uint32_t accent_rgb, HitKind kind, int arg0 = 0, int arg1 = 0,
                    bool active = false) const noexcept;
    void meter_bar(float x, float y, float w, float h, float frac, std::uint32_t fill_rgb,
                   std::uint32_t track_rgb = 0x1A2230u) const noexcept;
    void panel_box(float x, float y, float w, float h, std::wstring_view title,
                   std::wstring_view right_badge, bool active, int pane_id,
                   float right_reserve = 0.0f) const noexcept;
    void draw_series(float x, float y, float w, float h,
                     std::span<const float> vals, float max_val,
                     std::uint32_t rgb, float stroke = 1.5f, bool fill_under = true,
                     bool draw_axes = false, const wchar_t* y_unit = L"",
                     int span_minutes = 60) const noexcept;
    void draw_histogram(float x, float y, float w, float h,
                        const std::vector<float>& vals, float max_val,
                        std::uint32_t rgb) const noexcept;
    void draw_win_controls(float right_x, float y, float h) const noexcept;
    void col_sep(float x, float y, float h) const noexcept;
    void add_hit(float x, float y, float w, float h, HitKind kind, int arg0 = 0, int arg1 = 0) const noexcept;
    [[nodiscard]] bool hovered(float x, float y, float w, float h) const noexcept {
        return mouse_x >= x && mouse_x <= x + w && mouse_y >= y && mouse_y <= y + h;
    }
    void push_clip(float x, float y, float w, float h) const noexcept {
        if (rt) rt->PushAxisAlignedClip(D2D1::RectF(x, y, x + w, y + h), D2D1_ANTIALIAS_MODE_ALIASED);
    }
    void pop_clip() const noexcept {
        if (rt) rt->PopAxisAlignedClip();
    }
};

} // namespace live_detail

class LiveSceneSession {
public:
    LiveSceneSession() = default;
    ~LiveSceneSession() { destroy(); }

    LiveSceneSession(const LiveSceneSession&) = delete;
    LiveSceneSession& operator=(const LiveSceneSession&) = delete;

    bool initialize(HWND hwnd, int phys_w, int phys_h,
                    boss_key::LiveSceneKind scene, std::size_t monitor_index, int variant, int layout = -1);
    void destroy() noexcept;

    void set_scene(boss_key::LiveSceneKind scene, int variant, int layout = -1);
    void resize(int phys_w, int phys_h) noexcept;

    bool tick(float dt_sec);
    bool paint();
    [[nodiscard]] bool needs_smooth_animation() const noexcept {
        if (pulse_.ttl > 0.0f || live_op_.active || action_banner_ttl_ > 0.0f || !pending_report_.empty()) {
            return true;
        }
        if (paused_ || scene_ >= boss_key::LiveSceneKind::winbox) return false;
        if (tf_running_ || argocd_syncing_ || bgp_flapping_ || xdp_attack_boost_ > 0.05f) return true;
        return scene_ == boss_key::LiveSceneKind::bgp_topology ||
               scene_ == boss_key::LiveSceneKind::postgres_kafka ||
               scene_ == boss_key::LiveSceneKind::dns_anycast ||
               scene_ == boss_key::LiveSceneKind::otel_tracing ||
               scene_ == boss_key::LiveSceneKind::ebpf_xdp_ddos;
    }

    // Mouse/keyboard interaction handlers (physical client coordinates).
    // Returns true if the hovered interactive hit-zone changed and a repaint is needed.
    bool on_mouse_move(int px, int py) noexcept;
    bool on_mouse_leave() noexcept;
    void set_mouse_pressed(bool pressed) noexcept { mouse_pressed_ = pressed; }
    [[nodiscard]] live_detail::CursorKind cursor_kind() const noexcept;
    void on_left_click(int px, int py);
    void on_double_click(int px, int py);
    void on_right_click(int px, int py);
    void end_drag() noexcept { desk_.drag = 0; mouse_pressed_ = false; }
    [[nodiscard]] bool dragging() const noexcept { return desk_.drag != 0; }
    [[nodiscard]] int desk_layout() const noexcept { return desk_.layout; }
    [[nodiscard]] int workspace_value(int index) const;
    [[nodiscard]] static bool is_gui_typing_scene(boss_key::LiveSceneKind kind) noexcept;
    [[nodiscard]] static bool is_editor_workspace(boss_key::LiveSceneKind kind) noexcept;

    struct ReactionPulse {
        float ttl = 0.0f;
        float duration = 1.1f;
        int pane = -1;
        int row = -1;
        int node = -1;
        std::uint32_t color = live_detail::kCyan;
    };
    struct LiveOpProgress {
        bool active = false;
        float pct = 0.0f;
        float speed = 44.0f;
        std::wstring label;
        std::uint32_t color = live_detail::kCyan;
    };
    struct EditorState {
        int cursor_line = 2;
        int scroll_line = 0;
        bool dirty = false;
        std::array<std::vector<std::wstring>, 24> custom_lines;
        std::wstring typed_target;
        std::size_t typed_pos = 0;
        int query_run_count = 0;
        std::vector<int> snippet_deck;
        std::size_t snippet_pos = 0;
        int snippet_obj = -1;
    };
    struct PveTaskEntry {
        std::wstring time;
        std::wstring node;
        std::wstring user;
        std::wstring type;
        std::wstring target;
        std::wstring status;
        std::uint32_t color = live_detail::kGreen;
    };
    ReactionPulse pulse_;
    LiveOpProgress live_op_;
    EditorState editor_;
    std::wstring workspace_bar_input_;
    bool workspace_bar_focused_ = false;
    int workspace_sort_mode_ = 0; // 0=default, 1=value desc, 2=value asc, 3=name
    std::array<int, 24> kanban_stage_{};
    std::array<bool, 24> merge_resolved_{};
    std::deque<std::wstring> workspace_activity_;
    int postman_req_seq_ = 0;
    std::wstring postman_last_url_;
    float net_packet_phase_ = 0.0f;
    int xdp_selected_stage_ = -1;
    int xdp_selected_queue_ = -1;
    std::vector<std::wstring> xdp_blocked_cidrs_;
    std::vector<PveTaskEntry> pve_tasks_;
    void trigger_visual_pulse(int pane, int row, int node, std::uint32_t color, std::wstring banner = {}) noexcept;
    void start_live_op(std::wstring label, std::uint32_t color = live_detail::kCyan, float speed = 44.0f);
    void push_workspace_activity(std::wstring msg);
    [[nodiscard]] float pulse_strength(int pane, int row = -1, int node = -1) const noexcept;
    struct Desk {
        int layout = 0;
        int drag = 0;
        float dx = 0, dy = 0;
        D2D1_POINT_2F panel{-1,-1}, menu{-1,-1};
        float terminal_height = 0;
        bool expanded = true, editing = false;
        std::array<bool, 6> folded{};
        int edit_row = 0;
        std::wstring draft;
        std::array<std::wstring, 24> notes;
        std::array<std::optional<int>, 24> values{};
    };
    Desk desk_;
    void on_mouse_wheel(int px, int py, int delta_notches);
    void on_key_down(WPARAM vk);
    void on_char(wchar_t ch);

    [[nodiscard]] boss_key::LiveSceneKind scene() const noexcept { return scene_; }
    [[nodiscard]] int variant() const noexcept { return variant_; }
    [[nodiscard]] int palette_index() const noexcept { return palette_idx_; }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] bool console_open() const noexcept { return console_open_; }
    [[nodiscard]] std::uint64_t tick_count() const noexcept { return tick_count_; }

    // Scene renderers (scenes_a.cpp: 1..4, scenes_b.cpp: 5..8, scenes_c.cpp: 9..12, scenes_d.cpp: 13..16).
    void render_tmux_sre(const live_detail::LiveDrawCtx& ctx);
    void render_wireshark_dpi(const live_detail::LiveDrawCtx& ctx);
    void render_noc_grafana(const live_detail::LiveDrawCtx& ctx);
    void render_proxmox_ceph(const live_detail::LiveDrawCtx& ctx);
    void render_siem_soc(const live_detail::LiveDrawCtx& ctx);
    void render_bgp_topology(const live_detail::LiveDrawCtx& ctx);
    void render_postgres_kafka(const live_detail::LiveDrawCtx& ctx);
    void render_perf_flamegraph(const live_detail::LiveDrawCtx& ctx);
    void render_argocd_gitops(const live_detail::LiveDrawCtx& ctx);
    void render_ceph_nvme_san(const live_detail::LiveDrawCtx& ctx);
    void render_dns_anycast(const live_detail::LiveDrawCtx& ctx);
    void render_terraform_ansible(const live_detail::LiveDrawCtx& ctx);
    void render_otel_tracing(const live_detail::LiveDrawCtx& ctx);
    void render_vault_pki_hsm(const live_detail::LiveDrawCtx& ctx);
    void render_ebpf_xdp_ddos(const live_detail::LiveDrawCtx& ctx);
    void render_bmc_ipmi_rack(const live_detail::LiveDrawCtx& ctx);

    // Public environment accessors for scene renderers.
    [[nodiscard]] const live_detail::LiveEnvProfile& env() const noexcept;
    [[nodiscard]] std::wstring cluster_name() const;
    [[nodiscard]] std::wstring host_fqdn() const;
    [[nodiscard]] static std::wstring current_clock_hms();
    [[nodiscard]] static std::wstring current_clock_hms_ms();
    [[nodiscard]] static std::wstring current_date_iso();
    [[nodiscard]] static std::wstring relative_clock_hms(int seconds_ago);
    [[nodiscard]] static std::wstring format_lsn(std::uint64_t lsn);

    void push_console_line(std::wstring text, std::uint32_t color = live_detail::kTextNormal);
    void push_custom_log(std::wstring unit, std::wstring level, std::uint32_t color, std::wstring msg);

    // State accessible to scene renderers.
    boss_key::LiveSceneKind scene_ = boss_key::LiveSceneKind::tmux_sre;
    std::size_t monitor_index_ = 0;
    int variant_ = 0;
    int palette_idx_ = 0;
    int env_idx_ = 0;
    void render_workspace(const live_detail::LiveDrawCtx& ctx);
    void workspace_command(std::wstring_view command);
    int workspace_frame_ = 0;
    float workspace_time_ = 0;
    float elapsed_ = 0.0f;
    std::uint64_t tick_count_ = 0;
    bool paused_ = false;
    bool console_open_ = false;
    bool raw_typing_mode_ = false;
    std::wstring active_filter_;
    std::vector<std::wstring> cmd_history_;
    std::vector<std::wstring> reports_;
    std::deque<live_detail::ConsoleLine> pending_report_;
    int report_base_ = 0;
    float report_delay_ = 0;
    std::vector<int> cmd_deck_;
    std::size_t cmd_deck_pos_ = 0;
    int cmd_history_pos_ = -1;
    bool bgp_flapping_ = false;
    float bgp_flap_timer_ = 0.0f;
    float xdp_attack_boost_ = 0.0f;
    float fan_boost_rpm_ = 0.0f;
    int otel_trace_seq_ = 1;

    // Live mutable collections modified by ticks, clicks and CLI commands
    std::vector<live_detail::LiveProcEntry> procs_;
    std::vector<live_detail::LivePodEntry> pods_;
    std::vector<live_detail::LiveAlertEntry> alerts_;
    std::vector<live_detail::LiveNftRule> nft_rules_;
    std::vector<live_detail::LiveCertEntry> certs_;
    std::vector<live_detail::LiveSqlQuery> sql_queries_;
    std::deque<std::wstring> sel_entries_;
    std::vector<std::wstring> tf_plan_lines_;

    int active_pane_ = 0;
    int timeframe_idx_ = 1; // 0=15m, 1=1h, 2=6h, 3=24h
    int active_tab_ = 0;    // scene-specific sub-tab (e.g., Manifest/Diff, Sort CPU/MEM, etc.)
    int selected_node_ = 0;
    int sort_mode_ = 0;     // 0=CPU, 1=MEM, 2=PID
    std::array<int, 4> selected_row_{0, 0, 0, 0};
    std::array<int, 4> scroll_offset_{0, 0, 0, 0};
    std::array<bool, 6> tree_expanded_{true, true, true, true, false, false};

    // Flamegraph interactive zoom
    int flame_zoom_depth_ = 0;
    float flame_zoom_x0_ = 0.0f;
    float flame_zoom_x1_ = 1.0f;
    int flame_profile_ = 0;
    std::vector<live_detail::FlameNode> flame_nodes_;

    // Interactive action states for scenes 9..16
    bool argocd_syncing_ = false;
    float argocd_sync_pct_ = 100.0f;
    int argocd_rev_ = 4821;
    std::array<float, 24> osd_temps_{};
    std::array<float, 24> osd_iops_{};
    std::array<float, 8> dns_qps_{};
    std::array<float, 8> dns_rtts_{};
    std::uint32_t dns_zone_serial_ = 2026120901u;
    bool tf_running_ = false;
    bool tf_applied_once_ = false;
    float tf_apply_pct_ = 72.0f;
    std::array<float, 24> host_deploy_pct_{};
    int vault_key_ver_ = 14;
    int vault_leases_ = 1842;
    std::uint64_t xdp_drop_pkts_ = 482910412ULL;
    std::uint64_t xdp_pass_pkts_ = 918204112ULL;
    bool xdp_show_map_dump_ = false;
    int otel_trace_idx_ = 0;
    std::array<float, 16> rss_queues_{};
    std::array<float, 16> rack_temps_{};
    float pdu_kw_a_ = 4.62f;
    float pdu_kw_b_ = 4.48f;
    std::wstring action_banner_;
    float action_banner_ttl_ = 0.0f;

    // Telemetry series & dynamic streams
    std::array<float, 24> cpu_cores_{};
    std::vector<float> series_cpu_;
    std::vector<float> series_mem_;
    std::vector<float> series_net_rx_;
    std::vector<float> series_net_tx_;
    std::vector<float> series_lat_p99_;
    std::vector<float> series_lat_p50_;
    std::vector<float> series_iops_;
    std::vector<float> series_err_;
    std::vector<float> series_siem_;
    std::array<float, 36> node_loads_{};
    std::array<std::uint64_t, 10> nft_packets_{};
    std::array<std::uint64_t, 10> nft_bytes_{};
    std::array<float, 8> kafka_lags_{};
    float zfs_scrub_pct_ = 64.2f;
    float backup_pct_ = 41.8f;
    std::uint64_t wal_lsn_ = 0x4A91F84C00ULL;
    std::uint64_t wal_lag_bytes_ = 14336;
    std::uint32_t next_pkt_num_ = 4120;

    std::deque<live_detail::LogLine> logs_;
    std::deque<live_detail::PacketEntry> packets_;
    std::deque<live_detail::IdsEvent> ids_events_;
    std::deque<std::wstring> cli_history_;
    std::deque<live_detail::ConsoleLine> console_lines_;
    int console_scroll_ = 0;

    // Interactive command / filter typing
    std::wstring cmd_input_;
    std::wstring cmd_template_;
    std::size_t cmd_template_pos_ = 0;

private:
    bool ensure_d2d();
    void reset_simulation_data();
    [[nodiscard]] std::wstring quick_console_command() const;
    void ensure_reports();
    void flush_report(std::size_t limit);
    bool run_report(std::wstring_view command);
    std::wstring report_query(int row,int op) const;
    void format_report(int row,int op,std::deque<live_detail::ConsoleLine>& output) const;
    int workspace_sample(int row,int age) const;
    void push_live_log();
    void push_live_packet();
    void push_live_ids_event();
    void handle_scene_action(int action_id, int arg1);
    void desk_action(int action);
    void draw_desk(const live_detail::LiveDrawCtx& ctx, const live_detail::LiveDrawCtx& full, float terminal);
    int desk_row() const noexcept;
    void change_layout(int layout) noexcept;
    void execute_interactive_command(std::wstring override_cmd = {});
    void apply_command_visual_reaction(const std::wstring& cmd, const std::wstring& low);
    bool handle_gui_key_down(WPARAM vk);
    bool handle_gui_char(wchar_t ch);
    void dismiss_editor_completion();
    [[nodiscard]] std::wstring_view editor_completion() const noexcept;
    [[nodiscard]] std::wstring next_editor_snippet(int obj_idx, int indent_spaces);
    [[nodiscard]] std::vector<std::wstring> build_editor_lines(int obj_idx) const;
    [[nodiscard]] int scene_node_count() const noexcept;
    [[nodiscard]] int scene_node_cols() const noexcept;
    [[nodiscard]] const live_detail::ConsoleProfile& console_profile() const noexcept;
    [[nodiscard]] std::wstring console_prompt() const;
    [[nodiscard]] std::wstring expand_console_context(std::wstring command) const;
    [[nodiscard]] std::wstring next_context_command_template();
    void complete_console_input();
    [[nodiscard]] bool try_emit_rich_context_output(const std::wstring& low);
    [[nodiscard]] float next_rand01() noexcept;
    [[nodiscard]] int next_rand_int(int lo, int hi) noexcept;
    void build_flamegraph_nodes();
    void draw_top_chrome(const live_detail::LiveDrawCtx& ctx);
    void draw_bottom_status(const live_detail::LiveDrawCtx& ctx);
    void draw_terminal(const live_detail::LiveDrawCtx& ctx, float height);
    float terminal_height(float height) const noexcept;

    HWND hwnd_ = nullptr;
    int phys_w_ = 1280;
    int phys_h_ = 720;
    float dpi_scale_ = 1.0f;
    float mouse_x_ = -1.0f;
    float mouse_y_ = -1.0f;
    bool mouse_pressed_ = false;
    int last_hover_zone_ = -1;
    std::array<D2D1_RECT_F, 4> pane_rects_{};
    int console_visible_rows_ = 1;
    std::size_t cmd_cursor_from_end_ = 0;
    float sim_accum_fast_ = 0.0f;
    float sim_accum_med_ = 0.0f;
    float sim_accum_slow_ = 0.0f;
    float grafana_sample_elapsed_ = 0.0f;
    int last_blink_phase_ = -1;
    std::uint16_t last_clock_sec_ = 0xFFFFu;
    std::uint64_t rng_state_ = 0x9E3779B97F4A7C15ULL;

    std::vector<live_detail::HitZone> zones_;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2d_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> target_;
    std::unordered_map<std::uint32_t, Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>> brushes_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> mono_xs_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> mono_sm_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> mono_md_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> mono_bold_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> ui_sm_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> ui_bold_;
};

} // namespace bosskey::win

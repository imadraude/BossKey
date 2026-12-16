#pragma once
#include "bosskey/ini_document.hpp"
#ifdef _WIN32
#include "bosskey/windows/win_utils.hpp"
#endif
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bosskey::boss_key {

enum class CoverMode : int {
    disabled = 0,
    app_only = 1,
    image_only = 2,
    hybrid = 3
};

[[nodiscard]] constexpr CoverMode parse_cover_mode(int raw) noexcept {
    switch (raw) {
    case 0: return CoverMode::disabled;
    case 1: return CoverMode::app_only;
    case 2: return CoverMode::image_only;
    case 3: return CoverMode::hybrid;
    default: return CoverMode::hybrid;
    }
}

enum class CoverStyle : int {
    custom_image = 0,
    live = 1
};

[[nodiscard]] constexpr CoverStyle parse_cover_style(int raw) noexcept {
    switch (raw) {
    case 0: return CoverStyle::custom_image;
    case 1: return CoverStyle::live;
    default: return CoverStyle::live;
    }
}

enum class LiveSceneKind : int {
    auto_cycle = 0,
    tmux_sre = 1,
    wireshark_dpi = 2,
    noc_grafana = 3,
    proxmox_ceph = 4,
    siem_soc = 5,
    bgp_topology = 6,
    postgres_kafka = 7,
    perf_flamegraph = 8,
    argocd_gitops = 9,
    ceph_nvme_san = 10,
    dns_anycast = 11,
    terraform_ansible = 12,
    otel_tracing = 13,
    vault_pki_hsm = 14,
    ebpf_xdp_ddos = 15,
    bmc_ipmi_rack = 16,
    winbox = 17,
    unifi = 18,
    fiber = 19,
    prtg = 20,
    packet = 21,
    spectrum = 22,
    sip = 23,
    matrix = 24,
    ad = 25,
    server = 26,
    hyperv = 27,
    veeam = 28,
    vsphere = 29,
    events = 30,
    policy = 31,
    rdp = 32,
    vscode = 33,
    idea = 34,
    sql = 35,
    dbeaver = 36,
    merge = 37,
    gitlab = 38,
    postman = 39,
    notebook = 40,
    jobs = 41,
    snapshots = 42,
    queues = 43,
    imports = 44,
    latency = 45,
    floor = 46,
    equipment = 47,
    inventory = 48,
    vlans = 49,
    leases = 50,
    etl = 51,
    ups = 52,
    bms = 53,
    iops = 54,
    uptime = 55,
    room = 56,
    excel = 57,
    powerbi = 58,
    jira = 59,
    wiki = 60,
    drawio = 61,
    zabbix = 62,
    gantt = 63,
    assets = 64
};

inline constexpr int kLiveSceneCount = static_cast<int>(LiveSceneKind::assets);

[[nodiscard]] constexpr LiveSceneKind parse_live_scene(int raw) noexcept {
    if (raw >= 0 && raw <= kLiveSceneCount) {
        return static_cast<LiveSceneKind>(raw);
    }
    return LiveSceneKind::auto_cycle;
}

[[nodiscard]] constexpr LiveSceneKind companion_live_scene(LiveSceneKind primary,
                                                           std::size_t monitor_index) noexcept {
    if (monitor_index == 0) {
        return primary == LiveSceneKind::auto_cycle ? LiveSceneKind::tmux_sre : primary;
    }
    const LiveSceneKind base = (primary == LiveSceneKind::auto_cycle) ? LiveSceneKind::tmux_sre : primary;
    // Domain-matched NOC/SRE dual-monitor pairings for the original systems.
    LiveSceneKind second = LiveSceneKind::noc_grafana;
    switch (base) {
    case LiveSceneKind::tmux_sre:          second = LiveSceneKind::noc_grafana; break;
    case LiveSceneKind::wireshark_dpi:     second = LiveSceneKind::bgp_topology; break;
    case LiveSceneKind::noc_grafana:       second = LiveSceneKind::otel_tracing; break;
    case LiveSceneKind::proxmox_ceph:      second = LiveSceneKind::ceph_nvme_san; break;
    case LiveSceneKind::siem_soc:          second = LiveSceneKind::ebpf_xdp_ddos; break;
    case LiveSceneKind::bgp_topology:      second = LiveSceneKind::dns_anycast; break;
    case LiveSceneKind::postgres_kafka:    second = LiveSceneKind::perf_flamegraph; break;
    case LiveSceneKind::perf_flamegraph:   second = LiveSceneKind::tmux_sre; break;
    case LiveSceneKind::argocd_gitops:     second = LiveSceneKind::terraform_ansible; break;
    case LiveSceneKind::ceph_nvme_san:     second = LiveSceneKind::bmc_ipmi_rack; break;
    case LiveSceneKind::dns_anycast:       second = LiveSceneKind::wireshark_dpi; break;
    case LiveSceneKind::terraform_ansible: second = LiveSceneKind::argocd_gitops; break;
    case LiveSceneKind::otel_tracing:      second = LiveSceneKind::postgres_kafka; break;
    case LiveSceneKind::vault_pki_hsm:     second = LiveSceneKind::siem_soc; break;
    case LiveSceneKind::ebpf_xdp_ddos:     second = LiveSceneKind::wireshark_dpi; break;
    case LiveSceneKind::bmc_ipmi_rack:     second = LiveSceneKind::proxmox_ceph; break;
    default: {
        // Pair adjacent workspaces within each domain.
        second = static_cast<LiveSceneKind>(((static_cast<int>(base) - 1) ^ 1) + 1);
        break;
    }
    case LiveSceneKind::auto_cycle:        second = LiveSceneKind::noc_grafana; break;
    }
    if (monitor_index == 1) return second;

    // For 3+ monitors, walk deterministic distinct scenes avoiding primary and second.
    const int base_idx = static_cast<int>(base) - 1;
    const int sec_idx = static_cast<int>(second) - 1;
    // Enumerate the remaining slots once, skipping the companion wherever it occurs.
    auto remaining = (monitor_index - 2) % (kLiveSceneCount - 2);
    for (int offset = 2; offset <= kLiveSceneCount + 1; ++offset) {
        const int cand = (base_idx + offset) % kLiveSceneCount;
        if (cand == base_idx || cand == sec_idx) continue;
        if (remaining == 0) return static_cast<LiveSceneKind>(cand + 1);
        --remaining;
    }
    return second;
}

class LiveSceneQueue {
public:
    static constexpr int layout_count = 6;
    LiveSceneQueue() {
        for (auto& deck : layouts_) {
            deck = {0,1,2,3,4,5};
            std::shuffle(deck.begin(), deck.end(), rng_);
        }
        for (int i = 1; i <= kLiveSceneCount; ++i) {
            order_.push_back(static_cast<LiveSceneKind>(i));
        }
        position_ = order_.size();
    }

    // Persist the shuffled layout decks too, so restarting cannot reset a partial cycle.
    static constexpr std::size_t decks_offset = 2 * kLiveSceneCount + 2;
    using Snapshot = std::array<unsigned char, decks_offset + layout_count * kLiveSceneCount>;
    [[nodiscard]] Snapshot snapshot() const noexcept {
        Snapshot state{};
        state[0] = 2;
        state[1] = static_cast<unsigned char>(position_);
        for (std::size_t i = 0; i < order_.size(); ++i) {
            state[2 + i] = static_cast<unsigned char>(order_[i]);
            state[2 + kLiveSceneCount + i] = visits_[i];
            std::copy_n(layouts_[i].data(), layout_count, state.data() + decks_offset + i * layout_count);
        }
        return state;
    }

    bool restore(const Snapshot& state) noexcept {
        if (state[0] != 2 || state[1] > kLiveSceneCount) return false;
        std::array<bool, kLiveSceneCount + 1> seen{};
        for (std::size_t i = 0; i < order_.size(); ++i) {
            const auto id = state[2 + i];
            if (!id || id > kLiveSceneCount || seen[id]) return false;
            seen[id] = true;
            if (state[2 + kLiveSceneCount + i] >= 240) return false;
            std::array<bool, layout_count> used{};
            for (int j = 0; j < layout_count; ++j) {
                const auto layout = state[decks_offset + i * layout_count + j];
                if (layout >= layout_count || used[layout]) return false;
                used[layout] = true;
            }
        }
        position_ = state[1];
        for (std::size_t i = 0; i < order_.size(); ++i) {
            order_[i] = static_cast<LiveSceneKind>(state[2 + i]);
            visits_[i] = state[2 + kLiveSceneCount + i];
            std::copy_n(state.data() + decks_offset + i * layout_count, layout_count, layouts_[i].data());
        }
        return true;
    }

    [[nodiscard]] int variant(LiveSceneKind scene) const noexcept {
        const int id = static_cast<int>(scene);
        return id > 0 && id <= kLiveSceneCount ? visits_[id - 1] : 0;
    }

    [[nodiscard]] int layout(LiveSceneKind scene) const noexcept {
        const int id = static_cast<int>(scene);
        if (id <= 0 || id > kLiveSceneCount) return 0;
        return layouts_[id - 1][variant(scene) % layout_count];
    }

    void record(LiveSceneKind scene) {
        const int id = static_cast<int>(scene);
        if (id <= 0 || id > kLiveSceneCount) return;
        auto& visits = visits_[id - 1];
        visits = static_cast<unsigned char>((visits + 1) % 240);
        if (visits % layout_count == 0) {
            auto& deck = layouts_[id - 1];
            const auto previous = deck.back();
            std::shuffle(deck.begin(), deck.end(), rng_);
            if (deck.front() == previous) std::swap(deck[0], deck[1]);
        }
    }

    [[nodiscard]] LiveSceneKind peek() {
        if (order_.empty()) return LiveSceneKind::tmux_sre;
        if (position_ >= order_.size()) {
            const LiveSceneKind previous = order_.back();
            std::shuffle(order_.begin(), order_.end(), rng_);
            // Space out similar tasks without dropping any entry from the deck.
            auto group = [](LiveSceneKind s) {
                const int id = static_cast<int>(s);
                return id <= 16 ? 0 : 1 + (id - 17) / 8;
            };
            auto last = previous;
            for (auto it = order_.begin(); it != order_.end(); ++it) {
                const auto next = std::find_if(it, order_.end(), [&](auto s) { return group(s) != group(last); });
                if (next != order_.end()) std::iter_swap(it, next);
                last = *it;
            }
            position_ = 0;
        }
        return order_[position_];
    }

    [[nodiscard]] LiveSceneKind next() {
        const auto scene = peek();
        ++position_;
        return scene;
    }

private:
    std::mt19937 rng_{std::random_device{}()};
    std::array<std::array<unsigned char, layout_count>, kLiveSceneCount> layouts_{};
    std::array<unsigned char, kLiveSceneCount> visits_{};
    std::vector<LiveSceneKind> order_;
    std::size_t position_ = 0;
};

inline constexpr std::string_view kDefaultCoverApps =
    "ahk_exe Code.exe, ahk_exe devenv.exe, ahk_exe EXCEL.EXE, ahk_exe WINWORD.EXE, ahk_exe notepad.exe";

struct WindowPreset {
    std::string_view process;
    std::string_view title;
    std::string_view selector;
};

[[nodiscard]] inline const std::array<WindowPreset, 17>& boss_window_presets() noexcept {
    static constexpr std::array<WindowPreset, 17> kPresets{{
        {"Code.exe", "Visual Studio Code", "ahk_exe Code.exe"},
        {"devenv.exe", "Visual Studio", "ahk_exe devenv.exe"},
        {"EXCEL.EXE", "Microsoft Excel", "ahk_exe EXCEL.EXE"},
        {"WINWORD.EXE", "Microsoft Word", "ahk_exe WINWORD.EXE"},
        {"POWERPNT.EXE", "Microsoft PowerPoint", "ahk_exe POWERPNT.EXE"},
        {"notepad.exe", "Блокнот (Notepad)", "ahk_exe notepad.exe"},
        {"notepad++.exe", "Notepad++", "ahk_exe notepad++.exe"},
        {"msedge.exe", "Microsoft Edge", "ahk_exe msedge.exe"},
        {"chrome.exe", "Google Chrome", "ahk_exe chrome.exe"},
        {"firefox.exe", "Mozilla Firefox", "ahk_exe firefox.exe"},
        {"Telegram.exe", "Telegram Desktop", "ahk_exe Telegram.exe"},
        {"Discord.exe", "Discord", "ahk_exe Discord.exe"},
        {"WindowsTerminal.exe", "Windows Terminal", "ahk_exe WindowsTerminal.exe"},
        {"cmd.exe", "Командний рядок (CMD)", "ahk_exe cmd.exe"},
        {"pwsh.exe", "PowerShell Core", "ahk_exe pwsh.exe"},
        {"CalculatorApp.exe", "Калькулятор Windows", "ahk_exe CalculatorApp.exe"},
        {"explorer.exe", "Провідник Windows (Explorer)", "ahk_exe explorer.exe"},
    }};
    return kPresets;
}

[[nodiscard]] inline std::string ascii_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

[[nodiscard]] inline std::string_view trim_ascii(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

[[nodiscard]] inline bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline bool icontains_ascii(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (needle.size() > haystack.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        if (iequals_ascii(haystack.substr(i, needle.size()), needle)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline std::vector<std::string> parse_cover_apps(std::string_view raw) {
    std::vector<std::string> items;
    std::unordered_set<std::string> seen;
    std::size_t start = 0;
    while (start <= raw.size()) {
        const std::size_t sep = raw.find_first_of(",;", start);
        const std::string_view token = trim_ascii(
            sep == std::string_view::npos ? raw.substr(start) : raw.substr(start, sep - start));
        if (!token.empty()) {
            const std::string key = ascii_lower(token);
            if (seen.insert(key).second) {
                items.emplace_back(token);
            }
        }
        if (sep == std::string_view::npos) break;
        start = sep + 1;
    }
    return items;
}

[[nodiscard]] inline std::string format_cover_apps(const std::vector<std::string>& apps) {
    std::string out;
    std::unordered_set<std::string> seen;
    for (const auto& item : apps) {
        const std::string_view trimmed = trim_ascii(item);
        if (trimmed.empty()) continue;
        const std::string key = ascii_lower(trimmed);
        if (!seen.insert(key).second) continue;
        if (!out.empty()) out += ", ";
        out.append(trimmed);
    }
    return out;
}

[[nodiscard]] inline std::string extract_process_name(std::string_view selector) {
    const std::string_view trimmed = trim_ascii(selector);
    if (trimmed.empty()) return {};

    // Support both legacy "ahk_exe Foo.exe" and plain "Foo.exe".
    if (trimmed.size() > 7 && iequals_ascii(trimmed.substr(0, 7), "ahk_exe") &&
        (trimmed[7] == ' ' || trimmed[7] == '\t')) {
        return std::string(trim_ascii(trimmed.substr(7)));
    }
    if (trimmed.size() > 4 && iequals_ascii(trimmed.substr(trimmed.size() - 4), ".exe") &&
        !iequals_ascii(trimmed.substr(0, 9), "ahk_class")) {
        return std::string(trimmed);
    }
    return {};
}

[[nodiscard]] inline std::string normalize_cover_selector(std::string_view raw) {
    const std::string_view trimmed = trim_ascii(raw);
    if (trimmed.empty()) return {};
    if (icontains_ascii(trimmed, "ahk_")) {
        return std::string(trimmed);
    }
    if (trimmed.size() > 4 && iequals_ascii(trimmed.substr(trimmed.size() - 4), ".exe")) {
        return "ahk_exe " + std::string(trimmed);
    }
    return std::string(trimmed);
}

[[nodiscard]] inline bool selector_equal(std::string_view a, std::string_view b) {
#ifdef _WIN32
    if (!a.empty() && !b.empty()) {
        const auto left = win::to_wide(a);
        const auto right = win::to_wide(b);
        return CompareStringOrdinal(left.data(), static_cast<int>(left.size()),
                                    right.data(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
    }
#endif
    return iequals_ascii(a, b);
}

[[nodiscard]] inline bool selector_matches_window(std::string_view selector,
                                                  std::string_view process_name,
                                                  std::string_view window_class,
                                                  std::string_view window_title) {
    const std::string_view trimmed = trim_ascii(selector);
    if (trimmed.empty()) return false;

    if (const std::string proc = extract_process_name(trimmed); !proc.empty()) {
        return selector_equal(proc, process_name);
    }
    if (trimmed.size() > 9 && iequals_ascii(trimmed.substr(0, 9), "ahk_class")) {
        const std::string_view cls = trim_ascii(trimmed.substr(9));
        return !cls.empty() && selector_equal(cls, window_class);
    }
    // Plain title substring fallback.
#ifdef _WIN32
    return win::icontains_utf8(window_title, trimmed);
#else
    return icontains_ascii(window_title, trimmed);
#endif
}

[[nodiscard]] inline std::string path_to_utf8(const std::filesystem::path& p) {
    const std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

[[nodiscard]] inline std::filesystem::path path_from_utf8(std::string_view utf8) {
    if (utf8.empty()) return {};
    const std::u8string u8(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
    return std::filesystem::path(u8);
}

[[nodiscard]] inline std::filesystem::path monitor_cover_image(
    const std::filesystem::path& base_image, std::size_t monitor_index)
{
    if (monitor_index > 0 && base_image.has_stem() && base_image.has_extension()) {
        auto filename = base_image.stem();
        filename += path_from_utf8("_" + std::to_string(monitor_index + 1));
        filename += base_image.extension();
        auto candidate = base_image.parent_path() / filename;
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
    }
    return base_image;
}


[[nodiscard]] inline bool is_protected_freeze_process(std::string_view process_name) noexcept {
    const std::string_view trimmed = trim_ascii(process_name);
    if (trimmed.empty()) return true;

    static constexpr std::array<std::string_view, 36> kProtectedProcesses{{
        "explorer.exe",
        "dwm.exe",
        "csrss.exe",
        "winlogon.exe",
        "wininit.exe",
        "lsass.exe",
        "services.exe",
        "smss.exe",
        "svchost.exe",
        "sihost.exe",
        "taskmgr.exe",
        "shellexperiencehost.exe",
        "shellhost.exe",
        "startmenuexperiencehost.exe",
        "searchhost.exe",
        "searchapp.exe",
        "textinputhost.exe",
        "lockapp.exe",
        "logonui.exe",
        "applicationframehost.exe",
        "runtimebroker.exe",
        "ctfmon.exe",
        "conhost.exe",
        "audiodg.exe",
        "fontdrvhost.exe",
        "widgets.exe",
        "widgetservice.exe",
        "crossdeviceresume.exe",
        "nvidia overlay.exe",
        "nvsphelper64.exe",
        "nvcontainer.exe",
        "rtss.exe",
        "rtsshooksloader64.exe",
        "system",
        "registry",
        "bosskey.exe",
    }};

    for (const std::string_view blocked : kProtectedProcesses) {
        if (iequals_ascii(trimmed, blocked)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline bool can_freeze_process(std::string_view process_name,
                                             std::string_view cover_apps_raw) {
    const std::string_view trimmed = trim_ascii(process_name);
    if (is_protected_freeze_process(trimmed)) {
        return false;
    }

    const std::string_view effective_cover_apps =
        trim_ascii(cover_apps_raw).empty() ? kDefaultCoverApps : cover_apps_raw;
    for (const auto& selector : parse_cover_apps(effective_cover_apps)) {
        if (const std::string proc = extract_process_name(selector);
            !proc.empty() && selector_equal(proc, trimmed)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline bool can_send_game_escape(std::string_view process_name,
                                               std::string_view cover_apps_raw,
                                               std::string_view focused_class) {
    if (!can_freeze_process(process_name, cover_apps_raw)) return false;
    // Esc can discard an edit or dismiss a dialog. Protect known work applications
    // even when the user has removed them from the cover priority list.
    for (const auto& app : boss_window_presets())
        if (selector_equal(process_name, app.process)) return false;
    return !iequals_ascii(focused_class, "Edit") &&
           !iequals_ascii(focused_class, "Scintilla") &&
           !iequals_ascii(focused_class, "#32770") &&
           !iequals_ascii(focused_class.substr(0, 8), "RichEdit");
}

enum class GamePauseMode : int {
    disabled = 0,
    send_escape = 1,
    freeze_process = 2
};

[[nodiscard]] constexpr GamePauseMode parse_game_pause_mode(int raw) noexcept {
    switch (raw) {
    case 0: return GamePauseMode::disabled;
    case 1: return GamePauseMode::send_escape;
    case 2: return GamePauseMode::freeze_process;
    default: return GamePauseMode::disabled;
    }
}

struct BossKeyConfig {
    CoverMode cover_mode = CoverMode::hybrid;
    CoverStyle cover_style = CoverStyle::live;
    LiveSceneKind live_scene = LiveSceneKind::auto_cycle;
    std::string cover_app{kDefaultCoverApps};
    std::string cover_image_path;
    bool pause_media = true;
    bool mute_audio = true;
    bool show_indicator = true;
    GamePauseMode game_pause_mode = GamePauseMode::disabled;

    [[nodiscard]] std::filesystem::path image_path() const {
        if (cover_style != CoverStyle::custom_image || cover_image_path.find('\0') != std::string::npos)
            return {};
        try {
            return path_from_utf8(cover_image_path);
        } catch (const std::system_error&) {
            return {};
        }
    }

    [[nodiscard]] bool freeze_process() const noexcept {
        return game_pause_mode == GamePauseMode::freeze_process;
    }

    void load_from_ini(const IniDocument& ini) {
        cover_mode = parse_cover_mode(ini.get_int("BossKey", "CoverMode", static_cast<int>(CoverMode::hybrid)));
        live_scene = parse_live_scene(ini.get_int("BossKey", "LiveScene", static_cast<int>(LiveSceneKind::auto_cycle)));

        const std::string apps = ini.get_string("BossKey", "CoverApp", "");
        cover_app = apps.empty() ? std::string(kDefaultCoverApps) : apps;

        cover_image_path = ini.get_string("BossKey", "CoverImagePath", "");
        cover_style = trim_ascii(cover_image_path).empty()
            ? CoverStyle::live
            : parse_cover_style(ini.get_int("BossKey", "CoverStyle", static_cast<int>(CoverStyle::custom_image)));
        pause_media = ini.get_bool("BossKey", "PauseMedia", true);
        mute_audio = ini.get_bool("BossKey", "MuteAudio", true);
        show_indicator = ini.get_bool("BossKey", "ShowIndicator", true);
        if (ini.has_key("BossKey", "GamePauseMode")) {
            game_pause_mode = parse_game_pause_mode(ini.get_int("BossKey", "GamePauseMode", 0));
        } else {
            game_pause_mode = ini.get_bool("BossKey", "FreezeProcess", false)
                ? GamePauseMode::freeze_process
                : GamePauseMode::disabled;
        }
    }

    [[nodiscard]] std::vector<IniEntryUpdate> to_ini_updates() const {
        const std::string apps_val = trim_ascii(cover_app).empty() ? std::string(kDefaultCoverApps) : cover_app;
        return {
            {"BossKey", "CoverMode", std::to_string(static_cast<int>(cover_mode))},
            {"BossKey", "CoverStyle", std::to_string(static_cast<int>(cover_style))},
            {"BossKey", "LiveScene", std::to_string(static_cast<int>(live_scene))},
            {"BossKey", "CoverApp", apps_val},
            {"BossKey", "CoverImagePath", cover_image_path},
            {"BossKey", "PauseMedia", pause_media ? "1" : "0"},
            {"BossKey", "MuteAudio", mute_audio ? "1" : "0"},
            {"BossKey", "ShowIndicator", show_indicator ? "1" : "0"},
            {"BossKey", "GamePauseMode", std::to_string(static_cast<int>(game_pause_mode))},
            {"BossKey", "FreezeProcess", freeze_process() ? "1" : "0"},
        };
    }
};

class BossKeyToggleGuard {
public:
    static constexpr std::uint64_t kCooldownMs = 400;

    [[nodiscard]] bool active() const noexcept { return active_; }
    [[nodiscard]] bool transitioning() const noexcept { return transitioning_; }

    [[nodiscard]] bool try_begin_toggle(std::uint64_t now_ms, bool force = false) noexcept {
        if (transitioning_) return false;
        if (!force && has_toggled_ && now_ms >= last_toggle_ms_ && (now_ms - last_toggle_ms_) < kCooldownMs) {
            return false;
        }
        last_toggle_ms_ = now_ms;
        has_toggled_ = true;
        transitioning_ = true;
        return true;
    }

    void end_toggle(bool new_active_state, std::uint64_t completed_ms = 0) noexcept {
        active_ = new_active_state;
        if (completed_ms != 0 && completed_ms > last_toggle_ms_) {
            last_toggle_ms_ = completed_ms;
        }
        transitioning_ = false;
    }

    void reset_state(bool new_active_state = false) noexcept {
        active_ = new_active_state;
        transitioning_ = false;
    }

private:
    bool active_ = false;
    bool transitioning_ = false;
    bool has_toggled_ = false;
    std::uint64_t last_toggle_ms_ = 0;
};

} // namespace bosskey::boss_key

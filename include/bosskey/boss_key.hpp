#pragma once
#include "bosskey/ini_document.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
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

inline constexpr std::string_view kDefaultCoverApps =
    "ahk_exe Code.exe, ahk_exe devenv.exe, ahk_exe EXCEL.EXE, ahk_exe WINWORD.EXE, ahk_exe notepad.exe";

inline constexpr int kRotationCount = 12;
inline constexpr int kMinutesPerCover = 5;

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
    if (trimmed.size() > 7 && iequals_ascii(trimmed.substr(0, 7), "ahk_exe")) {
        const std::string_view rest = trim_ascii(trimmed.substr(7));
        if (!rest.empty()) {
            const std::size_t ws = rest.find_first_of(" \t");
            return std::string(ws == std::string_view::npos ? rest : rest.substr(0, ws));
        }
    }
    if (trimmed.size() > 4 && iequals_ascii(trimmed.substr(trimmed.size() - 4), ".exe") &&
        trimmed.find(' ') == std::string_view::npos) {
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

[[nodiscard]] inline bool selector_matches_window(std::string_view selector,
                                                  std::string_view process_name,
                                                  std::string_view window_class,
                                                  std::string_view window_title) noexcept {
    const std::string_view trimmed = trim_ascii(selector);
    if (trimmed.empty()) return false;

    if (const std::string proc = extract_process_name(trimmed); !proc.empty()) {
        return iequals_ascii(proc, process_name);
    }
    if (trimmed.size() > 9 && iequals_ascii(trimmed.substr(0, 9), "ahk_class")) {
        const std::string_view cls = trim_ascii(trimmed.substr(9));
        return !cls.empty() && iequals_ascii(cls, window_class);
    }
    // Plain title substring fallback.
    return !window_title.empty() && icontains_ascii(window_title, trimmed);
}

[[nodiscard]] constexpr int rotation_slot(int minute, int monitor_index = 0) noexcept {
    const int clamped_minute = (minute < 0) ? 0 : ((minute > 59) ? 59 : minute);
    const int base_slot = clamped_minute / kMinutesPerCover; // 0..11
    const int offset = (monitor_index < 0) ? 0 : monitor_index;
    return ((base_slot + offset) % kRotationCount) + 1;
}

[[nodiscard]] inline std::string format_rotation_filename(int slot) {
    const int clamped = ((slot - 1) % kRotationCount + kRotationCount) % kRotationCount + 1;
    std::string name = "cover_";
    if (clamped < 10) name.push_back('0');
    name += std::to_string(clamped);
    name += ".png";
    return name;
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

[[nodiscard]] inline bool is_rotation_cover_filename(std::string_view filename) noexcept {
    return iequals_ascii(filename, "boss_cover.png") ||
           iequals_ascii(filename, "cover_01.png");
}

[[nodiscard]] inline std::vector<std::filesystem::path> build_cover_candidates(
    const std::filesystem::path& base_image,
    int monitor_index,
    int minute)
{
    std::vector<std::filesystem::path> candidates;
    if (base_image.empty()) return candidates;

    auto push_unique = [&](std::filesystem::path candidate) {
        if (!candidate.empty() &&
            std::find(candidates.begin(), candidates.end(), candidate) == candidates.end()) {
            candidates.push_back(std::move(candidate));
        }
    };

    const std::string filename = path_to_utf8(base_image.filename());
    const std::filesystem::path dir = base_image.parent_path();

    if (is_rotation_cover_filename(filename)) {
        const int slot = rotation_slot(minute, monitor_index);
        const std::filesystem::path rot_name = path_from_utf8(format_rotation_filename(slot));
        // Check both "<dir>/boss_covers/cover_XX.png" (legacy layout) and "<dir>/cover_XX.png" (native resources layout).
        push_unique(dir / "boss_covers" / rot_name);
        push_unique(dir / rot_name);
    }

    if (monitor_index > 0) {
        const std::filesystem::path stem = base_image.stem();
        const std::filesystem::path ext = base_image.extension();
        if (!stem.empty() && !ext.empty()) {
            std::filesystem::path suffixed = stem;
            suffixed += path_from_utf8("_" + std::to_string(monitor_index + 1));
            suffixed += ext;
            push_unique(dir / suffixed);
        }
    }

    push_unique(base_image);
    return candidates;
}

struct BossKeyConfig {
    CoverMode cover_mode = CoverMode::hybrid;
    std::string cover_app{kDefaultCoverApps};
    std::string cover_image_path;
    bool pause_media = true;
    bool mute_audio = true;
    bool show_indicator = true;

    void load_from_ini(const IniDocument& ini) {
        cover_mode = parse_cover_mode(ini.get_int("BossKey", "CoverMode", static_cast<int>(CoverMode::hybrid)));

        const std::string apps = ini.get_string("BossKey", "CoverApp", "");
        cover_app = apps.empty() ? std::string(kDefaultCoverApps) : apps;

        cover_image_path = ini.get_string("BossKey", "CoverImagePath", "");
        pause_media = ini.get_bool("BossKey", "PauseMedia", true);
        mute_audio = ini.get_bool("BossKey", "MuteAudio", true);
        show_indicator = ini.get_bool("BossKey", "ShowIndicator", true);
    }

    [[nodiscard]] std::vector<IniEntryUpdate> to_ini_updates() const {
        const std::string apps_val = trim_ascii(cover_app).empty() ? std::string(kDefaultCoverApps) : cover_app;
        return {
            {"BossKey", "CoverMode", std::to_string(static_cast<int>(cover_mode))},
            {"BossKey", "CoverApp", apps_val},
            {"BossKey", "CoverImagePath", cover_image_path},
            {"BossKey", "PauseMedia", pause_media ? "1" : "0"},
            {"BossKey", "MuteAudio", mute_audio ? "1" : "0"},
            {"BossKey", "ShowIndicator", show_indicator ? "1" : "0"},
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

    void end_toggle(bool new_active_state) noexcept {
        active_ = new_active_state;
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

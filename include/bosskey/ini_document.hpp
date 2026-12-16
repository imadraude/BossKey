#pragma once
#include <chrono>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace bosskey {

namespace ini_detail {

[[nodiscard]] inline std::string sanitize_ini_single_line(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch == '\r' || ch == '\n') continue;
        out.push_back(ch);
    }
    return out;
}

[[nodiscard]] inline bool rename_with_retry(const std::filesystem::path& from,
                                            const std::filesystem::path& to) noexcept {
    std::error_code ec;
    for (int attempt = 0; attempt < 5; ++attempt) {
        ec.clear();
        std::filesystem::rename(from, to, ec);
        if (!ec) return true;
        if (attempt + 1 < 5) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    return false;
}

[[nodiscard]] inline std::string_view trim_sv(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

[[nodiscard]] inline std::optional<std::string> utf16le_to_utf8(std::string_view bytes) {
    if (bytes.size() < 2 || (bytes.size() % 2) != 0) {
        return std::nullopt;
    }
    std::string out;
    out.reserve(bytes.size());
    for (std::size_t i = 2; i + 1 < bytes.size(); i += 2) {
        const std::uint16_t lo = static_cast<unsigned char>(bytes[i]);
        const std::uint16_t hi = static_cast<unsigned char>(bytes[i + 1]);
        std::uint32_t cp = lo | (hi << 8);
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            if (i + 3 >= bytes.size()) {
                return std::nullopt;
            }
            const std::uint16_t lo2 = static_cast<unsigned char>(bytes[i + 2]);
            const std::uint16_t hi2 = static_cast<unsigned char>(bytes[i + 3]);
            const std::uint32_t low = lo2 | (hi2 << 8);
            if (low < 0xDC00u || low > 0xDFFFu) {
                return std::nullopt;
            }
            cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
            i += 2;
        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
            return std::nullopt;
        }
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }
    return out;
}

} // namespace ini_detail

struct IniEntryUpdate {
    std::string section;
    std::string key;
    std::string value;
};

[[nodiscard]] inline bool update_ini_file_preserving(
    const std::filesystem::path& path,
    const std::vector<IniEntryUpdate>& updates,
    const std::vector<std::string>& prune_sections = {})
{
    std::error_code exists_ec;
    const bool existed = std::filesystem::exists(path, exists_ec);
    std::string content;
    std::string bom;
    {
        std::ifstream in(path, std::ios::binary);
        if (existed && !in.is_open()) {
            return false;
        }
        if (in.is_open()) {
            content.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (in.bad()) {
                return false;
            }
        }
    }
    if (content.size() >= 2 &&
        static_cast<unsigned char>(content[0]) == 0xFFu &&
        static_cast<unsigned char>(content[1]) == 0xFEu) {
        const auto conv = ini_detail::utf16le_to_utf8(content);
        if (!conv) {
            return false;
        }
        content = *conv;
    } else if (content.starts_with("\xEF\xBB\xBF")) {
        bom = "\xEF\xBB\xBF";
        content.erase(0, 3);
    }

    const std::string eol = (content.find("\r\n") != std::string::npos) ? "\r\n" : "\n";
    std::vector<std::string> lines;
    for (std::size_t pos = 0; pos < content.size();) {
        const std::size_t end = content.find('\n', pos);
        std::string line = (end == std::string::npos) ? content.substr(pos) : content.substr(pos, end - pos);
        pos = (end == std::string::npos) ? content.size() : (end + 1);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
    }

    auto apply_one = [&](const IniEntryUpdate& upd) {
        const std::string clean_section = ini_detail::sanitize_ini_single_line(upd.section);
        const std::string clean_key = ini_detail::sanitize_ini_single_line(upd.key);
        const std::string clean_value = ini_detail::sanitize_ini_single_line(upd.value);
        if (clean_section.empty() || clean_key.empty()) return;

        const std::string new_kv = clean_key + "=" + clean_value;
        std::optional<std::size_t> sec_start;
        std::optional<std::size_t> sec_end;
        std::vector<std::size_t> key_indices;
        bool in_target = false;

        for (std::size_t i = 0; i < lines.size(); ++i) {
            const auto tr = ini_detail::trim_sv(lines[i]);
            if (tr.empty() || tr.front() == ';' || tr.front() == '#') {
                continue;
            }
            if (tr.front() == '[' && tr.back() == ']' && tr.size() >= 2) {
                if (in_target && !sec_end) {
                    sec_end = i;
                }
                const auto sec_name = ini_detail::trim_sv(tr.substr(1, tr.size() - 2));
                in_target = (sec_name == clean_section);
                if (in_target && !sec_start) {
                    sec_start = i;
                }
                continue;
            }
            if (in_target) {
                const std::size_t eq = tr.find('=');
                if (eq != std::string_view::npos && ini_detail::trim_sv(tr.substr(0, eq)) == clean_key) {
                    key_indices.push_back(i);
                }
            }
        }

        if (!key_indices.empty()) {
            lines[key_indices.front()] = new_kv;
            for (std::size_t k = key_indices.size(); k > 1; --k) {
                lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(key_indices[k - 1]));
            }
        } else if (sec_start) {
            std::size_t insert_at = sec_end.value_or(lines.size());
            while (insert_at > *sec_start + 1 && ini_detail::trim_sv(lines[insert_at - 1]).empty()) {
                --insert_at;
            }
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insert_at), new_kv);
        } else {
            if (!lines.empty() && !ini_detail::trim_sv(lines.back()).empty()) {
                lines.emplace_back("");
            }
            lines.push_back("[" + clean_section + "]");
            lines.push_back(new_kv);
        }
    };

    if (!prune_sections.empty()) {
        auto should_prune = [&](std::string_view sec) {
            for (const auto& s : prune_sections) {
                if (s == sec) return true;
            }
            return false;
        };
        std::vector<std::string> filtered;
        filtered.reserve(lines.size());
        bool pruning = false;
        for (const auto& line : lines) {
            const auto tr = ini_detail::trim_sv(line);
            if (!tr.empty() && tr.front() != ';' && tr.front() != '#' &&
                tr.front() == '[' && tr.back() == ']' && tr.size() >= 2) {
                const auto sec_name = ini_detail::trim_sv(tr.substr(1, tr.size() - 2));
                pruning = should_prune(sec_name);
                filtered.push_back(line);
                continue;
            }
            if (pruning && !tr.empty() && tr.front() != ';' && tr.front() != '#' &&
                tr.find('=') != std::string_view::npos) {
                continue;
            }
            filtered.push_back(line);
        }
        lines = std::move(filtered);
    }

    for (const auto& upd : updates) {
        apply_one(upd);
    }

    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::filesystem::path temp_path = path;
    temp_path += ".tmp";
    {
        std::ofstream out(temp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        if (!bom.empty()) {
            out.write(bom.data(), static_cast<std::streamsize>(bom.size()));
        }
        for (const auto& l : lines) {
            out.write(l.data(), static_cast<std::streamsize>(l.size()));
            out.write(eol.data(), static_cast<std::streamsize>(eol.size()));
        }
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(temp_path, ec);
            return false;
        }
    }
    if (!ini_detail::rename_with_retry(temp_path, path)) {
        std::filesystem::remove(temp_path, ec);
        return false;
    }
    return true;
}

class IniDocument {
public:
    using SectionMap = std::map<std::string, std::string, std::less<>>;

    [[nodiscard]] bool load(const std::filesystem::path& path) {
        sections_.clear();
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) {
            return false;
        }
        std::string content(
            (std::istreambuf_iterator<char>(in)),
            std::istreambuf_iterator<char>());
        if (in.bad()) return false;
        if (content.size() >= 2 &&
            static_cast<unsigned char>(content[0]) == 0xFFu &&
            static_cast<unsigned char>(content[1]) == 0xFEu) {
            if (const auto conv = ini_detail::utf16le_to_utf8(content)) {
                parse(*conv);
                return true;
            }
            return false;
        }
        parse(content);
        return true;
    }

    void parse(std::string_view content) {
        sections_.clear();
        // Decode UTF-16LE BOM if passed directly
        if (content.size() >= 2 &&
            static_cast<unsigned char>(content[0]) == 0xFFu &&
            static_cast<unsigned char>(content[1]) == 0xFEu) {
            if (const auto conv = ini_detail::utf16le_to_utf8(content)) {
                parse(*conv);
                return;
            }
        }
        // Strip UTF-8 BOM if present
        if (content.size() >= 3 &&
            static_cast<unsigned char>(content[0]) == 0xEFu &&
            static_cast<unsigned char>(content[1]) == 0xBBu &&
            static_cast<unsigned char>(content[2]) == 0xBFu) {
            content.remove_prefix(3);
        }

        std::string current_section = "General";
        std::size_t pos = 0;
        while (pos < content.size()) {
            const std::size_t end = content.find('\n', pos);
            std::string_view line = (end == std::string_view::npos)
                ? content.substr(pos)
                : content.substr(pos, end - pos);
            pos = (end == std::string_view::npos) ? content.size() : (end + 1);

            line = ini_detail::trim_sv(line);
            if (line.empty() || line.front() == ';' || line.front() == '#') {
                continue;
            }
            if (line.front() == '[' && line.back() == ']' && line.size() >= 2) {
                current_section = std::string(ini_detail::trim_sv(line.substr(1, line.size() - 2)));
                continue;
            }
            const std::size_t eq = line.find('=');
            if (eq == std::string_view::npos) {
                continue;
            }
            const std::string key(ini_detail::trim_sv(line.substr(0, eq)));
            const std::string val(ini_detail::trim_sv(line.substr(eq + 1)));
            if (!key.empty()) {
                sections_[current_section][key] = val;
            }
        }
    }

    [[nodiscard]] std::string serialize() const {
        std::ostringstream out;
        for (const auto& [section, kv] : sections_) {
            out << "[" << section << "]\n";
            for (const auto& [k, v] : kv) {
                out << k << "=" << v << "\n";
            }
            out << "\n";
        }
        return out.str();
    }

    bool save(const std::filesystem::path& path) const {
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        std::filesystem::path temp_path = path;
        temp_path += ".tmp";
        {
            std::ofstream out(temp_path, std::ios::binary | std::ios::trunc);
            if (!out.is_open()) {
                return false;
            }
            const std::string data = serialize();
            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            out.flush();
            if (!out.good()) {
                out.close();
                std::filesystem::remove(temp_path, ec);
                return false;
            }
        }
        if (!ini_detail::rename_with_retry(temp_path, path)) {
            std::filesystem::remove(temp_path, ec);
            return false;
        }
        return true;
    }

    [[nodiscard]] bool has_key(std::string_view section, std::string_view key) const noexcept {
        const auto sec_it = sections_.find(section);
        if (sec_it == sections_.end()) {
            return false;
        }
        return sec_it->second.find(key) != sec_it->second.end();
    }

    [[nodiscard]] std::string get_string(
        std::string_view section,
        std::string_view key,
        std::string_view fallback = {}) const {
        const auto sec_it = sections_.find(section);
        if (sec_it == sections_.end()) {
            return std::string(fallback);
        }
        const auto key_it = sec_it->second.find(key);
        if (key_it == sec_it->second.end()) {
            return std::string(fallback);
        }
        return key_it->second;
    }

    [[nodiscard]] int get_int(
        std::string_view section,
        std::string_view key,
        int fallback = 0) const noexcept {
        const std::string raw = get_string(section, key, {});
        if (raw.empty()) {
            return fallback;
        }
        int value = 0;
        const auto end = raw.data() + raw.size();
        const auto parsed = std::from_chars(raw.data(), end, value);
        return parsed.ec == std::errc{} && parsed.ptr == end ? value : fallback;
    }

    [[nodiscard]] bool get_bool(
        std::string_view section,
        std::string_view key,
        bool fallback = false) const noexcept {
        const std::string raw = get_string(section, key, {});
        if (raw.empty()) {
            return fallback;
        }
        if (raw == "1" || raw == "true" || raw == "TRUE" || raw == "True" || raw == "yes") {
            return true;
        }
        if (raw == "0" || raw == "false" || raw == "FALSE" || raw == "False" || raw == "no") {
            return false;
        }
        return fallback;
    }

    void set_string(std::string_view section, std::string_view key, std::string_view value) {
        const std::string clean_sec = ini_detail::sanitize_ini_single_line(section);
        const std::string clean_key = ini_detail::sanitize_ini_single_line(key);
        if (clean_sec.empty() || clean_key.empty()) return;
        sections_[clean_sec][clean_key] = ini_detail::sanitize_ini_single_line(value);
    }

    void set_int(std::string_view section, std::string_view key, int value) {
        set_string(section, key, std::to_string(value));
    }

    void set_bool(std::string_view section, std::string_view key, bool value) {
        set_string(section, key, value ? "1" : "0");
    }

    [[nodiscard]] const std::map<std::string, SectionMap, std::less<>>& sections() const noexcept {
        return sections_;
    }

private:
    std::map<std::string, SectionMap, std::less<>> sections_;
};

} // namespace bosskey

#include "bosskey/boss_key.hpp"
#include "bosskey/ini_document.hpp"
#undef NDEBUG
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

int main() {
    using namespace bosskey::boss_key;

    // 1. CoverMode parsing
    assert(parse_cover_mode(0) == CoverMode::disabled);
    assert(parse_cover_mode(1) == CoverMode::app_only);
    assert(parse_cover_mode(2) == CoverMode::image_only);
    assert(parse_cover_mode(3) == CoverMode::hybrid);
    assert(parse_cover_mode(99) == CoverMode::hybrid);
    assert(parse_cover_mode(-1) == CoverMode::hybrid);

    // 2. INI loading & serialization
    {
        bosskey::IniDocument ini;
        ini.parse(
            "[BossKey]\n"
            "CoverMode=2\n"
            "CoverApp=ahk_exe Code.exe, EXCEL.EXE\n"
            "CoverImagePath=C:\\work\\cover.png\n"
            "PauseMedia=0\n"
            "MuteAudio=1\n"
            "ShowIndicator=0\n");

        BossKeyConfig cfg;
        cfg.load_from_ini(ini);
        assert(cfg.cover_mode == CoverMode::image_only);
        assert(cfg.cover_app == "ahk_exe Code.exe, EXCEL.EXE");
        assert(cfg.cover_image_path == "C:\\work\\cover.png");
        assert(!cfg.pause_media);
        assert(cfg.mute_audio);
        assert(!cfg.show_indicator);

        const auto updates = cfg.to_ini_updates();
        assert(updates.size() == 6);
        assert(updates[0].section == "BossKey" && updates[0].key == "CoverMode" && updates[0].value == "2");
        assert(updates[3].key == "PauseMedia" && updates[3].value == "0");
        assert(updates[4].key == "MuteAudio" && updates[4].value == "1");
        assert(updates[5].key == "ShowIndicator" && updates[5].value == "0");
    }

    // 3. Selector parsing, normalization, and matching
    {
        const auto parsed = parse_cover_apps("ahk_exe Code.exe; code.exe , EXCEL.EXE, , notepad.exe");
        assert(parsed.size() == 4);
        assert(parsed[0] == "ahk_exe Code.exe");
        assert(parsed[1] == "code.exe");
        assert(parsed[2] == "EXCEL.EXE");
        assert(parsed[3] == "notepad.exe");

        assert(format_cover_apps({"Code.exe", "code.exe", "EXCEL.EXE"}) == "Code.exe, EXCEL.EXE");
        assert(extract_process_name("ahk_exe Code.exe") == "Code.exe");
        assert(extract_process_name("EXCEL.EXE") == "EXCEL.EXE");
        assert(extract_process_name("Visual Studio Code") == "");
        assert(normalize_cover_selector("notepad.exe") == "ahk_exe notepad.exe");
        assert(normalize_cover_selector("ahk_exe notepad.exe") == "ahk_exe notepad.exe");

        assert(selector_matches_window("ahk_exe Code.exe", "code.exe", "Chrome_WidgetWin_1", "main.cpp"));
        assert(selector_matches_window("EXCEL.EXE", "excel.exe", "XLMAIN", "Report.xlsx"));
        assert(selector_matches_window("ahk_class Notepad", "notepad.exe", "Notepad", "Untitled"));
        assert(selector_matches_window("Production", "app.exe", "CustomWnd", "Production Dashboard"));
        assert(!selector_matches_window("ahk_exe Code.exe", "notepad.exe", "Notepad", "Code.exe"));
    }

    // 4. 5-minute rotation slots & multi-monitor offsets
    {
        assert(rotation_slot(0, 0) == 1);
        assert(rotation_slot(4, 0) == 1);
        assert(rotation_slot(5, 0) == 2);
        assert(rotation_slot(55, 0) == 12);
        assert(rotation_slot(59, 0) == 12);
        // Monitor 2 wraps from 12 -> 1
        assert(rotation_slot(55, 1) == 1);
        assert(rotation_slot(0, 1) == 2);

        const auto default_cands = build_cover_candidates("C:/app/images/boss_cover.png", 0, 10);
        assert(default_cands.size() == 3);
        assert(default_cands[0].filename() == "cover_03.png");
        assert(default_cands[1].filename() == "cover_03.png");
        assert(default_cands[2].filename() == "boss_cover.png");

        const auto custom_cands = build_cover_candidates("C:/work/my_bg.png", 1, 10);
        assert(custom_cands.size() == 2);
        assert(custom_cands[0].filename() == "my_bg_2.png");
        assert(custom_cands[1].filename() == "my_bg.png");
    }

    // 5. Toggle cooldown & re-entrancy guard
    {
        BossKeyToggleGuard guard;
        assert(!guard.active());
        assert(guard.try_begin_toggle(1000, false));
        assert(!guard.try_begin_toggle(1050, true)); // Blocked while transitioning
        guard.end_toggle(true);
        assert(guard.active());

        // Within 400 ms cooldown -> blocked unless forced
        assert(!guard.try_begin_toggle(1200, false));
        assert(guard.try_begin_toggle(1200, true));
        guard.end_toggle(false);
        assert(!guard.active());

        // After 400 ms -> allowed
        assert(guard.try_begin_toggle(1650, false));
        guard.end_toggle(true);
        assert(guard.active());
    }

    // 6. Presets catalog sanity
    assert(boss_window_presets().size() == 17);
    assert(boss_window_presets()[0].process == "Code.exe");

    // 7. UTF-8 path helpers & Unicode/cover_01 cover candidates
    {
        const auto u_path = path_from_utf8("C:/Користувач/Зображення/моя_заглушка.png");
        assert(path_to_utf8(u_path) == "C:/Користувач/Зображення/моя_заглушка.png");

        const auto u_cands = build_cover_candidates(u_path, 1, 10);
        assert(u_cands.size() == 2);
        assert(path_to_utf8(u_cands[0].filename()) == "моя_заглушка_2.png");
        assert(path_to_utf8(u_cands[1].filename()) == "моя_заглушка.png");

        const auto rot_cands = build_cover_candidates(path_from_utf8("C:/app/boss_covers/cover_01.png"), 0, 10);
        assert(rot_cands.size() == 3);
        assert(rot_cands[0].filename() == "cover_03.png");
        assert(rot_cands[1].filename() == "cover_03.png");
        assert(rot_cands[2].filename() == "cover_01.png");

        // No duplicate paths when slot == 1 and cover_01.png sits in dir directly.
        const auto no_dup = build_cover_candidates(path_from_utf8("C:/app/boss_covers/cover_01.png"), 0, 0);
        assert(no_dup.size() == 2);
        assert(no_dup[0].filename() == "cover_01.png");
        assert(no_dup[1].filename() == "cover_01.png");
    }

    // 8. IniDocument BOM parsing & update_ini_file_preserving
    {
        bosskey::IniDocument utf8_bom_ini;
        utf8_bom_ini.parse("\xEF\xBB\xBF[General]\r\nCaptureProtection=0\r\n");
        assert(!utf8_bom_ini.get_bool("General", "CaptureProtection", true));

        // UTF-16LE BOM: "[BossKey]\nPauseMedia=0\n"
        const std::u16string u16 = u"\uFEFF[BossKey]\nPauseMedia=0\n";
        std::string u16_bytes;
        u16_bytes.reserve(u16.size() * 2);
        for (char16_t ch : u16) {
            u16_bytes.push_back(static_cast<char>(ch & 0xFF));
            u16_bytes.push_back(static_cast<char>((ch >> 8) & 0xFF));
        }
        bosskey::IniDocument utf16_ini;
        utf16_ini.parse(u16_bytes);
        assert(!utf16_ini.get_bool("BossKey", "PauseMedia", true));

        const auto tmp_ini = std::filesystem::temp_directory_path() / "bosskey_test_preserve.ini";
        std::error_code ec;
        std::filesystem::remove(tmp_ini, ec);
        {
            std::ofstream out(tmp_ini, std::ios::binary);
            out << "; user header comment\r\n"
                << "[General]\r\n"
                << "CaptureProtection=1\r\n"
                << "[Legacy]\r\n"
                << "OldKey=123\r\n"
                << "[BossKey]\r\n"
                << "; keep this comment\r\n"
                << "CoverMode=1\r\n";
        }

        const bool ok = bosskey::update_ini_file_preserving(
            tmp_ini,
            {
                {"BossKey", "CoverMode", "3"},
                {"BossKey", "PauseMedia", "0"},
                {"Extra", "Flag", "yes"},
            },
            {"Legacy"});
        assert(ok);

        std::ifstream in(tmp_ini, std::ios::binary);
        std::string updated((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        std::filesystem::remove(tmp_ini, ec);

        assert(updated.find("; user header comment") != std::string::npos);
        assert(updated.find("; keep this comment") != std::string::npos);
        assert(updated.find("OldKey=123") == std::string::npos);

        bosskey::IniDocument reloaded;
        reloaded.parse(updated);
        assert(reloaded.get_int("BossKey", "CoverMode", 0) == 3);
        assert(!reloaded.get_bool("BossKey", "PauseMedia", true));
        assert(reloaded.get_bool("General", "CaptureProtection", false));
        assert(reloaded.get_bool("Extra", "Flag", false));
    }

    std::cout << "ALL BOSS KEY PORTABLE TESTS PASSED.\n";
    return 0;
}

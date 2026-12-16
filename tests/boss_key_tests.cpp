#include "bosskey/boss_key.hpp"
#include "bosskey/ini_document.hpp"
#undef NDEBUG
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

int main() {
    using namespace bosskey::boss_key;

    // 1. CoverMode / CoverStyle / LiveSceneKind parsing & dual-monitor pairing
    assert(parse_cover_mode(0) == CoverMode::disabled);
    assert(parse_cover_mode(1) == CoverMode::app_only);
    assert(parse_cover_mode(2) == CoverMode::image_only);
    assert(parse_cover_mode(3) == CoverMode::hybrid);
    assert(parse_cover_mode(99) == CoverMode::hybrid);
    assert(parse_cover_mode(-1) == CoverMode::hybrid);

    assert(parse_cover_style(0) == CoverStyle::custom_image);
    assert(parse_cover_style(1) == CoverStyle::live);
    assert(parse_cover_style(42) == CoverStyle::live);

    assert(parse_live_scene(0) == LiveSceneKind::auto_cycle);
    assert(parse_live_scene(1) == LiveSceneKind::tmux_sre);
    assert(parse_live_scene(8) == LiveSceneKind::perf_flamegraph);
    assert(parse_live_scene(16) == LiveSceneKind::bmc_ipmi_rack);
    assert(parse_live_scene(99) == LiveSceneKind::auto_cycle);
    assert(parse_live_scene(-2) == LiveSceneKind::auto_cycle);

    for (int i = 1; i <= kLiveSceneCount; ++i) {
        const auto primary = static_cast<LiveSceneKind>(i);
        std::set<LiveSceneKind> screens;
        for (int screen = 0; screen < kLiveSceneCount; ++screen) {
            assert(screens.insert(companion_live_scene(primary, screen)).second);
        }
        const auto second = companion_live_scene(primary, 1);
        const auto third = companion_live_scene(primary, 2);
        assert(companion_live_scene(primary, 0) == primary);
        assert(second != primary && second != LiveSceneKind::auto_cycle);
        assert(third != primary && third != second && third != LiveSceneKind::auto_cycle);
    }

    {
        LiveSceneQueue live_q;
        LiveSceneKind prev = LiveSceneKind::auto_cycle;
        for (int cycle = 0; cycle < 4; ++cycle) {
            std::set<int> seen;
            for (int i = 0; i < kLiveSceneCount; ++i) {
                const auto s = live_q.next();
                assert(s != LiveSceneKind::auto_cycle);
                assert(s != prev);
                assert(seen.insert(static_cast<int>(s)).second);
                prev = s;
            }
            assert(seen.size() == static_cast<std::size_t>(kLiveSceneCount));
        }
    }

    {
        LiveSceneQueue queue;
        std::set<LiveSceneKind> shown;
        for (int i = 0; i < kLiveSceneCount; ++i) {
            const auto prepared = queue.peek();
            LiveSceneQueue restarted;
            assert(restarted.restore(queue.snapshot()));
            assert(restarted.next() == prepared && shown.insert(prepared).second);
            restarted.record(prepared);
            assert(queue.restore(restarted.snapshot()));
            assert(queue.variant(prepared) == 1);
        }
        const auto valid = queue.snapshot();
        auto bad = valid;
        bad[2] = bad[3];
        assert(!queue.restore(bad) && queue.snapshot() == valid);
        bad = valid;
        bad[1] = 255;
        assert(!queue.restore(bad));
    }

    {
        LiveSceneQueue rotation, restored;
        for (int id = 1; id <= kLiveSceneCount; ++id) {
            const auto scene = static_cast<LiveSceneKind>(id);
            int last = -1;
            for (int cycle = 0; cycle < 42; ++cycle) {
                std::set<int> seen;
                for (int j = 0; j < LiveSceneQueue::layout_count; ++j) {
                    const int layout = rotation.layout(scene);
                    assert(layout >= 0 && layout < 6 && layout != last);
                    assert(seen.insert(layout).second);
                    if (j == 2) {
                        assert(restored.restore(rotation.snapshot()));
                        assert(restored.layout(scene) == layout);
                    }
                    last = layout;
                    rotation.record(scene);
                }
            }
        }
        auto bad = rotation.snapshot();
        bad.back() = 6;
        assert(!restored.restore(bad));
    }
    // 2. INI loading & serialization
    {
        bosskey::IniDocument ini;
        ini.parse(
            "[BossKey]\n"
            "CoverMode=2\n"
            "CoverStyle=0\n"
            "LiveScene=5\n"
            "CoverApp=ahk_exe Code.exe, EXCEL.EXE\n"
            "CoverImagePath=C:\\work\\cover.png\n"
            "PauseMedia=0\n"
            "MuteAudio=1\n"
            "ShowIndicator=0\n"
            "FreezeProcess=1\n");

        BossKeyConfig cfg;
        assert(!cfg.freeze_process());
        assert(cfg.game_pause_mode == GamePauseMode::disabled);
        // Legacy FreezeProcess=1 fallback when GamePauseMode is absent
        cfg.load_from_ini(ini);
        assert(cfg.cover_mode == CoverMode::image_only);
        assert(cfg.cover_style == CoverStyle::custom_image);
        assert(cfg.live_scene == LiveSceneKind::siem_soc);
        assert(cfg.cover_app == "ahk_exe Code.exe, EXCEL.EXE");
        assert(cfg.cover_image_path == "C:\\work\\cover.png");
        assert(!cfg.pause_media);
        assert(cfg.mute_audio);
        assert(!cfg.show_indicator);
        assert(cfg.game_pause_mode == GamePauseMode::freeze_process);
        assert(cfg.freeze_process());

        const auto updates = cfg.to_ini_updates();
        assert(updates.size() == 10);
        assert(updates[0].section == "BossKey" && updates[0].key == "CoverMode" && updates[0].value == "2");
        assert(updates[1].key == "CoverStyle" && updates[1].value == "0");
        assert(updates[2].key == "LiveScene" && updates[2].value == "5");
        assert(updates[5].key == "PauseMedia" && updates[5].value == "0");
        assert(updates[6].key == "MuteAudio" && updates[6].value == "1");
        assert(updates[7].key == "ShowIndicator" && updates[7].value == "0");
        assert(updates[8].key == "GamePauseMode" && updates[8].value == "2");
        assert(updates[9].key == "FreezeProcess" && updates[9].value == "1");

        bosskey::IniDocument ini_esc;
        ini_esc.parse("[BossKey]\nGamePauseMode=1\nFreezeProcess=1\n");
        BossKeyConfig cfg_esc;
        cfg_esc.load_from_ini(ini_esc);
        assert(cfg_esc.game_pause_mode == GamePauseMode::send_escape);
        assert(!cfg_esc.freeze_process());
        assert(parse_game_pause_mode(0) == GamePauseMode::disabled);
        assert(parse_game_pause_mode(1) == GamePauseMode::send_escape);
        assert(parse_game_pause_mode(2) == GamePauseMode::freeze_process);
        assert(parse_game_pause_mode(99) == GamePauseMode::disabled);
    }

    {
        bosskey::IniDocument ini;
        ini.parse("[BossKey]\nGamePauseMode=2oops\nCoverMode=0x3\nLiveScene=5.2\nFreezeProcess=1\n");
        BossKeyConfig cfg;
        cfg.load_from_ini(ini);
        assert(cfg.game_pause_mode == GamePauseMode::disabled);
        assert(cfg.cover_mode == CoverMode::hybrid && cfg.live_scene == LiveSceneKind::auto_cycle);
    }

    // 2b. Protected & CoverApp process freeze filtering
    {
        assert(is_protected_freeze_process(""));
        assert(!can_send_game_escape("NOTEPAD.exe", "other.exe", "custom"));
        assert(!can_send_game_escape("editor.exe", "", "RichEditD2DPT"));
        assert(!can_send_game_escape("work.exe", "work.exe", ""));
        assert(can_send_game_escape("mock-game.exe", "", "MockGame"));
        assert(is_protected_freeze_process("explorer.exe"));
        assert(is_protected_freeze_process("DWM.EXE"));
        assert(is_protected_freeze_process("BossKey.exe"));
        assert(is_protected_freeze_process("Taskmgr.exe"));
        assert(is_protected_freeze_process("NVIDIA Overlay.exe"));
        assert(is_protected_freeze_process("ShellHost.exe"));
        assert(!is_protected_freeze_process("eldenring.exe"));

        assert(!can_freeze_process("explorer.exe", "ahk_exe Code.exe"));
        assert(!can_freeze_process("Code.exe", "ahk_exe Code.exe, EXCEL.EXE"));
        assert(!can_freeze_process("excel.exe", "ahk_exe Code.exe, EXCEL.EXE"));
        assert(!can_freeze_process("notepad.exe", "")); // default CoverApp includes notepad.exe
        assert(can_freeze_process("notepad.exe", "ahk_exe Code.exe"));
        assert(can_freeze_process("Cyberpunk2077.exe", "ahk_exe Code.exe, EXCEL.EXE"));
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
        for (auto selector : {"My Editor.exe", "ahk_exe My Editor.exe"}) {
            assert(selector_matches_window(selector, "my editor.exe", "", ""));
            assert(!can_freeze_process("My Editor.exe", selector));
        }
        assert(!selector_matches_window("ahk_exeFoo.exe", "Foo.exe", "", ""));
#ifdef _WIN32
        assert(selector_matches_window("звіт", "", "", "РІЧНИЙ ЗВІТ"));
        assert(!can_freeze_process("МІЙ Редактор.exe", "ahk_exe Мій редактор.exe"));
#endif
        assert(normalize_cover_selector("notepad.exe") == "ahk_exe notepad.exe");
        assert(normalize_cover_selector("ahk_exe notepad.exe") == "ahk_exe notepad.exe");

        assert(selector_matches_window("ahk_exe Code.exe", "code.exe", "Chrome_WidgetWin_1", "main.cpp"));
        assert(selector_matches_window("EXCEL.EXE", "excel.exe", "XLMAIN", "Report.xlsx"));
        assert(selector_matches_window("ahk_class Notepad", "notepad.exe", "Notepad", "Untitled"));
        assert(selector_matches_window("Production", "app.exe", "CustomWnd", "Production Dashboard"));
        assert(!selector_matches_window("ahk_exe Code.exe", "notepad.exe", "Notepad", "Code.exe"));
    }

    // An older built-in PNG selection has no image path and now uses interactive scenes.
    {
        bosskey::IniDocument ini;
        ini.parse("[BossKey]\nCoverStyle=0\nCoverImagePath=\n");
        BossKeyConfig cfg;
        cfg.load_from_ini(ini);
        assert(cfg.cover_style == CoverStyle::live);

        // The first release stored custom images without a CoverStyle key.
        ini.parse("[BossKey]\nCoverImagePath=C:\\work\\cover.png\n");
        cfg.load_from_ini(ini);
        assert(cfg.cover_style == CoverStyle::custom_image);

        ini.parse("[BossKey]\nCoverStyle=1\nCoverImagePath=C:\\work\\cover.png\n");
        cfg.load_from_ini(ini);
        assert(cfg.cover_style == CoverStyle::live);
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
        // Slow activation (takes 600 ms): completion timestamp must extend cooldown
        guard.end_toggle(true, 2250);
        assert(guard.active());
        assert(!guard.try_begin_toggle(2400, false)); // Within 400 ms of completion (2250)
        assert(guard.try_begin_toggle(2700, false));  // Past 400 ms of completion
        guard.end_toggle(false, 2710);
        assert(!guard.active());
    }

    for (const auto delta : {399u, 400u, 401u}) {
        BossKeyToggleGuard guard;
        assert(guard.try_begin_toggle(1000, false));
        guard.end_toggle(true, 1650);
        assert(guard.try_begin_toggle(1650 + delta, false) == (delta >= 400));
    }

    // 6. Presets catalog sanity
    assert(boss_window_presets().size() == 17);
    assert(boss_window_presets()[0].process == "Code.exe");

    // UTF-8 paths and fallback to the primary scene when a companion is missing.
    {
        const auto image = path_from_utf8("C:/Користувач/Зображення/моя_заглушка.png");
        assert(path_to_utf8(image) == "C:/Користувач/Зображення/моя_заглушка.png");
        assert(monitor_cover_image(image, 0) == image);
        assert(monitor_cover_image(image, 1) == image);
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

        // Duplicate key deduplication & newline injection sanitization
        {
            const auto dup_ini = std::filesystem::temp_directory_path() / "bosskey_test_dup.ini";
            std::filesystem::remove(dup_ini, ec);
            {
                std::ofstream out(dup_ini, std::ios::binary);
                out << "[BossKey]\r\n"
                    << "CoverMode=1\r\n"
                    << "CoverMode=0\r\n"
                    << "CoverApp=notepad.exe\r\n";
            }
            const bool saved = bosskey::update_ini_file_preserving(
                dup_ini,
                {
                    {"BossKey", "CoverMode", "2"},
                    {"BossKey", "CoverApp", "Code.exe\r\n[Injected]\nBad=1"},
                });
            assert(saved);

            bosskey::IniDocument check_dup;
            assert(check_dup.load(dup_ini));
            assert(check_dup.get_int("BossKey", "CoverMode", -1) == 2);
            assert(!check_dup.has_key("Injected", "Bad"));
            assert(check_dup.get_string("BossKey", "CoverApp", "").find('\n') == std::string::npos);

            // Atomic IniDocument::save round-trip
            check_dup.set_string("BossKey", "CoverImagePath", "C:\\safe\\img.png\nEvil=1");
            assert(check_dup.save(dup_ini));
            bosskey::IniDocument check_atomic;
            assert(check_atomic.load(dup_ini));
            assert(check_atomic.get_string("BossKey", "CoverImagePath", "") == "C:\\safe\\img.pngEvil=1");
            std::filesystem::remove(dup_ini, ec);
        }
    }

    std::cout << "ALL BOSS KEY PORTABLE TESTS PASSED.\n";
    return 0;
}

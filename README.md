[English](README.md) | [Українська](README.uk.md)

# BossKey for Windows

**BossKey** is a lightweight, portable Windows utility (C++20 / Win32 / Direct2D) that instantly hides the active application's windows, covers the screen with a chosen work window or dark work-screen image, mutes audio/microphones, and pauses active media with a single hotkey.

> **Note:** The application's in-app UI (settings dialog, tray menu, notifications) is currently in **Ukrainian**.

## Features

- **Instant Process Hiding:** Hides all visible windows of the current foreground process while protecting Windows shell windows (`Shell_TrayWnd`, `Progman`, `WorkerW`) and BossKey's own UI.
- **Four Cover Modes:**
  - **Hybrid (default):** Activates the first running window matching your priority work-app list; falls back to the graphical cover overlay if none is running.
  - **App only:** Switches to a matching work window without displaying an image overlay.
  - **Image only:** Shows the graphical cover overlay above the taskbar (`WS_EX_NOACTIVATE`, non-topmost, so normal windows can still open on top of it).
  - **Disabled:** Hides the active process and manages audio/media without showing a cover.
- **Work App Picker & Presets:** Configure priority apps via `ahk_exe Foo.exe`, `Foo.exe`, `ahk_class ClassName`, or window title substring. Includes an interactive picker with live running-window discovery and 17 built-in presets.
- **12 Rotating Dark Covers & Multi-Monitor Support:** Ships with 12 realistic developer/analytics dark screens (`boss_covers/cover_01.png`–`cover_12.png`) that rotate every 5 minutes with per-monitor offsets. Custom images also support `_2`, `_3`, ... filename suffixes for secondary monitors.
- **Core Audio Mute & Restore:** Mutes all active playback and capture (microphone) endpoints while leaving already-muted devices untouched, and restores their previous state on toggle back.
- **Media Auto-Pause (GSMTC):** Asynchronously pauses active WinRT media sessions (Edge, Chrome, Spotify, media players) on a dedicated MTA thread and resumes them when restored.
- **Stealth Indicator & Capture Protection:** Optional 3×3 px bottom-right corner indicator when active, plus `SetWindowDisplayAffinity` screen-capture exclusion enabled by default (`CaptureProtection=1`).
- **Portable & Single-Instance:** Statically linked CRT, zero installer, zero registry writes; settings are stored in `boss_key.ini` next to `BossKey.exe`.

## Usage

### Hotkeys

| Hotkey | Action |
| --- | --- |
| `Pause` | Toggle BossKey on / off (key event is swallowed) |
| `Left Ctrl + Left Alt` | Toggle BossKey on / off |
| `Right Ctrl + Right Alt` | Toggle BossKey on / off |

- `AltGr` (`Left Ctrl + Right Alt`) and synthetic/injected keystrokes (`LLKHF_INJECTED`) are ignored.
- A 400 ms cooldown prevents accidental double-toggles.

### System Tray

- **Left-click** the tray icon to open the Settings window.
- **Right-click** the tray icon for the context menu:
  - **Налаштування** — Open Settings
  - **Відновити вікна та звук** — Force-restore hidden windows, audio, and media
  - **Вийти** — Restore active state (if engaged) and exit

## Configuration (`boss_key.ini`)

Settings are saved next to `BossKey.exe` in `boss_key.ini` while preserving existing comments and unrelated sections:

```ini
[General]
CaptureProtection=1

[BossKey]
CoverMode=3
CoverApp=ahk_exe Code.exe, ahk_exe devenv.exe, ahk_exe EXCEL.EXE, ahk_exe WINWORD.EXE, ahk_exe notepad.exe
CoverImagePath=
PauseMedia=1
MuteAudio=1
ShowIndicator=1
```

- `CoverMode`: `0` = Disabled, `1` = App only, `2` = Image only, `3` = Hybrid.
- `CoverApp`: Comma- or semicolon-separated priority selectors (`ahk_exe ...`, `ahk_class ...`, `Foo.exe`, or title substring).
- `CoverImagePath`: Path to a custom PNG/JPG/BMP cover image (leave empty for the bundled 12-cover 5-minute rotation).
- `PauseMedia`, `MuteAudio`, `ShowIndicator`: `1` = enabled, `0` = disabled.
- `CaptureProtection`: `1` = exclude BossKey windows from screen capture (default), `0` = allow capture.

## Requirements & Known Limitations

- **OS:** Windows 10 / Windows 11 (x64).
- **UIPI Elevation Boundary:** Standard Windows security prevents a non-elevated `BossKey.exe` from hiding windows belonging to elevated (Administrator) processes. When this happens, BossKey displays a tray warning.
- **SmartScreen:** Release binaries are currently unsigned; verify checksums with `SHA256SUMS.txt` or build from source.

## Building from Source

### Prerequisites

- **CMake** 3.20+
- **Visual Studio Build Tools** (or Visual Studio) with **Desktop development with C++** and **Windows 10/11 SDK**

### Build, Test, and Package

```powershell
cmake -S . -B build -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

To generate the portable release ZIP archive (with `BossKey.exe`, `boss_covers/`, `LICENSE`, `README.md`, `README.uk.md`, and `CHANGELOG.md`):

```powershell
cpack --config build/CPackConfig.cmake -C Release -B dist
```

You can also run the isolated-desktop cover verification directly:

```powershell
.\build\bin\Release\bosskey_windows_tests.exe --isolated-cover
```

## License

Licensed under the [MIT License](LICENSE).

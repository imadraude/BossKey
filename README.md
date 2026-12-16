[English](README.md) | [Українська](README.uk.md)

# BossKey for Windows

**BossKey** is a lightweight, portable Windows utility (C++20 / Win32 / Direct2D) that instantly hides the active application's windows, covers the screen with a chosen work window or dark work-screen image, mutes audio/microphones, and pauses active media with a single hotkey.

> **Note:** The application's in-app UI (settings dialog, tray menu, notifications) is currently in **Ukrainian**.

## Features

- **Instant Process Hiding:** Hides all visible windows of the current foreground process while protecting Windows shell windows (`Shell_TrayWnd`, `Progman`, `WorkerW`) and BossKey's own UI.
- **Four Cover Modes:**
  - **Hybrid (default)** looks for a work window on the active application's monitor in priority order. It shows the graphical cover if the work window is unavailable, closed, minimized or moved to another monitor.
  - **App only:** Switches to a matching work window without displaying an image overlay.
  - **Image only:** The cover leaves space for the primary taskbar and fills secondary monitors. After switching from a fullscreen game, BossKey checks the taskbar for up to three seconds while the primary cover has focus. Windows auto-hide settings stay unchanged.
  - **Disabled:** Hides the active process and manages audio/media without showing a cover.
- **Work App Picker & Presets:** Configure priority apps via `ahk_exe Foo.exe`, `Foo.exe`, `ahk_class ClassName`, or window title substring. Includes an interactive picker with live running-window discovery and 17 built-in presets.
- **64 interactive workspace scenes.** BossKey can cycle through the scenes or keep one selected. On a second monitor it shows a companion scene.
- **Scene consoles.** Press the backtick key to open the simulated console for the active scene. Demo typing is enabled by default. Press F6 to switch to manual input, Tab for a suggested command, or Enter to run the current command.
- **Custom cover image.** Choose a file or capture your desktop in Settings. Use filename suffixes such as `_2` and `_3` for secondary monitors.
- **Audio and microphones.** BossKey mutes active playback and recording devices. It checks again after Windows reports a device change and every two seconds while active. A new microphone may transmit audio until the check completes. BossKey restores only devices it muted.
- **Media Auto-Pause (GSMTC):** Asynchronously pauses active WinRT media sessions (Edge, Chrome, Spotify, media players) on a dedicated MTA thread and resumes them when restored.
- **Game Auto-Pause (optional):** Choose between **Esc key** (sends a clean hardware scan code `Esc` before masking the screen) or **Process freeze** (0% CPU via Windows 10/11 `JobObjectFreezeInformation` so `win32k` natively skips frozen overlay input hooks with ~0.1 ms latency, with automatic fallback to `NtSuspendProcess` and crash recovery in `boss_recovery.ini`).
- **Stealth Indicator & Capture Protection:** Optional 3×3 px bottom-right corner indicator when active, plus `SetWindowDisplayAffinity` screen-capture exclusion enabled by default (`CaptureProtection=1`).
- **Portable & Single-Instance:** Statically linked CRT, zero installer, zero registry writes; settings are stored in `boss_key.ini` next to `BossKey.exe`.

## Usage

### Hotkeys

| Hotkey | Action |
| --- | --- |
| `Left Ctrl + Left Alt` | Toggle BossKey on / off |
| `Right Ctrl + Right Alt` | Toggle BossKey on / off |

- `AltGr` (`Left Ctrl + Right Alt`), `Left Alt + Right Alt`, and synthetic/injected keystrokes (`LLKHF_INJECTED`) are ignored.
- A 400 ms cooldown prevents accidental double-toggles.
- Hiding works immediately even while you hold a movement key. To restore, release other keys, then press and release Ctrl and Alt on the same side of one keyboard. An extra key cancels the restore gesture.

### System Tray

- **Left-click** the tray icon to open the Settings window.
- **Right-click** the tray icon for the context menu:
  - **Налаштування** — Open Settings
  - **Відновити вікна та звук** — Restore hidden windows, audio, and media. Select this again to retry a failed restoration.
  - **Вийти** — Restore active state (if engaged) and exit

If a window remains hidden after a restart, select **Відновити вікна та звук** in the tray. BossKey keeps pending actions in `boss_recovery.ini`. If the file is damaged, BossKey makes a copy with `.damaged-` in its name before writing new recovery data.

## Configuration (`boss_key.ini`)

Settings are saved next to `BossKey.exe` in `boss_key.ini` while preserving existing comments and unrelated sections:

```ini
[General]
CaptureProtection=1

[BossKey]
CoverMode=3
CoverStyle=1
LiveScene=0
CoverApp=ahk_exe Code.exe, ahk_exe devenv.exe, ahk_exe EXCEL.EXE, ahk_exe WINWORD.EXE, ahk_exe notepad.exe
CoverImagePath=
PauseMedia=1
MuteAudio=1
ShowIndicator=1
GamePauseMode=0
FreezeProcess=0
```

- `CoverMode`: `0` = Disabled, `1` = App only, `2` = Image only, `3` = Hybrid.
- `CoverApp`: Comma- or semicolon-separated priority selectors (`ahk_exe ...`, `ahk_class ...`, `Foo.exe`, or title substring).
- `CoverStyle`: `1` = interactive scenes (default), `0` = custom image.
- `LiveScene`: `0` = cycle through all 64 scenes, `1` to `64` = keep a specific scene.
- Each scene has a separate shuffled cycle of six layouts, including when pinned. Hiding the cover saves the rotation in `scene_rotation.bin` next to the settings. Commands and notes are excluded.
- F7 changes the layout manually. Right-click for panels, actions and notes. Drag a floating panel by its title bar. The terminal docks below the workspace. Drag its header to resize it. Closing it restores the previous output panel. F8 edits a temporary note, Enter saves it in the current session and Esc cancels. Workspaces 17–64 support `set <integer>` and `reset` to override and release a reading.
- Each scene shuffles short sequences of related commands. A cycle covers 12 queries for each of four targets. Workspaces 17–64 also include one action per target. Reports appear in batches and use simulated data. Commands never run in a system shell or contact a server.
- Each workspace from 17 to 64 has four tabs. In WAN Latency, open History, select a probe and switch to Statistics. The graph and console report use the same time series. Power BI supports regional breakdowns. Postman shows parameters, headers, request bodies and response checks.
- When the terminal opens, Explorer docks on the right at widths of at least 1230 logical pixels. On narrower screens it hides until you close the terminal. Closing the terminal restores the previous layout.
- Workspaces 17–64 use simulated local data and shared layouts. Use the mouse or arrow keys to select tabs and objects. Enter opens the console. F6 switches from assisted typing to manual commands including `help`, `view <tab>`, `select <name>`, `next`, `prev` and `inspect`. F2/F3 change scenes.
- `CoverImagePath` sets a custom PNG/JPG/BMP cover image. BossKey uses an interactive scene if the path is empty or the image cannot be opened.
- `PauseMedia`, `MuteAudio`, `ShowIndicator`: `1` = enabled, `0` = disabled.
- `GamePauseMode`: `0` = Disabled (default), `1` = Send `Esc` (smooth, fullscreen games), `2` = Freeze process (0% CPU via `JobObjectFreezeInformation`, fallback `NtSuspendProcess`).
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

To generate the portable release ZIP archive:

```powershell
cpack --config build/CPackConfig.cmake -C Release -B dist
```

You can also run the isolated-desktop cover verification directly:

```powershell
.\build\bin\Release\bosskey_windows_tests.exe --isolated-cover
```

## License

Licensed under the [MIT License](LICENSE).

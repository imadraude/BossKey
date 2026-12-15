# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed
- Replaced bundled PNG covers with 16 interactive scenes. Custom images and desktop captures remain available.

## [1.0.0] - 2026-11-26

### Added
- Standalone portable Windows x64 `BossKey.exe` with static CRT linking and Per-Monitor V2 DPI awareness.
- Global low-level keyboard hook supporting `Pause`, `Left Ctrl + Left Alt`, and `Right Ctrl + Right Alt` (with AltGr rejection, injected-key filtering, and a 400 ms toggle guard).
- Instant hiding of all windows belonging to the foreground process while protecting Windows shell windows and BossKey's own UI.
- Four cover modes: Hybrid (`app_only` with `image_only` fallback), App only, Image only, and Disabled.
- Interactive Direct2D/DirectWrite settings window and custom tray menu with running-window discovery and 17 built-in work application presets.
- 12 dark work-screen covers (`boss_covers/cover_01.png`–`cover_12.png`) with 5-minute rotation, multi-monitor offset support, and custom image suffix support (`_2`, `_3`, ...).
- Windows Core Audio mute/restore for active render and capture (microphone) endpoints without altering already-muted devices.
- Asynchronous WinRT Global System Media Transport Controls (GSMTC) media pause/resume on a dedicated MTA worker thread.
- Stealth 3×3 px bottom-right active indicator and screen-capture protection (`CaptureProtection=1` by default via `SetWindowDisplayAffinity`).
- Comment-preserving portable configuration in `boss_key.ini` alongside `BossKey.exe`.
- Portable (`bosskey_core`) and Windows (`bosskey_windows`, `bosskey_windows_isolated`) CTest test suites, CPack ZIP packaging, and GitHub Actions CI/Release workflows.

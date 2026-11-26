# Security Policy

## Supported Versions

| Version | Supported |
| ------- | ------------------ |
| 1.0.x   | :white_check_mark: |

## Reporting a Vulnerability

If you discover a security issue in BossKey, please do not open a public issue with exploit details.
Instead, report it privately via **GitHub Security Advisories** ("Report a vulnerability" in the repository's **Security** tab), or contact the maintainer directly.

Please include:
- A description of the vulnerability and affected component
- Steps to reproduce or a minimal proof of concept
- Your Windows version and build configuration

## Transparency Notes on System APIs

BossKey is a local desktop utility and makes no network connections. To implement panic-button functionality, it uses standard documented Windows APIs:
- `SetWindowsHookExW(WH_KEYBOARD_LL, ...)` to detect `Pause` and `Ctrl + Alt` globally while ignoring injected events (`LLKHF_INJECTED`) and `AltGr`.
- `ShowWindowAsync` / `SetForegroundWindow` to hide and restore foreground application windows and activate a chosen work window.
- `IMMDeviceEnumerator` / `IAudioEndpointVolume` (Core Audio) and WinRT GSMTC to mute/unmute audio endpoints and pause/resume active media.
- `SetWindowDisplayAffinity` (`WDA_EXCLUDEFROMCAPTURE`) when `CaptureProtection=1` is enabled so BossKey's own cover and settings windows stay hidden from screen capture.

Because release binaries are currently unsigned with an EV/Authenticode certificate, Windows SmartScreen may show an "Unknown publisher" prompt on first launch. You can verify the download against `SHA256SUMS.txt` or build directly from source.

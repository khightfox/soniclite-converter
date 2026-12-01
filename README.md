# SonicLite Converter

**Small. Fast. Efficient.**

> A lightweight native Windows audio converter built with C++20 and the native Win32 API. Supports MP3, WAV, OGG Vorbis, and M4A (AAC) conversion.

[![Platform](https://img.shields.io/badge/platform-Windows%2010%20%2F%2011-0078D6)](#supported-windows-versions--architectures)
[![Language](https://img.shields.io/badge/C%2B%2B-20-00599C)](#building-from-source)
[![GUI](https://img.shields.io/badge/UI-Native%20Win32-2ea44f)](#features)
[![Source License](https://img.shields.io/badge/source%20license-MIT-blue)](LICENSE)

SonicLite Converter is a native Windows desktop application for converting local media files and user-authorized direct media URLs into **MP3**, **WAV**, **OGG Vorbis**, or **M4A (AAC)**. It is engineered for correctness, low idle RAM (~30 MB), instant startup, small executable footprint (~1.7 MB), and strong subprocess/network safety — **without** Electron, Chromium, WebView, Qt, .NET, Python, telemetry, or background services.

---

## Features

- **Pure Native Win32 Interface:** Built with standard Win32 controls, Common Controls v6, `PerMonitorV2` DPI awareness, keyboard navigation, and drag-and-drop file selection.
- **Offline-First Local Conversion:** Convert local audio files or extract audio tracks from local video files completely offline.
- **Four Supported Output Formats:**
  - **MP3** (`libmp3lame`) — `64`, `96`, `128`, `192`, `256`, `320 kbps`
  - **WAV** (Uncompressed PCM) — `16-bit PCM` (`pcm_s16le`), `24-bit PCM` (`pcm_s24le`), `32-bit Float` (`pcm_f32le`)
  - **OGG Vorbis** (`libvorbis`) — native Vorbis quality scale `-1` through `10`
  - **M4A** (`aac` with `+faststart`) — `64`, `96`, `128`, `192`, `256`, `320 kbps`
- **Smart Profiles & Format-Aware Controls:** Quality presets (`Low`, `Normal`, `High`, `Very High`, `Best Available`, `Custom`), sample rates (`22050`–`96000 Hz`, validated per encoder), channels (`Preserve Original`, `Mono`, `Stereo`), and metadata preservation. Controls that do not apply to the chosen format are automatically disabled.
- **Multi-Worker Task Engine:** Bounded task queue with `1`–`4` configurable worker threads (default: `2`), real-time `-progress pipe:1` reporting, responsive cancellation, retry, atomic temporary output staging, overwrite protection, and Windows Job Object protection against orphaned FFmpeg processes.
- **Authorized Direct URL Handling:** Native WinHTTP client with mandatory TLS certificate validation, connection/read timeouts, `Content-Type` validation, download size limits, SSRF blocking (localhost, private IPv4/IPv6, link-local, cloud metadata), and per-hop redirect revalidation.
- **SQLite Conversion History & Persistent Settings:** Embedded SQLite `3.54.1` database in `%APPDATA%\SonicLite Converter` using prepared statements and schema migrations, with history search, format/status filters, one-click reconvert using saved settings, and safe record deletion (never deletes media files on disk).
- **Zero Telemetry & Standard User Execution:** Runs as standard user (`asInvoker`), stores all user data and rotating diagnostic logs in `%APPDATA%\SonicLite Converter`, and installs no background services.

---

## Supported Windows Versions & Architectures

| Architecture | App Binary | Bundled FFmpeg | Verification Status |
|---|---|---|---|
| **Windows 10 / 11 x64 (64-bit)** | `SonicLite.exe` (~1.7 MB, PE `0x8664`) | Verified LGPL v3 (`FFmpeg n9.1`, BtbN, SHA-256 verified) | Verified with full 5/5 CTest suite, live GUI E2E tests, clean installer test, uninstaller test, and portable ZIP test on Windows 11 x64 |
| **Windows 10 / 11 x86 (32-bit)** | `SonicLite.exe` (~1.4 MB, PE `0x014C`) | Not bundled by default *(mainstream distributors BtbN & gyan.dev dropped 32-bit prebuilt binaries)* | Shared C++20 source compiles cleanly and passes unit tests under WoW64; full x86 release packaging requires supplying verified `i686` LGPL FFmpeg binaries and testing on 32-bit Windows |

---

## Installation

### Windows x64 (Recommended)

Download the latest release assets from **[GitHub Releases](https://github.com/khightfox/soniclite-converter/releases/latest)**:

- **`SonicLite-x64-Setup.exe`** — Per-user Inno Setup installer (no Administrator privileges required). Includes Start Menu shortcut, optional Desktop shortcut, uninstaller, bundled LGPL v3 FFmpeg/FFprobe, and notices.
- **`SonicLite-x64-portable.zip`** — Self-contained portable archive. Extract to any writable folder and run `SonicLite.exe`.
- **`SHA256SUMS.txt`** — Verify artifact integrity before running.

---

## Quick Usage

1. Click **Browse File...** (or drag and drop local audio/video files onto the window), or paste an authorized direct media URL (`http://` or `https://`).
2. Select your target **Format**, **Preset** (or customize Bitrate / PCM Depth / Vorbis Quality, Sample Rate, and Channels), and **Output Folder**.
3. Click **Start Conversion** to process one or multiple files concurrently.
4. Use **Tools → Conversion History...**, **Tools → FFmpeg Diagnostics...**, and **Settings → Preferences...** to manage history, worker concurrency (`1`–`4`), and defaults.

For detailed instructions, see [docs/USER_GUIDE.md](docs/USER_GUIDE.md).

---

## Building from Source

### Prerequisites
- Windows 10/11 with **Visual Studio 2022 / 2026** (MSVC C++20 + Windows 10/11 SDK) or **MinGW-w64**
- **CMake 3.20+** & **CTest**
- **FFmpeg & FFprobe** (x64 LGPL static build placed in `external/ffmpeg/win64/` — see [external/ffmpeg/win64/README.md](external/ffmpeg/win64/README.md))
- **SQLite 3.54.1 Amalgamation** (included in `external/sqlite/amalgamation/`, Public Domain)
- **Inno Setup 6** *(optional, for building Windows installers)*

### Build & Test Commands (MSVC x64)

```powershell
cmake --preset win64
cmake --build --preset win64-release
ctest --preset win64-release --output-on-failure
```

For full build instructions (including x86, MinGW-w64, dependency overrides, and Inno Setup packaging), see [docs/BUILDING.md](docs/BUILDING.md).

---

## Licensing & Third-Party Notices

- **SonicLite Converter original source code** is licensed under the **MIT License** — see [LICENSE](LICENSE).
- **FFmpeg & FFprobe** (bundled as separate external subprocesses in release packages) are licensed under **GNU LGPL v3.0** (configured without `--enable-gpl`).
- **SQLite** (`3.54.1` amalgamation) is **Public Domain**.
- Full dependency versions, download provenance, SHA-256 checksums, and corresponding source links are documented in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

---

## Known Limitations

- **No YouTube Stream Extraction:** YouTube URLs are recognized solely to inform the user that direct YouTube downloading/stream extraction is not supported. Convert local media files you own or are authorized to process instead.
- **No Active FFmpeg Pause Button:** Pausing running FFmpeg processes is intentionally omitted to avoid corrupted partial outputs; use **Cancel Task** and **Retry** instead.
- **Upsampling:** Selecting a higher sample rate than the original recording does not restore lost audio quality.
- **x86 Bundled FFmpeg:** Official mainstream Windows FFmpeg build pipelines no longer publish 32-bit prebuilt binaries; see [external/ffmpeg/win32/README.md](external/ffmpeg/win32/README.md).

---

## Project Documentation

- [Architecture Overview](docs/ARCHITECTURE.md)
- [Build Instructions](docs/BUILDING.md)
- [User Guide](docs/USER_GUIDE.md)
- [Security Policy](SECURITY.md) & [Security Verification](docs/SECURITY.md)
- [Release Checklist](docs/RELEASE_CHECKLIST.md)
- [Contributing Guide](CONTRIBUTING.md)
- [Third-Party Notices](THIRD_PARTY_NOTICES.md)

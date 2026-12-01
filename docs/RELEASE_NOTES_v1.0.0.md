# SonicLite Converter v1.0.0 — Release Notes

**Small. Fast. Efficient.**

Initial public release of **SonicLite Converter**, a lightweight native Windows audio converter built in C++20 with the native Win32 API and Common Controls.

## Highlights

- **Pure Native Windows Desktop App:** Built with Win32 API, Common Controls v6, PerMonitorV2 DPI awareness, drag-and-drop, and static CRT linking (~1.7 MB main executable, ~30 MB idle RAM, zero background services, zero telemetry).
- **Audio Conversion Formats:**
  - **MP3** (`libmp3lame`, 64–320 kbps)
  - **WAV** (16-bit PCM, 24-bit PCM, 32-bit Float)
  - **OGG Vorbis** (`libvorbis`, quality scale `-1` to `10`)
  - **M4A AAC** (`aac` with `+faststart`, 64–320 kbps)
  - Configurable sample rates (`22050`–`96000 Hz`, validated per encoder) and channels (`Preserve Original`, `Mono`, `Stereo`).
- **Multi-Worker Task Engine:** Bounded task queue with 1–4 configurable worker threads (default: 2), machine-readable FFmpeg progress reporting, safe cancellation, retry, and Windows Job Object orphan protection.
- **Authorized Direct URL Downloads:** Native WinHTTP client with strict TLS validation, SSRF blocking (localhost, private IPv4/IPv6, cloud metadata), per-hop redirect revalidation, Content-Type filtering, and download size/timeout caps. YouTube URLs are recognized with clear policy guidance without stream extraction.
- **SQLite History & Persistent Settings:** Embedded SQLite `3.54.1` database in `%APPDATA%\SonicLite Converter` with search, filters, reconvert from saved settings, safe row-only history deletion, and rotating diagnostic logs.

## Packages

### Windows x64 (64-bit) — Verified & Recommended
- `SonicLite-x64-Setup.exe` — Per-user Inno Setup installer (no admin required) with bundled LGPL v3 FFmpeg `n9.1`.
- `SonicLite-x64-portable.zip` — Self-contained portable archive with bundled LGPL v3 FFmpeg `n9.1`.

### Windows x86 (32-bit) — Source & App Binary Note
- The native x86 application binary (`SonicLite.exe`, PE `0x014C`) builds cleanly from the shared codebase and passes all non-FFmpeg unit tests under WoW64.
- Because mainstream official Windows FFmpeg distributors (BtbN and gyan.dev) no longer publish 32-bit (`win32`) prebuilt binaries, a complete bundled `SonicLite-x86-Setup.exe` is **not** shipped in v1.0.0 until a verified LGPL `i686` FFmpeg build is compiled and tested on a 32-bit Windows environment.

## Third-Party Licensing

- SonicLite Converter source code: **MIT License** (`LICENSE`).
- Bundled FFmpeg & FFprobe (`n9.1`, x64): **LGPL v3.0** (`ffmpeg/LICENSE.txt`, `THIRD_PARTY_NOTICES.md`).
- Embedded SQLite (`3.54.1`): **Public Domain**.

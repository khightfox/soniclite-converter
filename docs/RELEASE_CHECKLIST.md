# Release Checklist — SonicLite Converter

Before publishing a public GitHub release:

## Build & Automated Testing
- [ ] Clean build succeeds with zero errors and zero warnings for target architecture(s) (`build/win64`, `build/win32`).
- [ ] All CTest suites pass (`conversion_profiles`, `source_validation`, `ffmpeg_conversion`, `task_queue`, `settings_and_database`).
- [ ] PE machine headers verified for every packaged `.exe` (never mix `0x8664` x64 and `0x014C` x86).

## Conversion & Reliability Verification
- [ ] MP3 (`libmp3lame`), WAV (16-bit, 24-bit, 32-bit float), OGG Vorbis (`libvorbis`), and M4A (`aac`) conversions verified via FFprobe.
- [ ] Progress reporting, cancellation, multi-worker concurrency, overwrite protection, low-disk-space handling, and orderly shutdown verified.
- [ ] SQLite history search/filter/delete and settings persistence across restarts verified.

## Security & Licensing Compliance
- [ ] SSRF protections (localhost, private IPv4/IPv6, cloud metadata, redirect revalidation) verified.
- [ ] YouTube URL policy verified (no stream extraction).
- [ ] `LICENSE`, `THIRD_PARTY_NOTICES.md`, and `ffmpeg/LICENSE.txt` included and accurate (exact versions, download URLs, SHA-256 hashes, LGPL/Public Domain notices).
- [ ] No private media files, personal settings, logs, or unlicensed binaries present in Git repository or release artifacts.

## Installer & Portable Packaging
- [ ] `SonicLite-x64-Setup.exe` compiled with Inno Setup, clean installation tested, installed app launched, and clean uninstallation verified.
- [ ] `SonicLite-x64-portable.zip` extracted to clean directory and launch verified.
- [ ] x86 release artifacts only published if matching verified `0x014C` x86 FFmpeg binaries are bundled and tested on a supported 32-bit Windows environment.
- [ ] SHA-256 checksums published alongside GitHub Release assets.

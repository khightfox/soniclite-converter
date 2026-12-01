# Third-Party Notices & License Compliance

SonicLite Converter's original source code is licensed under the **MIT License** (see `LICENSE`).
The third-party components listed below are used or bundled separately under their own licenses. **Do not treat bundled third-party binaries as MIT-licensed.**

---

## 1. FFmpeg & FFprobe (External Subprocess Engine)

- **Component:** FFmpeg (`ffmpeg.exe`) and FFprobe (`ffprobe.exe`)
- **Integration Method:** Executed as separate child processes via `CreateProcessW` (not statically or dynamically linked into `SonicLite.exe`).
- **x64 Version Verified:** `n9.1-7-gb19b76de55-20261130`
- **x64 Architecture:** Windows x64 (`AMD64`, PE Machine `0x8664`)
- **x64 Source & Provenance:** BtbN / FFmpeg-Builds (`https://github.com/BtbN/FFmpeg-Builds/releases`)
- **x64 Asset:** `ffmpeg-n9.1-latest-win64-lgpl-9.1.zip`
- **x64 Verified SHA-256:** `409E8F9FA881FFD0736CD58237D5B40BC7D1ED204907D5C0D2D68758FC980C4C`
- **License:** **GNU Lesser General Public License v3.0 (LGPL-3.0)**
  - Configured with `--enable-version3` and **without** `--enable-gpl` (`--disable-libx264`, `--disable-libx265`, `--disable-libxvid`, `--disable-libvidstab`).
  - Enabled audio encoders used by SonicLite Converter:
    - `libmp3lame` (MP3) — LGPL-2.0-or-later
    - `pcm_s16le`, `pcm_s24le`, `pcm_f32le` (WAV PCM) — FFmpeg built-in (LGPL)
    - `libvorbis` (OGG Vorbis) — BSD-3-Clause
    - `aac` (M4A AAC) — FFmpeg native AAC encoder (LGPL)
- **Bundled License Text:** `ffmpeg/LICENSE.txt` is packaged alongside `ffmpeg.exe` and `ffprobe.exe` in every release installer and portable ZIP.
- **Corresponding Source Code:**
  - FFmpeg upstream source: `https://git.ffmpeg.org/ffmpeg.git` (commit `b19b76de55`, branch/tag `n9.1`)
  - BtbN build scripts and dependency recipes: `https://github.com/BtbN/FFmpeg-Builds`
- **x86 (32-bit) Status:** Official mainstream Windows FFmpeg build pipelines (BtbN and gyan.dev) currently distribute x64/ARM64 only and do not publish official 32-bit (`win32`) prebuilt binaries. Therefore, x86 FFmpeg binaries are **not** bundled unless separately compiled from verified LGPL source for `i686-w64-mingw32` and documented here.

---

## 2. SQLite (Embedded Local Database)

- **Component:** SQLite Amalgamation (`sqlite3.c`, `sqlite3.h`)
- **Version Verified:** `3.54.1`
- **Architectures:** Compiled natively from C source separately for both **x64** and **x86**.
- **Source & Provenance:** Official SQLite website (`https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip`)
- **Verified SHA-256:** `0A9C8E34352DAD46006AA82836D5383BFF9DC6BC9CE5A60553C05AA30E6AD1F9`
- **License:** **Public Domain** (`https://www.sqlite.org/copyright.html`)
- **Notes:** Compiled with `SQLITE_THREADSAFE=1`, `SQLITE_OMIT_LOAD_EXTENSION`, and `SQLITE_DEFAULT_FOREIGN_KEYS=1`.

---

## 3. Compiler Runtime & Windows OS Components

- **Microsoft Visual C++ Runtime:** `SonicLite.exe` is compiled with MSVC (Visual Studio 2026, toolset `14.51` / compiler `19.51`) using static CRT linking (`/MT`) in Release builds. No separate VC++ Redistributable DLLs are packaged in the installer. Redistributable rights are governed by the Microsoft Visual Studio License Terms.
- **Windows API / Common Controls / WinHTTP / Winsock:** Dynamically linked against standard Windows 10/11 operating system libraries (`kernel32.dll`, `user32.dll`, `gdi32.dll`, `comctl32.dll`, `shell32.dll`, `ole32.dll`, `comdlg32.dll`, `winhttp.dll`, `ws2_32.dll`), which are provided by Windows and are not redistributed.

---

## 4. Installer Tooling (Build-Time Only)

- **Inno Setup:** Used at release build time to generate `SonicLite-x64-Setup.exe` (and `SonicLite-x86-Setup.exe` when applicable). Governed by the Inno Setup License (`https://jrsoftware.org/files/is/license.txt`).

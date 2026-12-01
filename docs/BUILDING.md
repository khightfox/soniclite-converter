# Building SonicLite Converter

This guide provides reproducible build instructions for **SonicLite Converter** on Windows 10/11.

## Prerequisites

1. **Compiler & Windows SDK:**
   - Visual Studio 2022 or 2026 with **Desktop development with C++** workload (MSVC C++20 compiler for x64 and x86, Windows 10/11 SDK `10.0.26100.0` or newer).
   - **CMake 3.20+** and **CTest** (bundled with Visual Studio or standalone from `cmake.org`).
2. **SQLite Amalgamation:**
   - Located in `external/sqlite/amalgamation/` (`sqlite3.c` and `sqlite3.h`, version `3.54.1` from `https://www.sqlite.org/download.html`).
   - Compiled natively per architecture by CMake (zero binary mixing).
3. **FFmpeg & FFprobe (Architecture-Specific):**
   - **x64 (`external/ffmpeg/win64/`):** Download the verified static LGPL build from [BtbN/FFmpeg-Builds Releases](https://github.com/BtbN/FFmpeg-Builds/releases) (e.g., `ffmpeg-n9.1-latest-win64-lgpl-9.1.zip`), verify its SHA-256 against `checksums.sha256`, and copy `ffmpeg.exe`, `ffprobe.exe`, and `LICENSE.txt` into `external/ffmpeg/win64/`.
   - **x86 (`external/ffmpeg/win32/`):** Official mainstream distributors (BtbN and gyan.dev) currently publish x64/ARM64 only. Never place x64 binaries in `external/ffmpeg/win32/`. If you compile your own 32-bit LGPL FFmpeg (`i686-w64-mingw32`), verify its PE header is `0x014C` (x86) and copy `ffmpeg.exe`, `ffprobe.exe`, and `LICENSE.txt` into `external/ffmpeg/win32/`.
4. **Inno Setup 6** *(optional, for building installers)*:
   - Install via `winget install --id JRSoftware.InnoSetup --exact --scope user`.

---

## Building with Visual Studio (MSVC)

### Using CMake Presets (Visual Studio 2026)

```powershell
# x64 (64-bit)
cmake --preset win64
cmake --build --preset win64-debug
cmake --build --preset win64-release
ctest --preset win64-release --output-on-failure

# x86 (32-bit)
cmake --preset win32
cmake --build --preset win32-debug
cmake --build --preset win32-release
ctest --preset win32-release --output-on-failure
```

### Manual CMake Commands (Any Visual Studio Version)

```powershell
# x64
cmake -S . -B build/win64 -A x64 -DSONICLITE_FFMPEG_DIR="path/to/ffmpeg/win64"
cmake --build build/win64 --config Release
ctest --test-dir build/win64 -C Release --output-on-failure

# x86
cmake -S . -B build/win32 -A Win32 -DSONICLITE_FFMPEG_DIR="path/to/ffmpeg/win32"
cmake --build build/win32 --config Release
ctest --test-dir build/win32 -C Release --output-on-failure
```

### Build Options

| CMake Variable | Default | Description |
|---|---|---|
| `SONICLITE_BUILD_TESTS` | `ON` | Build automated CTest suites |
| `SONICLITE_STATIC_CRT` | `ON` | Link MSVC runtime statically (`/MT`) to avoid external VC++ redistributable DLLs |
| `SONICLITE_FFMPEG_DIR` | `external/ffmpeg/<win64\|win32>` | Path containing architecture-matching `ffmpeg.exe`, `ffprobe.exe`, and `LICENSE.txt` |

---

## Building with MinGW-w64 (Separate Toolchain)

Never mix MSVC and MinGW-w64 object files or libraries. Use an isolated MSYS2 MinGW shell matching the target architecture:

- **x64 (`MINGW64` shell):**
  ```bash
  cmake -S . -B build/mingw64 -G Ninja -DCMAKE_BUILD_TYPE=Release
  cmake --build build/mingw64
  ctest --test-dir build/mingw64 --output-on-failure
  ```
- **x86 (`MINGW32` shell):**
  ```bash
  cmake -S . -B build/mingw32 -G Ninja -DCMAKE_BUILD_TYPE=Release
  cmake --build build/mingw32
  ctest --test-dir build/mingw32 --output-on-failure
  ```

---

## Packaging Installers & Portable Builds

After building `Release` and staging verified matching FFmpeg binaries:

```powershell
# Compile x64 Inno Setup installer -> release/x64/SonicLite-x64-Setup.exe
iscc installer\windows-x64.iss

# Compile x86 Inno Setup installer (requires verified x86 FFmpeg in external/ffmpeg/win32/)
iscc installer\windows-x86.iss
```

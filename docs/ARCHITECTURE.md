# SonicLite Converter — Architecture Overview

## Design Philosophy

SonicLite Converter is a modular native Windows C++20 desktop application built directly on the **Win32 API**, **Common Controls v6**, **WinHTTP**, **SQLite**, and **FFmpeg/FFprobe**.

Key architectural priorities:
- Clear separation between GUI (`src/gui/`) and testable core logic (`soniclite_core` static library).
- Strict thread safety: worker threads never touch Win32 UI controls directly; all UI updates cross thread boundaries via `PostMessageW`.
- Defense-in-depth for external subprocesses, filesystem paths, SQLite queries, and network requests.
- Minimal idle footprint (~1.7 MB statically linked executable, zero background services, zero heavy UI frameworks).

## Module Breakdown

```text
src/
├── main.cpp                    # wWinMain Win32 entry point
├── app/
│   ├── application.*           # COM, Common Controls v6, logger startup, message loop, top-level exception safety
│   └── app_config.*            # Compile-time architecture detection & %APPDATA% per-user path helpers
├── gui/
│   ├── main_window.*           # DPI-aware Win32 window, format-aware profile UI, drag-and-drop, queue View
│   ├── controls.*              # Lightweight Win32 control & ListView helpers
│   └── dialogs.*               # Native file/folder pickers, Preferences, History, Diagnostics, Help, About
├── core/
│   ├── conversion_service.*    # Output formats, quality presets, encoder validation, safe atomic conversion pipeline
│   ├── media_info.*            # Probed media metadata model & summary formatting
│   └── source_validator.*      # Local file validation & initial URL/YouTube policy classification
├── ffmpeg/
│   ├── ffmpeg_runner.*         # Safe CreateProcessW wrapper, Windows Job Object, dual-pipe reader, -progress parser
│   └── ffprobe_runner.*        # FFprobe metadata extraction & stream verification
├── tasks/
│   ├── task.h                  # ConversionTask, TaskState, ProgressUpdate value types
│   ├── task_queue.*            # Bounded thread-safe FIFO queue (mutex + condition_variable)
│   └── worker_pool.*           # Fixed-size WorkerPool (1-4 threads) & WorkerManager (FFmpeg concurrency semaphore)
├── network/
│   ├── url_policy.*            # WinHttpCrackUrl parsing, YouTube restriction, IPv4/IPv6/DNS SSRF guard
│   └── winhttp_client.*        # TLS-enforced WinHTTP downloader, manual redirect revalidation, size/type/timeout caps
├── database/
│   ├── database.*              # RAII SQLite3 wrapper, prepared SqlStatement, PRAGMA user_version migrations
│   └── history_repository.*    # Parameterized CRUD, search, format/status filters, safe row-only deletion
├── settings/
│   └── settings.*              # AppSettings persistence in per-user SQLite DB with safe bounds clamping
└── utilities/
    ├── path_utils.*            # UTF-8/UTF-16 conversion, filename sanitization, disk space, unique temp paths
    └── logger.*                # Thread-safe rotating diagnostic log with URL credential redaction
```

## Concurrency & Lifecycle Flow

1. **UI Thread** runs the Win32 message loop and dispatches user actions.
2. **Startup Diagnostics Thread** checks bundled `ffmpeg.exe` / `ffprobe.exe`, version, license, and encoders without blocking window startup, posting `WM_APP+102` when ready.
3. **Worker Pool (1–4 threads)** pops `ConversionTask` items from the bounded `TaskQueue`:
   - If the task is an authorized direct URL, `WinHttpClient` validates DNS/SSRF on every hop and streams to an unpredictable temporary file.
   - An internal semaphore enforces `max_concurrent_ffmpeg` (1–4) before spawning `ffmpeg.exe`.
   - `FfmpegRunner` creates a Windows **Job Object** (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`), runs `CreateProcessW` with `CREATE_NO_WINDOW`, reads `stdout` (`-progress pipe:1`) and `stderr` on two dedicated reader threads to avoid pipe deadlock, and writes to a `.part` temporary file before atomically renaming on success.
   - Progress updates are posted safely to the UI thread via `PostMessageW(WM_APP+101)`.
4. **Orderly Shutdown (`WM_CLOSE`):** prompts if tasks are active, clears callbacks, cancels and joins all worker threads (killing active FFmpeg Job Objects cleanly), saves preferences, cleans up temporary files, closes SQLite, and logs clean exit.

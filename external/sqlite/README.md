# Embedded SQLite Amalgamation

SonicLite Converter compiles SQLite directly from the official **SQLite Amalgamation** (`external/sqlite/amalgamation/sqlite3.c` and `sqlite3.h`) as a static library per target architecture (`build/win64/` for x64 and `build/win32/` for x86).

- **Version:** `3.54.1`
- **Source:** `https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip`
- **SHA-256:** `0A9C8E34352DAD46006AA82836D5383BFF9DC6BC9CE5A60553C05AA30E6AD1F9`
- **License:** Public Domain (`https://www.sqlite.org/copyright.html`)

Compiling from amalgamation guarantees zero x86/x64 binary mixing, zero external `sqlite3.dll` runtime dependency, and identical behavior on both architectures.

# Bundled FFmpeg (Windows x86 / 32-bit)

Place verified 32-bit Windows (`win32` / PE machine `0x014C`) FFmpeg binaries in this directory:

- `ffmpeg.exe`
- `ffprobe.exe`
- `LICENSE.txt`

## Availability & Architecture Note

Mainstream Windows FFmpeg build pipelines (including BtbN/FFmpeg-Builds and gyan.dev) currently publish **x64** and **ARM64** builds only and no longer publish official 32-bit (`win32`) prebuilt binaries.

Never place 64-bit (`win64`) binaries inside `external/ffmpeg/win32/`.
To produce a complete x86 distribution, compile FFmpeg for `i686-w64-mingw32` (for example via MSYS2 `mingw-w64-i686` or Docker cross-compilation from official FFmpeg source) with LGPL configuration and the required encoders (`libmp3lame`, `libvorbis`, `aac`, `pcm_s16le`, `pcm_s24le`, `pcm_f32le`), verify the PE header is `x86 (0x014C)`, and record provenance and license details in `THIRD_PARTY_NOTICES.md`.

# Bundled FFmpeg (Windows x64)

Place verified 64-bit Windows (`win64`) FFmpeg binaries in this directory:

- `ffmpeg.exe`
- `ffprobe.exe`
- `LICENSE.txt`

## Verified Source

- **Distributor:** BtbN / FFmpeg-Builds (`https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases`)
- **Recommended Asset:** `ffmpeg-n9.1-latest-win64-lgpl-9.1.zip` (static LGPL build)
- **Integrity:** Verify against `checksums.sha256` from the same GitHub release before use.
- **Required Encoders:** `libmp3lame`, `pcm_s16le`, `pcm_s24le`, `pcm_f32le`, `libvorbis`, `aac`.

> Do not commit downloaded binaries directly to Git. Keep them local for builds and distribute release packages via GitHub Releases with `THIRD_PARTY_NOTICES.md`.

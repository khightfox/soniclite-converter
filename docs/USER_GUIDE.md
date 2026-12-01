# SonicLite Converter — User Guide

## 1. Selecting Media to Convert

### Local Media Files (Works 100% Offline)
- Click **Browse File...** (or **File > Open Media File(s)...**) to select one or multiple local audio or video files (MP3, WAV, FLAC, OGG, M4A, AAC, OPUS, MP4, MKV, MOV, AVI, WEBM, etc.).
- You can also **drag and drop** one or more media files directly onto the SonicLite window.
- Click **Validate Source** to inspect the media file with FFprobe (duration, audio codec, sample rate, and channel count). Video files without an audio track will display a clear error.

### Authorized Direct Media URLs
- Paste a direct `http://` or `https://` media URL into the **Source** box (or click **Paste**).
- Only direct media files you are authorized to download are supported.
- **YouTube URLs:** SonicLite recognizes YouTube links to explain that direct YouTube downloading/stream extraction is not supported. Convert locally available media files you own or are authorized to process instead.

## 2. Configuring Output Settings

1. **Format:** Choose **MP3**, **WAV PCM**, **OGG Vorbis**, or **M4A AAC**.
2. **Preset:** Select **Low**, **Normal**, **High**, **Very High**, or **Best Available**. Changing any individual dropdown automatically switches the preset to **Custom**.
3. **Format-Specific Controls:**
   - **MP3 & M4A:** Choose bitrate (`64` to `320 kbps`).
   - **WAV:** Choose PCM depth (`16-bit PCM`, `24-bit PCM`, or `32-bit Float`).
   - **OGG Vorbis:** Choose native Vorbis quality (`-1` lowest to `10` highest).
4. **Sample Rate:** Choose `22050`, `32000`, `44100`, `48000`, or `96000 Hz`.
   - *Note:* MP3 (`libmp3lame`) supports up to `48000 Hz` only. Upsampling beyond the original recording's sample rate does not improve audio quality.
5. **Channels:** Choose **Preserve Original**, **Mono**, or **Stereo**.
6. **Output Folder:** Click **Browse Folder...** to pick the destination folder (defaults to `Music\SonicLite`).

## 3. Running & Managing Conversions

- Click **Start Conversion** to add the file(s) to the task queue.
- Multiple tasks run concurrently according to your worker setting (default: 2 workers).
- **Cancel Task:** Stops the selected waiting or running task and deletes incomplete temporary files.
- **Retry:** Re-queues a failed or cancelled task.
- **Remove:** Removes a waiting or finished task from the queue list.
- **Open Output Folder:** Opens your output directory in Windows Explorer.

## 4. History, Preferences & Diagnostics

- **Tools > Conversion History...:** Search past conversions, filter by format or status, open the output folder, load saved settings to reconvert, or delete history entries (deleting history **never** deletes media files on disk).
- **Settings > Preferences...:** Configure default output directory, overwrite confirmation, worker threads (1–4), max concurrent FFmpeg processes (1–4), temp folder, automatic temp cleanup, and max direct download size.
- **Tools > FFmpeg Diagnostics...:** View build architecture, FFmpeg/FFprobe paths, version, license, encoder availability, SQLite database path, and diagnostic log location.
- **Tools > Open Logs Folder:** Opens `%APPDATA%\SonicLite Converter\logs\`.

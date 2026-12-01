#include "ffmpeg/ffprobe_runner.h"

#include "utilities/path_utils.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace soniclite {

namespace {

std::string ToLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

double SafeParseDouble(std::string_view s, double fallback = 0.0) {
    if (s.empty() || s == "N/A") return fallback;
    try {
        return std::stod(std::string(s));
    } catch (...) {
        return fallback;
    }
}

std::int64_t SafeParseInt64(std::string_view s, std::int64_t fallback = 0) {
    if (s.empty() || s == "N/A") return fallback;
    try {
        return std::stoll(std::string(s));
    } catch (...) {
        return fallback;
    }
}

} // namespace

FfprobeRunner::FfprobeRunner(std::filesystem::path custom_ffmpeg_dir)
    : ffmpeg_runner_(std::move(custom_ffmpeg_dir)) {}

MediaInfo FfprobeRunner::ProbeFile(const std::filesystem::path& file_path,
                                   std::atomic<bool>* cancel_flag) const {
    MediaInfo info{};
    const auto ffprobe = ffmpeg_runner_.ResolveFfprobePath();
    if (ffprobe.empty()) {
        info.error_message = L"FFprobe executable not found.";
        return info;
    }

    std::uint64_t disk_size = 0;
    if (!CanReadFile(file_path, &disk_size)) {
        info.error_message = L"Unable to read input media file.";
        return info;
    }

    const std::vector<std::wstring> args = {
        L"-v", L"error",
        L"-show_format",
        L"-show_streams",
        L"-of", L"default=noprint_wrappers=0",
        file_path.wstring()
    };

    const auto proc = FfmpegRunner::RunProcessSafe(ffprobe, args, cancel_flag, 30000);
    if (proc.cancelled) {
        info.error_message = L"Media inspection cancelled.";
        return info;
    }
    if (proc.timed_out) {
        info.error_message = L"Media inspection timed out.";
        return info;
    }
    if (!proc.launched) {
        info.error_message = proc.launch_error.empty() ? L"Failed to launch FFprobe." : proc.launch_error;
        return info;
    }
    if (proc.exit_code != 0) {
        info.error_message = L"Unsupported or corrupt media file.";
        return info;
    }

    info = ParseDefaultProbeOutput(proc.stdout_output);
    if (info.file_size_bytes == 0) {
        info.file_size_bytes = disk_size;
    }
    if (!info.valid) {
        info.error_message = L"Unsupported or unreadable media file.";
    } else if (!info.HasAudioStream()) {
        info.valid = false;
        info.error_message = L"No audio stream found in the selected file.";
    }
    return info;
}

MediaInfo FfprobeRunner::ParseDefaultProbeOutput(std::string_view output) {
    MediaInfo info{};
    enum class Section { None, Stream, Format };
    Section section = Section::None;

    bool in_audio_stream = false;
    AudioStreamInfo current_stream{};
    bool saw_format = false;

    std::istringstream iss{std::string(output)};
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        if (line == "[STREAM]") {
            section = Section::Stream;
            in_audio_stream = false;
            current_stream = AudioStreamInfo{};
            continue;
        }
        if (line == "[/STREAM]") {
            if (in_audio_stream) {
                info.audio_streams.push_back(current_stream);
            }
            section = Section::None;
            continue;
        }
        if (line == "[FORMAT]") {
            section = Section::Format;
            saw_format = true;
            continue;
        }
        if (line == "[/FORMAT]") {
            section = Section::None;
            continue;
        }

        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0, eq);
        const std::string val = line.substr(eq + 1);

        if (section == Section::Stream) {
            if (key == "index") {
                current_stream.index = static_cast<int>(SafeParseInt64(val, -1));
            } else if (key == "codec_type") {
                in_audio_stream = (val == "audio");
            } else if (key == "codec_name") {
                current_stream.codec_name = Utf8ToWide(val);
            } else if (key == "sample_rate") {
                current_stream.sample_rate = static_cast<int>(SafeParseInt64(val, 0));
            } else if (key == "channels") {
                current_stream.channels = static_cast<int>(SafeParseInt64(val, 0));
            } else if (key == "bit_rate") {
                current_stream.bit_rate = SafeParseInt64(val, 0);
            }
        } else if (section == Section::Format) {
            if (key == "format_name") {
                info.format_name = Utf8ToWide(val);
            } else if (key == "duration") {
                info.duration_seconds = SafeParseDouble(val, 0.0);
            } else if (key == "size") {
                const auto sz = SafeParseInt64(val, 0);
                info.file_size_bytes = sz > 0 ? static_cast<std::uint64_t>(sz) : 0;
            } else if (key == "bit_rate") {
                info.overall_bit_rate = SafeParseInt64(val, 0);
            } else if (key.rfind("TAG:", 0) == 0) {
                const std::string tag_key = ToLowerAscii(key.substr(4));
                if (tag_key == "title") {
                    info.title = Utf8ToWide(val);
                } else if (tag_key == "artist") {
                    info.artist = Utf8ToWide(val);
                } else if (tag_key == "album") {
                    info.album = Utf8ToWide(val);
                }
            }
        }
    }

    info.valid = saw_format || !info.audio_streams.empty();
    return info;
}

} // namespace soniclite

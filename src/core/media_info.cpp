#include "core/media_info.h"

#include "utilities/path_utils.h"

#include <sstream>

namespace soniclite {

std::wstring FormatMediaSummary(const MediaInfo& info) {
    if (!info.valid) {
        return info.error_message.empty() ? L"Invalid or unreadable media" : info.error_message;
    }

    std::wostringstream oss;
    if (!info.format_name.empty()) {
        oss << info.format_name;
    } else {
        oss << L"Media";
    }
    if (info.duration_seconds > 0.0) {
        oss << L" | " << FormatDurationSeconds(info.duration_seconds);
    }
    if (info.file_size_bytes > 0) {
        oss << L" | " << FormatByteSize(info.file_size_bytes);
    }
    if (!info.audio_streams.empty()) {
        const auto& stream = info.audio_streams.front();
        oss << L" | Audio: " << (stream.codec_name.empty() ? L"unknown" : stream.codec_name);
        if (stream.sample_rate > 0) {
            oss << L" " << stream.sample_rate << L" Hz";
        }
        if (stream.channels > 0) {
            oss << L" " << (stream.channels == 1 ? L"Mono" : (stream.channels == 2 ? L"Stereo" : std::to_wstring(stream.channels) + L"ch"));
        }
    } else {
        oss << L" | No audio stream";
    }
    return oss.str();
}

} // namespace soniclite

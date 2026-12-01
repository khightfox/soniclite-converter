#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace soniclite {

struct AudioStreamInfo {
    int index = -1;
    std::wstring codec_name;
    int sample_rate = 0;
    int channels = 0;
    std::int64_t bit_rate = 0;
};

struct MediaInfo {
    bool valid = false;
    std::wstring format_name;
    double duration_seconds = 0.0;
    std::uint64_t file_size_bytes = 0;
    std::int64_t overall_bit_rate = 0;
    std::wstring title;
    std::wstring artist;
    std::wstring album;
    std::vector<AudioStreamInfo> audio_streams;
    std::wstring error_message;

    bool HasAudioStream() const noexcept { return !audio_streams.empty(); }
};

std::wstring FormatMediaSummary(const MediaInfo& info);

} // namespace soniclite

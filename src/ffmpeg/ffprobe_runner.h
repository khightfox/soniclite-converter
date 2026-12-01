#pragma once

#include "core/media_info.h"
#include "ffmpeg/ffmpeg_runner.h"

#include <atomic>
#include <filesystem>

namespace soniclite {

class FfprobeRunner {
public:
    explicit FfprobeRunner(std::filesystem::path custom_ffmpeg_dir = {});

    // Inspect a local media file using FFprobe and populate MediaInfo
    MediaInfo ProbeFile(const std::filesystem::path& file_path,
                        std::atomic<bool>* cancel_flag = nullptr) const;

    // Parse raw FFprobe default-format stdout into MediaInfo (pure, unit-testable)
    static MediaInfo ParseDefaultProbeOutput(std::string_view output);

private:
    FfmpegRunner ffmpeg_runner_;
};

} // namespace soniclite

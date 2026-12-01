#pragma once

#include "core/media_info.h"
#include "ffmpeg/ffmpeg_runner.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace soniclite {

enum class OutputFormat {
    Mp3 = 0,
    Wav = 1,
    Ogg = 2,
    M4a = 3
};

enum class QualityPreset {
    Low = 0,
    Normal = 1,
    High = 2,
    VeryHigh = 3,
    BestAvailable = 4,
    Custom = 5
};

enum class WavBitDepth {
    Pcm16 = 0,
    Pcm24 = 1,
    Float32 = 2
};

enum class ChannelMode {
    PreserveOriginal = 0,
    Mono = 1,
    Stereo = 2
};

struct ConversionProfile {
    OutputFormat format = OutputFormat::Mp3;
    QualityPreset preset = QualityPreset::High;
    int bitrate_kbps = 192;                      // Used for MP3 and M4A
    int vorbis_quality = 5;                      // Used for OGG (-1 to 10)
    WavBitDepth wav_depth = WavBitDepth::Pcm16;  // Used for WAV
    int sample_rate_hz = 44100;                  // 22050, 32000, 44100, 48000, 96000
    ChannelMode channels = ChannelMode::PreserveOriginal;
    bool preserve_metadata = true;
};

struct ProfileValidationResult {
    bool valid = false;
    std::wstring error_message;
};

struct ConversionOptions {
    std::filesystem::path input_file;
    std::filesystem::path output_dir;
    std::wstring output_stem;
    ConversionProfile profile;
    bool overwrite_existing = false;
    bool auto_rename_if_exists = false;
    std::filesystem::path temp_dir;
    std::filesystem::path custom_ffmpeg_dir;
    std::uint64_t min_required_disk_override = 0; // 0 = estimate automatically (for testing low-disk checks)
};

struct ConversionResult {
    bool success = false;
    bool cancelled = false;
    std::filesystem::path final_output_path;
    MediaInfo input_info;
    std::uint64_t output_size_bytes = 0;
    std::wstring error_message;
    std::string technical_details;
};

inline constexpr std::array<int, 6> kSupportedBitratesKbps = {64, 96, 128, 192, 256, 320};
inline constexpr std::array<int, 5> kSupportedSampleRatesHz = {22050, 32000, 44100, 48000, 96000};
inline constexpr int kMinVorbisQuality = -1;
inline constexpr int kMaxVorbisQuality = 10;

std::wstring_view OutputFormatToDisplayName(OutputFormat fmt) noexcept;
std::wstring_view OutputFormatToShortCode(OutputFormat fmt) noexcept;
std::wstring_view OutputFormatToExtension(OutputFormat fmt) noexcept;
OutputFormat OutputFormatFromShortCode(std::wstring_view code) noexcept;

std::wstring_view QualityPresetToDisplayName(QualityPreset preset) noexcept;
std::wstring_view WavBitDepthToDisplayName(WavBitDepth depth) noexcept;
std::wstring_view ChannelModeToDisplayName(ChannelMode mode) noexcept;

// Required FFmpeg encoder name for a profile (e.g. libmp3lame, pcm_s16le, libvorbis, aac)
std::wstring_view GetRequiredEncoderName(const ConversionProfile& profile) noexcept;

// Map a preset to sensible format-specific encoding values
void ApplyQualityPreset(ConversionProfile& profile, QualityPreset preset) noexcept;

// Check if a sample rate is supported by the encoder for the format
bool IsSampleRateSupportedForFormat(OutputFormat fmt, int sample_rate_hz) noexcept;

// Validate all fields of a conversion profile
ProfileValidationResult ValidateConversionProfile(const ConversionProfile& profile);

// Human-readable summary of profile
std::wstring DescribeConversionProfile(const ConversionProfile& profile);

// Build structured FFmpeg argument list (no shell concatenation)
std::vector<std::wstring> BuildFfmpegConversionArgs(const std::wstring& input_path,
                                                    const std::wstring& output_path,
                                                    const ConversionProfile& profile,
                                                    bool overwrite_output = true);

// Estimate minimum disk space needed for conversion output (with safety headroom)
std::uint64_t EstimateOutputDiskBytes(const ConversionProfile& profile, const MediaInfo& input_info) noexcept;

// End-to-end safe local conversion: probes input, validates encoder & disk space,
// writes to unpredictable temp path, reports progress, handles cancel/cleanup, renames atomically.
ConversionResult ConvertLocalFile(
    const ConversionOptions& options,
    std::atomic<bool>* cancel_flag = nullptr,
    const std::function<void(const FfmpegProgress&)>& on_progress = nullptr,
    const FfmpegDiagnostics* cached_diagnostics = nullptr);

} // namespace soniclite

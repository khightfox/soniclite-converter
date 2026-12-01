#include "core/conversion_service.h"

#include "core/source_validator.h"
#include "ffmpeg/ffprobe_runner.h"
#include "utilities/path_utils.h"

#include <windows.h>

#include <algorithm>
#include <sstream>
#include <system_error>

namespace soniclite {

namespace {

void RemoveFileQuietly(const std::filesystem::path& path) {
    if (path.empty()) return;
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

} // namespace

std::wstring_view OutputFormatToDisplayName(OutputFormat fmt) noexcept {
    switch (fmt) {
        case OutputFormat::Mp3: return L"MP3 (.mp3)";
        case OutputFormat::Wav: return L"WAV PCM (.wav)";
        case OutputFormat::Ogg: return L"OGG Vorbis (.ogg)";
        case OutputFormat::M4a: return L"M4A AAC (.m4a)";
    }
    return L"MP3 (.mp3)";
}

std::wstring_view OutputFormatToShortCode(OutputFormat fmt) noexcept {
    switch (fmt) {
        case OutputFormat::Mp3: return L"MP3";
        case OutputFormat::Wav: return L"WAV";
        case OutputFormat::Ogg: return L"OGG";
        case OutputFormat::M4a: return L"M4A";
    }
    return L"MP3";
}

std::wstring_view OutputFormatToExtension(OutputFormat fmt) noexcept {
    switch (fmt) {
        case OutputFormat::Mp3: return L".mp3";
        case OutputFormat::Wav: return L".wav";
        case OutputFormat::Ogg: return L".ogg";
        case OutputFormat::M4a: return L".m4a";
    }
    return L".mp3";
}

OutputFormat OutputFormatFromShortCode(std::wstring_view code) noexcept {
    if (code == L"WAV" || code == L"wav") return OutputFormat::Wav;
    if (code == L"OGG" || code == L"ogg") return OutputFormat::Ogg;
    if (code == L"M4A" || code == L"m4a") return OutputFormat::M4a;
    return OutputFormat::Mp3;
}

std::wstring_view QualityPresetToDisplayName(QualityPreset preset) noexcept {
    switch (preset) {
        case QualityPreset::Low:           return L"Low";
        case QualityPreset::Normal:        return L"Normal";
        case QualityPreset::High:          return L"High";
        case QualityPreset::VeryHigh:      return L"Very High";
        case QualityPreset::BestAvailable: return L"Best Available";
        case QualityPreset::Custom:        return L"Custom";
    }
    return L"Normal";
}

std::wstring_view WavBitDepthToDisplayName(WavBitDepth depth) noexcept {
    switch (depth) {
        case WavBitDepth::Pcm16:   return L"16-bit PCM";
        case WavBitDepth::Pcm24:   return L"24-bit PCM";
        case WavBitDepth::Float32: return L"32-bit Float";
    }
    return L"16-bit PCM";
}

std::wstring_view ChannelModeToDisplayName(ChannelMode mode) noexcept {
    switch (mode) {
        case ChannelMode::PreserveOriginal: return L"Preserve Original";
        case ChannelMode::Mono:             return L"Mono";
        case ChannelMode::Stereo:           return L"Stereo";
    }
    return L"Preserve Original";
}

std::wstring_view GetRequiredEncoderName(const ConversionProfile& profile) noexcept {
    switch (profile.format) {
        case OutputFormat::Mp3:
            return L"libmp3lame";
        case OutputFormat::Wav:
            switch (profile.wav_depth) {
                case WavBitDepth::Pcm16:   return L"pcm_s16le";
                case WavBitDepth::Pcm24:   return L"pcm_s24le";
                case WavBitDepth::Float32: return L"pcm_f32le";
            }
            return L"pcm_s16le";
        case OutputFormat::Ogg:
            return L"libvorbis";
        case OutputFormat::M4a:
            return L"aac";
    }
    return L"libmp3lame";
}

void ApplyQualityPreset(ConversionProfile& profile, QualityPreset preset) noexcept {
    profile.preset = preset;
    if (preset == QualityPreset::Custom) {
        return;
    }

    switch (profile.format) {
        case OutputFormat::Mp3:
        case OutputFormat::M4a:
            switch (preset) {
                case QualityPreset::Low:           profile.bitrate_kbps = 96;  break;
                case QualityPreset::Normal:        profile.bitrate_kbps = 128; break;
                case QualityPreset::High:          profile.bitrate_kbps = 192; break;
                case QualityPreset::VeryHigh:      profile.bitrate_kbps = 256; break;
                case QualityPreset::BestAvailable: profile.bitrate_kbps = 320; break;
                case QualityPreset::Custom:        break;
            }
            if (profile.format == OutputFormat::Mp3 && profile.sample_rate_hz > 48000) {
                profile.sample_rate_hz = 48000;
            }
            break;

        case OutputFormat::Wav:
            switch (preset) {
                case QualityPreset::Low:
                case QualityPreset::Normal:
                    profile.wav_depth = WavBitDepth::Pcm16;
                    break;
                case QualityPreset::High:
                case QualityPreset::VeryHigh:
                    profile.wav_depth = WavBitDepth::Pcm24;
                    break;
                case QualityPreset::BestAvailable:
                    profile.wav_depth = WavBitDepth::Float32;
                    break;
                case QualityPreset::Custom:
                    break;
            }
            break;

        case OutputFormat::Ogg:
            switch (preset) {
                case QualityPreset::Low:           profile.vorbis_quality = 1;  break;
                case QualityPreset::Normal:        profile.vorbis_quality = 4;  break;
                case QualityPreset::High:          profile.vorbis_quality = 6;  break;
                case QualityPreset::VeryHigh:      profile.vorbis_quality = 8;  break;
                case QualityPreset::BestAvailable: profile.vorbis_quality = 10; break;
                case QualityPreset::Custom:        break;
            }
            break;
    }
}

bool IsSampleRateSupportedForFormat(OutputFormat fmt, int sample_rate_hz) noexcept {
    const bool in_list = std::find(kSupportedSampleRatesHz.begin(),
                                   kSupportedSampleRatesHz.end(),
                                   sample_rate_hz) != kSupportedSampleRatesHz.end();
    if (!in_list) {
        return false;
    }
    // MPEG-1/2 Layer III (libmp3lame) supports up to 48000 Hz only.
    if (fmt == OutputFormat::Mp3 && sample_rate_hz > 48000) {
        return false;
    }
    return true;
}

ProfileValidationResult ValidateConversionProfile(const ConversionProfile& profile) {
    if (!IsSampleRateSupportedForFormat(profile.format, profile.sample_rate_hz)) {
        if (profile.format == OutputFormat::Mp3 && profile.sample_rate_hz == 96000) {
            return {false, L"MP3 (libmp3lame) does not support 96000 Hz sample rate. Choose 48000 Hz or lower."};
        }
        return {false, L"Unsupported sample rate selected for the chosen output format."};
    }

    switch (profile.format) {
        case OutputFormat::Mp3:
        case OutputFormat::M4a: {
            const bool valid_bitrate = std::find(kSupportedBitratesKbps.begin(),
                                                 kSupportedBitratesKbps.end(),
                                                 profile.bitrate_kbps) != kSupportedBitratesKbps.end();
            if (!valid_bitrate) {
                return {false, L"Unsupported bitrate selected. Supported values: 64 to 320 kbps."};
            }
            break;
        }
        case OutputFormat::Ogg: {
            if (profile.vorbis_quality < kMinVorbisQuality || profile.vorbis_quality > kMaxVorbisQuality) {
                return {false, L"OGG Vorbis quality must be between -1 and 10."};
            }
            break;
        }
        case OutputFormat::Wav:
            break;
    }

    return {true, {}};
}

std::wstring DescribeConversionProfile(const ConversionProfile& profile) {
    std::wostringstream oss;
    oss << OutputFormatToShortCode(profile.format) << L" ";
    switch (profile.format) {
        case OutputFormat::Mp3:
        case OutputFormat::M4a:
            oss << profile.bitrate_kbps << L" kbps";
            break;
        case OutputFormat::Wav:
            oss << WavBitDepthToDisplayName(profile.wav_depth);
            break;
        case OutputFormat::Ogg:
            oss << L"Q" << profile.vorbis_quality;
            break;
    }
    oss << L" | " << profile.sample_rate_hz << L" Hz";
    if (profile.channels != ChannelMode::PreserveOriginal) {
        oss << L" | " << ChannelModeToDisplayName(profile.channels);
    }
    return oss.str();
}

std::vector<std::wstring> BuildFfmpegConversionArgs(const std::wstring& input_path,
                                                    const std::wstring& output_path,
                                                    const ConversionProfile& profile,
                                                    bool overwrite_output) {
    std::vector<std::wstring> args;
    args.reserve(28);

    args.push_back(L"-hide_banner");
    args.push_back(L"-nostdin");
    args.push_back(overwrite_output ? L"-y" : L"-n");
    args.push_back(L"-loglevel");
    args.push_back(L"error");
    args.push_back(L"-progress");
    args.push_back(L"pipe:1");
    args.push_back(L"-i");
    args.push_back(input_path);

    // Strip video / subtitles / data streams — audio output only
    args.push_back(L"-vn");
    args.push_back(L"-sn");
    args.push_back(L"-dn");

    if (profile.preserve_metadata) {
        args.push_back(L"-map_metadata");
        args.push_back(L"0");
    }

    args.push_back(L"-c:a");
    args.emplace_back(GetRequiredEncoderName(profile));

    switch (profile.format) {
        case OutputFormat::Mp3:
            args.push_back(L"-b:a");
            args.push_back(std::to_wstring(profile.bitrate_kbps) + L"k");
            args.push_back(L"-id3v2_version");
            args.push_back(L"3");
            break;

        case OutputFormat::Wav:
            // Uncompressed PCM — no bitrate argument
            break;

        case OutputFormat::Ogg:
            args.push_back(L"-q:a");
            args.push_back(std::to_wstring(profile.vorbis_quality));
            break;

        case OutputFormat::M4a:
            args.push_back(L"-b:a");
            args.push_back(std::to_wstring(profile.bitrate_kbps) + L"k");
            args.push_back(L"-movflags");
            args.push_back(L"+faststart");
            break;
    }

    args.push_back(L"-ar");
    args.push_back(std::to_wstring(profile.sample_rate_hz));

    if (profile.channels == ChannelMode::Mono) {
        args.push_back(L"-ac");
        args.push_back(L"1");
    } else if (profile.channels == ChannelMode::Stereo) {
        args.push_back(L"-ac");
        args.push_back(L"2");
    }

    switch (profile.format) {
        case OutputFormat::Mp3: args.push_back(L"-f"); args.push_back(L"mp3"); break;
        case OutputFormat::Wav: args.push_back(L"-f"); args.push_back(L"wav"); break;
        case OutputFormat::Ogg: args.push_back(L"-f"); args.push_back(L"ogg"); break;
        case OutputFormat::M4a: args.push_back(L"-f"); args.push_back(L"ipod"); break;
    }

    args.push_back(output_path);
    return args;
}

std::uint64_t EstimateOutputDiskBytes(const ConversionProfile& profile, const MediaInfo& input_info) noexcept {
    constexpr std::uint64_t kMinSafetyBytes = 2ULL * 1024ULL * 1024ULL; // 2 MB headroom
    const double duration = input_info.duration_seconds > 0.0 ? input_info.duration_seconds : 60.0;

    int channels = 2;
    if (profile.channels == ChannelMode::Mono) {
        channels = 1;
    } else if (profile.channels == ChannelMode::Stereo) {
        channels = 2;
    } else if (!input_info.audio_streams.empty() && input_info.audio_streams.front().channels > 0) {
        channels = input_info.audio_streams.front().channels;
    }

    double estimated = 0.0;
    switch (profile.format) {
        case OutputFormat::Wav: {
            int bytes_per_sample = 2;
            if (profile.wav_depth == WavBitDepth::Pcm24) bytes_per_sample = 3;
            else if (profile.wav_depth == WavBitDepth::Float32) bytes_per_sample = 4;
            estimated = duration * static_cast<double>(profile.sample_rate_hz) *
                        static_cast<double>(channels) * static_cast<double>(bytes_per_sample) * 1.15;
            break;
        }
        case OutputFormat::Mp3:
        case OutputFormat::M4a:
            estimated = duration * (static_cast<double>(profile.bitrate_kbps) * 1000.0 / 8.0) * 1.25;
            break;
        case OutputFormat::Ogg:
            estimated = duration * (320000.0 / 8.0) * 1.25;
            break;
    }

    return std::max<std::uint64_t>(kMinSafetyBytes, static_cast<std::uint64_t>(estimated) + kMinSafetyBytes);
}

ConversionResult ConvertLocalFile(
    const ConversionOptions& options,
    std::atomic<bool>* cancel_flag,
    const std::function<void(const FfmpegProgress&)>& on_progress,
    const FfmpegDiagnostics* cached_diagnostics) {

    ConversionResult result{};

    const auto profile_check = ValidateConversionProfile(options.profile);
    if (!profile_check.valid) {
        result.error_message = profile_check.error_message;
        return result;
    }

    if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
        result.cancelled = true;
        result.error_message = L"Task cancelled.";
        return result;
    }

    // 1. Validate local input file readability
    std::uint64_t input_bytes = 0;
    if (!CanReadFile(options.input_file, &input_bytes) || input_bytes == 0) {
        result.error_message = L"Input file is missing, unreadable, or empty.";
        return result;
    }

    // 2. Validate FFmpeg binary & required encoder availability
    FfmpegRunner ffmpeg(options.custom_ffmpeg_dir);
    FfmpegDiagnostics local_diag{};
    const FfmpegDiagnostics* diag = cached_diagnostics;
    if (diag == nullptr) {
        local_diag = ffmpeg.RunDiagnostics();
        diag = &local_diag;
    }
    if (!diag->ffmpeg_found) {
        result.error_message = L"FFmpeg executable not found.";
        return result;
    }

    const std::wstring_view required_encoder = GetRequiredEncoderName(options.profile);
    if (!diag->available_encoders.empty() && !diag->HasEncoder(required_encoder)) {
        result.error_message = L"Required encoder unavailable: " + std::wstring(required_encoder);
        return result;
    }

    // 3. Probe input media with FFprobe
    FfprobeRunner ffprobe(options.custom_ffmpeg_dir);
    result.input_info = ffprobe.ProbeFile(options.input_file, cancel_flag);
    if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
        result.cancelled = true;
        result.error_message = L"Task cancelled.";
        return result;
    }
    if (!result.input_info.valid || !result.input_info.HasAudioStream()) {
        result.error_message = result.input_info.error_message.empty()
            ? L"No audio stream found."
            : result.input_info.error_message;
        return result;
    }

    // 4. Validate output directory & disk space
    if (!CanWriteToDirectory(options.output_dir)) {
        result.error_message = L"Output directory is not writable.";
        return result;
    }

    const std::uint64_t required_space = options.min_required_disk_override > 0
        ? options.min_required_disk_override
        : EstimateOutputDiskBytes(options.profile, result.input_info);
    std::uint64_t available_space = 0;
    if (!HasSufficientDiskSpace(options.output_dir, required_space, &available_space)) {
        result.error_message = L"Insufficient disk space in output folder (available: " +
                               FormatByteSize(available_space) + L", required: " +
                               FormatByteSize(required_space) + L").";
        return result;
    }

    // 5. Resolve final output path and check overwrite protection
    const std::wstring stem = options.output_stem.empty()
        ? options.input_file.stem().wstring()
        : options.output_stem;
    std::filesystem::path final_path = BuildOutputFilePath(
        options.output_dir, stem, OutputFormatToExtension(options.profile.format));

    std::error_code ec;
    if (std::filesystem::exists(final_path, ec)) {
        if (options.auto_rename_if_exists) {
            final_path = MakeUniqueOutputPath(final_path);
        } else if (!options.overwrite_existing) {
            result.error_message = L"Output file already exists: " + final_path.filename().wstring();
            return result;
        }
    }

    // Prevent writing directly over the input file in-place
    if (std::filesystem::exists(final_path, ec) &&
        std::filesystem::equivalent(options.input_file, final_path, ec)) {
        final_path = MakeUniqueOutputPath(final_path);
    }

    // 6. Write to unpredictable temporary output path first (same dir for atomic move when possible)
    const std::filesystem::path staging_dir =
        (!options.temp_dir.empty() && CanWriteToDirectory(options.temp_dir))
            ? options.temp_dir
            : options.output_dir;
    const std::filesystem::path temp_output = CreateUniqueTempFilePath(
        staging_dir, L".soniclite_tmp_", L".part");

    const auto args = BuildFfmpegConversionArgs(
        options.input_file.wstring(), temp_output.wstring(), options.profile, true);

    const auto proc = ffmpeg.RunConversion(
        args, result.input_info.duration_seconds, cancel_flag, on_progress);

    result.technical_details = proc.stderr_output;

    if (proc.cancelled) {
        RemoveFileQuietly(temp_output);
        result.cancelled = true;
        result.error_message = L"Task cancelled.";
        return result;
    }
    if (!proc.launched) {
        RemoveFileQuietly(temp_output);
        result.error_message = proc.launch_error.empty() ? L"FFmpeg executable not found." : proc.launch_error;
        return result;
    }
    if (proc.exit_code != 0) {
        RemoveFileQuietly(temp_output);
        result.error_message = L"Conversion failed (FFmpeg exited with code " +
                               std::to_wstring(proc.exit_code) + L").";
        return result;
    }

    std::uint64_t out_bytes = 0;
    if (!CanReadFile(temp_output, &out_bytes) || out_bytes == 0) {
        RemoveFileQuietly(temp_output);
        result.error_message = L"Conversion produced an empty or missing output file.";
        return result;
    }

    // 7. Atomically move temporary output to final destination
    DWORD move_flags = MOVEFILE_COPY_ALLOWED;
    if (options.overwrite_existing) {
        move_flags |= MOVEFILE_REPLACE_EXISTING;
    }
    if (!MoveFileExW(temp_output.c_str(), final_path.c_str(), move_flags)) {
        const DWORD move_err = GetLastError();
        RemoveFileQuietly(temp_output);
        if (move_err == ERROR_ALREADY_EXISTS || move_err == ERROR_FILE_EXISTS) {
            result.error_message = L"Output file already exists.";
        } else {
            result.error_message = L"Failed to finalize output file (Win32 error " +
                                   std::to_wstring(move_err) + L").";
        }
        return result;
    }

    result.success = true;
    result.final_output_path = final_path;
    result.output_size_bytes = out_bytes;
    return result;
}

} // namespace soniclite

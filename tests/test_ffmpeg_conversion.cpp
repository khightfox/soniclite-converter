#include "core/conversion_service.h"
#include "ffmpeg/ffmpeg_runner.h"
#include "ffmpeg/ffprobe_runner.h"
#include "utilities/path_utils.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

using namespace soniclite;

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

// Generate a legally clean synthetic stereo 16-bit PCM WAV file (440 Hz sine wave)
bool GenerateSyntheticWav(const std::filesystem::path& path, double duration_sec, int sample_rate = 44100, int channels = 2) {
    const std::uint32_t num_samples = static_cast<std::uint32_t>(duration_sec * sample_rate);
    const std::uint16_t bits_per_sample = 16;
    const std::uint16_t block_align = static_cast<std::uint16_t>(channels * (bits_per_sample / 8));
    const std::uint32_t byte_rate = static_cast<std::uint32_t>(sample_rate) * block_align;
    const std::uint32_t data_size = num_samples * block_align;
    const std::uint32_t riff_size = 36 + data_size;

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) return false;

    auto write_u16 = [&](std::uint16_t v) { ofs.write(reinterpret_cast<const char*>(&v), 2); };
    auto write_u32 = [&](std::uint32_t v) { ofs.write(reinterpret_cast<const char*>(&v), 4); };

    ofs.write("RIFF", 4);
    write_u32(riff_size);
    ofs.write("WAVE", 4);
    ofs.write("fmt ", 4);
    write_u32(16);
    write_u16(1); // PCM
    write_u16(static_cast<std::uint16_t>(channels));
    write_u32(static_cast<std::uint32_t>(sample_rate));
    write_u32(byte_rate);
    write_u16(block_align);
    write_u16(bits_per_sample);
    ofs.write("data", 4);
    write_u32(data_size);

    constexpr double kTwoPi = 6.28318530717958647692;
    for (std::uint32_t i = 0; i < num_samples; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(sample_rate);
        const double s = std::sin(kTwoPi * 440.0 * t) * 0.4;
        const auto sample = static_cast<std::int16_t>(s * 32767.0);
        for (int ch = 0; ch < channels; ++ch) {
            ofs.write(reinterpret_cast<const char*>(&sample), 2);
        }
    }
    return ofs.good();
}

void TestWindowsArgumentQuoting() {
    Check(QuoteWindowsArgument(L"simple") == L"simple", "Simple arg unchanged");
    Check(QuoteWindowsArgument(L"hello world") == L"\"hello world\"", "Arg with space quoted");
    Check(QuoteWindowsArgument(L"C:\\My Folder\\") == L"\"C:\\My Folder\\\\\"", "Trailing backslash escaped");
    Check(QuoteWindowsArgument(L"say \"hi\"") == L"\"say \\\"hi\\\"\"", "Embedded quotes escaped");
}

void TestFfprobeParserUnit() {
    const std::string sample =
        "[STREAM]\n"
        "index=0\n"
        "codec_name=mp3\n"
        "codec_type=audio\n"
        "sample_rate=44100\n"
        "channels=2\n"
        "bit_rate=192000\n"
        "[/STREAM]\n"
        "[FORMAT]\n"
        "format_name=mp3\n"
        "duration=123.45\n"
        "size=2962800\n"
        "bit_rate=192000\n"
        "TAG:title=Test Track\n"
        "TAG:artist=SonicLite\n"
        "[/FORMAT]\n";

    const MediaInfo info = FfprobeRunner::ParseDefaultProbeOutput(sample);
    Check(info.valid && info.HasAudioStream(), "Parsed valid audio stream");
    Check(info.audio_streams.size() == 1, "Exact stream count 1");
    Check(info.audio_streams[0].codec_name == L"mp3", "Parsed codec_name");
    Check(info.audio_streams[0].sample_rate == 44100, "Parsed sample_rate");
    Check(info.audio_streams[0].channels == 2, "Parsed channels");
    Check(std::abs(info.duration_seconds - 123.45) < 0.01, "Parsed duration");
    Check(info.title == L"Test Track" && info.artist == L"SonicLite", "Parsed metadata tags");
}

} // namespace

int main() {
    TestWindowsArgumentQuoting();
    TestFfprobeParserUnit();

    FfmpegRunner runner;
    const auto diag = runner.RunDiagnostics();
    if (!diag.ffmpeg_found || !diag.ffprobe_found) {
        std::cout << "[INFO] Bundled FFmpeg not found for this architecture; skipping live FFmpeg execution tests.\n";
        // Still verify missing-binary failure handling
        ConversionOptions missing_opts{};
        missing_opts.input_file = L"nonexistent.wav";
        missing_opts.output_dir = std::filesystem::temp_directory_path();
        missing_opts.custom_ffmpeg_dir = std::filesystem::temp_directory_path() / L"no_such_ffmpeg_dir_xyz";
        const auto res = ConvertLocalFile(missing_opts);
        Check(!res.success && !res.error_message.empty(), "Missing FFmpeg/input fails cleanly");
        return g_failures == 0 ? 0 : 1;
    }

    std::cout << "FFmpeg detected: " << WideToUtf8(diag.version_line) << "\n";
    std::cout << "License summary: " << WideToUtf8(diag.license_summary) << "\n";

    // Verify all required encoders exist
    Check(diag.HasEncoder(L"libmp3lame"), "Encoder libmp3lame available");
    Check(diag.HasEncoder(L"pcm_s16le"), "Encoder pcm_s16le available");
    Check(diag.HasEncoder(L"pcm_s24le"), "Encoder pcm_s24le available");
    Check(diag.HasEncoder(L"pcm_f32le"), "Encoder pcm_f32le available");
    Check(diag.HasEncoder(L"libvorbis"), "Encoder libvorbis available");
    Check(diag.HasEncoder(L"aac"), "Encoder aac available");

    const auto work_dir = CreateUniqueTempFilePath(std::filesystem::temp_directory_path(), L"soniclite_test_", L"");
    std::filesystem::create_directories(work_dir);

    const auto src_wav = work_dir / L"source_tone.wav";
    Check(GenerateSyntheticWav(src_wav, 2.0, 44100, 2), "Generated synthetic 2s stereo WAV");

    // 1. FFprobe valid media
    FfprobeRunner probe;
    const auto probed_src = probe.ProbeFile(src_wav);
    Check(probed_src.valid && probed_src.HasAudioStream(), "FFprobe validates synthetic WAV");
    Check(std::abs(probed_src.duration_seconds - 2.0) < 0.15, "FFprobe measures ~2.0s duration");
    Check(probed_src.audio_streams[0].sample_rate == 44100, "FFprobe measures 44100 Hz");
    Check(probed_src.audio_streams[0].channels == 2, "FFprobe measures 2 channels");

    // 2. FFprobe corrupt media failure test
    const auto corrupt_file = work_dir / L"corrupt.mp3";
    {
        std::ofstream ofs(corrupt_file, std::ios::binary);
        ofs << "THIS IS NOT VALID AUDIO DATA 1234567890";
    }
    const auto probed_corrupt = probe.ProbeFile(corrupt_file);
    Check(!probed_corrupt.valid, "Corrupt file rejected by FFprobe");

    // 3. FFprobe video-without-audio failure test (synthetic 1s silent video)
    const auto video_no_audio = work_dir / L"silent_video.mkv";
    const auto mkvid = FfmpegRunner::RunProcessSafe(
        diag.ffmpeg_path,
        {L"-hide_banner", L"-y", L"-f", L"lavfi", L"-i", L"color=c=black:s=64x64:d=1",
         L"-c:v", L"mpeg4", L"-an", video_no_audio.wstring()},
        nullptr, 15000);
    if (mkvid.launched && mkvid.exit_code == 0) {
        const auto probed_no_audio = probe.ProbeFile(video_no_audio);
        Check(!probed_no_audio.valid && !probed_no_audio.HasAudioStream(), "Video without audio stream rejected");
        Check(probed_no_audio.error_message.find(L"No audio stream") != std::wstring::npos,
              "Video without audio reports clear error");
    }

    // 4. Live conversion tests: MP3, WAV 16/24/32f, OGG Vorbis, M4A AAC + sample rate + mono/stereo + progress
    auto run_and_verify = [&](const std::wstring& stem,
                              const ConversionProfile& profile,
                              const std::wstring& expected_codec,
                              int expected_sr,
                              int expected_ch,
                              const char* label) {
        ConversionOptions opts{};
        opts.input_file = src_wav;
        opts.output_dir = work_dir;
        opts.output_stem = stem;
        opts.profile = profile;
        opts.overwrite_existing = true;

        bool saw_progress = false;
        const auto res = ConvertLocalFile(
            opts, nullptr,
            [&](const FfmpegProgress& prog) {
                if (prog.finished || prog.percent >= 0.0) {
                    saw_progress = true;
                }
            },
            &diag);

        Check(res.success && !res.cancelled, label);
        Check(saw_progress, "Progress callback fired during conversion");
        Check(res.output_size_bytes > 0, "Output file non-empty");

        const auto out_info = probe.ProbeFile(res.final_output_path);
        Check(out_info.valid && out_info.HasAudioStream(), "Converted output readable by FFprobe");
        if (out_info.HasAudioStream()) {
            Check(out_info.audio_streams[0].codec_name == expected_codec, "Output codec matches expected");
            Check(out_info.audio_streams[0].sample_rate == expected_sr, "Output sample rate matches expected");
            Check(out_info.audio_streams[0].channels == expected_ch, "Output channel count matches expected");
        }
    };

    // MP3 192 kbps 44100 Hz Stereo
    {
        ConversionProfile p{};
        p.format = OutputFormat::Mp3;
        p.bitrate_kbps = 192;
        p.sample_rate_hz = 44100;
        p.channels = ChannelMode::Stereo;
        run_and_verify(L"out_mp3", p, L"mp3", 44100, 2, "MP3 192k 44.1kHz Stereo conversion");
    }

    // WAV 16-bit PCM 48000 Hz Stereo
    {
        ConversionProfile p{};
        p.format = OutputFormat::Wav;
        p.wav_depth = WavBitDepth::Pcm16;
        p.sample_rate_hz = 48000;
        p.channels = ChannelMode::Stereo;
        run_and_verify(L"out_wav16", p, L"pcm_s16le", 48000, 2, "WAV 16-bit 48kHz Stereo conversion");
    }

    // WAV 24-bit PCM 48000 Hz Mono
    {
        ConversionProfile p{};
        p.format = OutputFormat::Wav;
        p.wav_depth = WavBitDepth::Pcm24;
        p.sample_rate_hz = 48000;
        p.channels = ChannelMode::Mono;
        run_and_verify(L"out_wav24", p, L"pcm_s24le", 48000, 1, "WAV 24-bit 48kHz Mono conversion");
    }

    // WAV 32-bit Float 96000 Hz Stereo
    {
        ConversionProfile p{};
        p.format = OutputFormat::Wav;
        p.wav_depth = WavBitDepth::Float32;
        p.sample_rate_hz = 96000;
        p.channels = ChannelMode::Stereo;
        run_and_verify(L"out_wav32f", p, L"pcm_f32le", 96000, 2, "WAV 32-bit float 96kHz Stereo conversion");
    }

    // OGG Vorbis Quality 6 44100 Hz Mono
    {
        ConversionProfile p{};
        p.format = OutputFormat::Ogg;
        p.vorbis_quality = 6;
        p.sample_rate_hz = 44100;
        p.channels = ChannelMode::Mono;
        run_and_verify(L"out_ogg", p, L"vorbis", 44100, 1, "OGG Vorbis Q6 44.1kHz Mono conversion");
    }

    // M4A AAC 128 kbps 48000 Hz Stereo
    {
        ConversionProfile p{};
        p.format = OutputFormat::M4a;
        p.bitrate_kbps = 128;
        p.sample_rate_hz = 48000;
        p.channels = ChannelMode::Stereo;
        run_and_verify(L"out_m4a", p, L"aac", 48000, 2, "M4A AAC 128k 48kHz Stereo conversion");
    }

    // 4b. Additional sample rates (22050 Hz, 32000 Hz) and Vorbis extremes (-1 and 10)
    {
        ConversionProfile p{};
        p.format = OutputFormat::Mp3;
        p.bitrate_kbps = 64;
        p.sample_rate_hz = 22050;
        p.channels = ChannelMode::Mono;
        run_and_verify(L"out_mp3_22k", p, L"mp3", 22050, 1, "MP3 64k 22050 Hz Mono conversion");
    }
    {
        ConversionProfile p{};
        p.format = OutputFormat::Ogg;
        p.vorbis_quality = -1;
        p.sample_rate_hz = 32000;
        p.channels = ChannelMode::Stereo;
        run_and_verify(L"out_ogg_qmin", p, L"vorbis", 32000, 2, "OGG Vorbis Q-1 32000 Hz Stereo conversion");
    }
    {
        ConversionProfile p{};
        p.format = OutputFormat::Ogg;
        p.vorbis_quality = 10;
        p.sample_rate_hz = 48000;
        p.channels = ChannelMode::Stereo;
        run_and_verify(L"out_ogg_qmax", p, L"vorbis", 48000, 2, "OGG Vorbis Q10 48000 Hz Stereo conversion");
    }

    // 4c. Metadata preservation check (MP3 with tags -> M4A & MP3)
    {
        const auto tagged_src = work_dir / L"tagged_input.mp3";
        const auto mktag = FfmpegRunner::RunProcessSafe(
            diag.ffmpeg_path,
            {L"-hide_banner", L"-y", L"-i", src_wav.wstring(),
             L"-c:a", L"libmp3lame", L"-b:a", L"128k",
             L"-metadata", L"title=SonicLite Anthem",
             L"-metadata", L"artist=SonicLite QA",
             L"-metadata", L"album=Verification Suite",
             tagged_src.wstring()},
            nullptr, 15000);
        Check(mktag.launched && mktag.exit_code == 0, "Created tagged MP3 input for metadata test");

        ConversionOptions opts{};
        opts.input_file = tagged_src;
        opts.output_dir = work_dir;
        opts.output_stem = L"out_meta_m4a";
        opts.profile.format = OutputFormat::M4a;
        opts.profile.bitrate_kbps = 192;
        opts.profile.sample_rate_hz = 44100;
        opts.profile.preserve_metadata = true;
        opts.overwrite_existing = true;
        const auto res = ConvertLocalFile(opts, nullptr, nullptr, &diag);
        Check(res.success, "Metadata-preserving M4A conversion succeeded");
        const auto m_info = probe.ProbeFile(res.final_output_path);
        Check(m_info.title == L"SonicLite Anthem", "Metadata title preserved in M4A output");
        Check(m_info.artist == L"SonicLite QA", "Metadata artist preserved in M4A output");
        Check(m_info.album == L"Verification Suite", "Metadata album preserved in M4A output");
    }

    // 5. Failure test: Existing output filename blocked when overwrite_existing = false
    {
        ConversionOptions opts{};
        opts.input_file = src_wav;
        opts.output_dir = work_dir;
        opts.output_stem = L"out_mp3";
        opts.profile.format = OutputFormat::Mp3;
        opts.overwrite_existing = false;
        opts.auto_rename_if_exists = false;
        const auto res = ConvertLocalFile(opts, nullptr, nullptr, &diag);
        Check(!res.success && res.error_message.find(L"already exists") != std::wstring::npos,
              "Overwrite protection prevents silent overwrite");
    }

    // 6. Failure test: Insufficient disk space check
    {
        ConversionOptions opts{};
        opts.input_file = src_wav;
        opts.output_dir = work_dir;
        opts.output_stem = L"out_disk_fail";
        opts.profile.format = OutputFormat::Mp3;
        opts.min_required_disk_override = (1ULL << 60); // 1 Exabyte
        const auto res = ConvertLocalFile(opts, nullptr, nullptr, &diag);
        Check(!res.success && res.error_message.find(L"Insufficient disk space") != std::wstring::npos,
              "Insufficient disk space triggers clear error");
    }

    // 7. Failure test: Missing FFmpeg directory
    {
        ConversionOptions opts{};
        opts.input_file = src_wav;
        opts.output_dir = work_dir;
        opts.output_stem = L"out_missing_ff";
        opts.custom_ffmpeg_dir = work_dir / L"no_ffmpeg_here";
        FfmpegDiagnostics empty_diag{};
        const auto res = ConvertLocalFile(opts, nullptr, nullptr, &empty_diag);
        Check(!res.success && res.error_message.find(L"FFmpeg executable not found") != std::wstring::npos,
              "Missing FFmpeg binary triggers clear error");
    }

    // 8. Failure test: Missing required encoder
    {
        ConversionOptions opts{};
        opts.input_file = src_wav;
        opts.output_dir = work_dir;
        opts.output_stem = L"out_missing_enc";
        opts.profile.format = OutputFormat::Mp3;
        FfmpegDiagnostics fake_no_mp3 = diag;
        fake_no_mp3.available_encoders.erase(L"libmp3lame");
        const auto res = ConvertLocalFile(opts, nullptr, nullptr, &fake_no_mp3);
        Check(!res.success && res.error_message.find(L"Required encoder unavailable") != std::wstring::npos,
              "Missing encoder triggers clear error");
    }

    // 9. Failure test: Cancellation during conversion + temp cleanup
    {
        const auto long_wav = work_dir / L"long_tone.wav";
        Check(GenerateSyntheticWav(long_wav, 30.0, 48000, 2), "Generated 30s WAV for cancellation test");

        std::atomic<bool> cancel_flag{false};
        ConversionOptions opts{};
        opts.input_file = long_wav;
        opts.output_dir = work_dir;
        opts.output_stem = L"cancelled_out";
        opts.profile.format = OutputFormat::Ogg;
        opts.profile.vorbis_quality = 10;
        opts.profile.sample_rate_hz = 48000;
        opts.overwrite_existing = true;

        std::thread canceller([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
            cancel_flag.store(true, std::memory_order_relaxed);
        });
        const auto res = ConvertLocalFile(opts, &cancel_flag, nullptr, &diag);
        canceller.join();

        // Depending on CPU speed, 30s OGG Q10 may either be cancelled mid-flight or finish very fast;
        // verify clean state either way, and specifically check pre-cancelled flag deterministically:
        if (res.cancelled) {
            Check(!std::filesystem::exists(work_dir / L"cancelled_out.ogg"), "Cancelled conversion did not create final file");
        }

        // Verify zero stray .part temp files remain in work_dir
        bool stray_part = false;
        for (const auto& entry : std::filesystem::directory_iterator(work_dir)) {
            if (entry.path().extension() == L".part") {
                stray_part = true;
            }
        }
        Check(!stray_part, "No incomplete .part temporary files left behind");

        // Deterministic pre-cancel test
        std::atomic<bool> already_cancelled{true};
        const auto res2 = ConvertLocalFile(opts, &already_cancelled, nullptr, &diag);
        Check(res2.cancelled && !res2.success, "Pre-cancelled conversion aborts cleanly");
    }

    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);

    if (g_failures == 0) {
        std::cout << "All FFmpeg integration, conversion, and failure tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " test(s) failed.\n";
    return 1;
}

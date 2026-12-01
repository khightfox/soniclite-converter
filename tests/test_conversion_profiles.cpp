#include "app/app_config.h"
#include "core/conversion_service.h"
#include "utilities/path_utils.h"

#include <iostream>
#include <string>

using namespace soniclite;

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

void TestArchitectureDetection() {
    const auto& info = GetBuildInfo();
    Check(info.pointer_bits == sizeof(void*) * 8, "Pointer bits match sizeof(void*)*8");
    Check(!info.architecture.empty(), "Architecture name non-empty");
    Check(!info.version.empty(), "Version non-empty");
}

void TestPresetsAndValidation() {
    ConversionProfile p{};
    p.format = OutputFormat::Mp3;
    ApplyQualityPreset(p, QualityPreset::High);
    Check(p.bitrate_kbps == 192, "MP3 High preset sets 192 kbps");
    Check(ValidateConversionProfile(p).valid, "MP3 High preset is valid");

    // MP3 must reject 96000 Hz sample rate (unsupported by libmp3lame)
    p.sample_rate_hz = 96000;
    Check(!ValidateConversionProfile(p).valid, "MP3 rejects 96000 Hz sample rate");
    p.sample_rate_hz = 48000;
    Check(ValidateConversionProfile(p).valid, "MP3 accepts 48000 Hz sample rate");

    // WAV PCM depths and 96000 Hz
    p.format = OutputFormat::Wav;
    ApplyQualityPreset(p, QualityPreset::BestAvailable);
    p.sample_rate_hz = 96000;
    Check(p.wav_depth == WavBitDepth::Float32, "WAV BestAvailable sets Float32");
    Check(GetRequiredEncoderName(p) == L"pcm_f32le", "WAV Float32 uses pcm_f32le");
    Check(ValidateConversionProfile(p).valid, "WAV supports 96000 Hz");

    // WAV arguments must NOT contain -b:a bitrate flags
    const auto wav_args = BuildFfmpegConversionArgs(L"in.wav", L"out.wav", p);
    bool has_bitrate_flag = false;
    for (const auto& a : wav_args) {
        if (a == L"-b:a") has_bitrate_flag = true;
    }
    Check(!has_bitrate_flag, "WAV FFmpeg args omit -b:a bitrate option");

    // OGG Vorbis quality range (-1..10)
    p.format = OutputFormat::Ogg;
    p.vorbis_quality = -1;
    Check(ValidateConversionProfile(p).valid, "OGG accepts quality -1");
    p.vorbis_quality = 10;
    Check(ValidateConversionProfile(p).valid, "OGG accepts quality 10");
    p.vorbis_quality = 11;
    Check(!ValidateConversionProfile(p).valid, "OGG rejects quality 11");
    p.vorbis_quality = -2;
    Check(!ValidateConversionProfile(p).valid, "OGG rejects quality -2");

    // M4A AAC
    p.format = OutputFormat::M4a;
    ApplyQualityPreset(p, QualityPreset::VeryHigh);
    p.sample_rate_hz = 48000;
    Check(p.bitrate_kbps == 256, "M4A VeryHigh sets 256 kbps");
    Check(GetRequiredEncoderName(p) == L"aac", "M4A uses aac encoder");
    Check(ValidateConversionProfile(p).valid, "M4A VeryHigh profile valid");
}

void TestFilenameSanitization() {
    Check(SanitizeFileName(L"My:Song*Name?.mp3") == L"My_Song_Name_.mp3", "Forbidden chars replaced");
    Check(SanitizeFileName(L"CON") == L"_CON", "Reserved device name CON prefixed");
    Check(SanitizeFileName(L"nul.txt") == L"_nul.txt", "Reserved device name nul.txt prefixed");
    Check(SanitizeFileName(L"   ...   ", L"fallback") == L"fallback", "Empty/dots falls back safely");
    Check(SanitizeFileName(L"Track 01...") == L"Track 01", "Trailing dots removed");
}

} // namespace

int main() {
    TestArchitectureDetection();
    TestPresetsAndValidation();
    TestFilenameSanitization();

    if (g_failures == 0) {
        std::cout << "All conversion profile & sanitization tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " test(s) failed.\n";
    return 1;
}

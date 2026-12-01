#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace soniclite {

enum class SourceKind {
    Invalid = 0,
    LocalFile = 1,
    AuthorizedDirectUrl = 2,
    YouTubeUrl = 3,
    BlockedUrl = 4
};

struct SourceValidationResult {
    bool ok = false;
    SourceKind kind = SourceKind::Invalid;
    std::wstring normalized_source;
    std::wstring suggested_stem;
    std::uint64_t file_size_bytes = 0;
    std::wstring message;
};

// Classify and validate a user-supplied input string (local file path or URL).
// Note: Deep network/DNS SSRF checks happen in UrlPolicy / WinHttpClient before any download,
// and deep audio-stream checks happen via FFprobeRunner.
SourceValidationResult ValidateUserSourceInput(std::wstring_view raw_input);

// Check whether target output directory has enough disk space (minimum_bytes)
bool HasSufficientDiskSpace(const std::filesystem::path& output_dir,
                            std::uint64_t required_bytes,
                            std::uint64_t* out_available_bytes = nullptr);

std::wstring_view SourceKindToDisplayName(SourceKind kind) noexcept;

} // namespace soniclite

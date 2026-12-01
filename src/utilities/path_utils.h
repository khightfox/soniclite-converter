#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace soniclite {

// UTF-8 <-> UTF-16 conversions using Win32 MultiByteToWideChar / WideCharToMultiByte
std::wstring Utf8ToWide(std::string_view utf8);
std::string WideToUtf8(std::wstring_view wide);

// Trim leading/trailing whitespace
std::wstring TrimWhitespace(std::wstring_view input);

// Sanitize a filename stem (not a full path) for Windows filesystems:
// removes forbidden chars, control chars, trailing dots/spaces, and reserved device names.
std::wstring SanitizeFileName(std::wstring_view raw_name, std::wstring_view fallback = L"output");

// Validate whether a path string is safe and normalized (no embedded NUL, valid syntax)
bool IsSafeLocalPath(const std::filesystem::path& path);

// Check available free disk space in bytes on the volume containing directory
std::optional<std::uint64_t> GetAvailableDiskSpaceBytes(const std::filesystem::path& directory);

// Check if a file exists and can be opened for reading
bool CanReadFile(const std::filesystem::path& file_path, std::uint64_t* out_size_bytes = nullptr);

// Check if a directory exists or can be created and written to
bool CanWriteToDirectory(const std::filesystem::path& directory);

// Build final output path: output_dir / (SanitizeFileName(stem) + extension)
std::filesystem::path BuildOutputFilePath(const std::filesystem::path& output_dir,
                                          std::wstring_view base_stem,
                                          std::wstring_view extension_with_dot);

// Generate a non-colliding path (e.g. "song (1).mp3") when avoiding overwrite
std::filesystem::path MakeUniqueOutputPath(const std::filesystem::path& desired_path);

// Generate an unpredictable temporary file path inside temp_dir with given suffix
std::filesystem::path CreateUniqueTempFilePath(const std::filesystem::path& temp_dir,
                                               std::wstring_view prefix,
                                               std::wstring_view extension_with_dot);

// Human-readable formatters
std::wstring FormatByteSize(std::uint64_t bytes);
std::wstring FormatDurationSeconds(double seconds);

} // namespace soniclite

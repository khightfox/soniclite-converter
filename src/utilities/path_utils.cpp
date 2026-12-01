#include "utilities/path_utils.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <iomanip>
#include <random>
#include <sstream>
#include <system_error>

namespace soniclite {

namespace {

bool IsReservedWindowsDeviceName(std::wstring_view upper_stem) {
    static constexpr std::array<std::wstring_view, 22> kReserved = {
        L"CON",  L"PRN",  L"AUX",  L"NUL",  L"COM1", L"COM2", L"COM3", L"COM4",
        L"COM5", L"COM6", L"COM7", L"COM8", L"COM9", L"LPT1", L"LPT2", L"LPT3",
        L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"
    };
    // Reserved names also match if followed by a dot (e.g. "CON.txt")
    const auto dot_pos = upper_stem.find(L'.');
    const auto base = dot_pos == std::wstring_view::npos ? upper_stem : upper_stem.substr(0, dot_pos);
    return std::find(kReserved.begin(), kReserved.end(), base) != kReserved.end();
}

std::wstring ToUpperAscii(std::wstring_view text) {
    std::wstring out;
    out.reserve(text.size());
    for (wchar_t ch : text) {
        if (ch >= L'a' && ch <= L'z') {
            out.push_back(static_cast<wchar_t>(ch - L'a' + L'A'));
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

} // namespace

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring result(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), result.data(), needed);
    return result;
}

std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string result(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), result.data(), needed, nullptr, nullptr);
    return result;
}

std::wstring TrimWhitespace(std::wstring_view input) {
    size_t start = 0;
    while (start < input.size() && std::iswspace(input[start])) {
        ++start;
    }
    size_t end = input.size();
    while (end > start && std::iswspace(input[end - 1])) {
        --end;
    }
    return std::wstring(input.substr(start, end - start));
}

std::wstring SanitizeFileName(std::wstring_view raw_name, std::wstring_view fallback) {
    std::wstring cleaned;
    cleaned.reserve(std::min<size_t>(raw_name.size(), 180));

    for (wchar_t ch : raw_name) {
        if (ch < 0x20 || ch == 0x7F) {
            continue;
        }
        switch (ch) {
            case L'<':
            case L'>':
            case L':':
            case L'"':
            case L'/':
            case L'\\':
            case L'|':
            case L'?':
            case L'*':
                cleaned.push_back(L'_');
                break;
            default:
                cleaned.push_back(ch);
                break;
        }
    }

    // Collapse runs of underscores/spaces at boundaries and strip trailing dots/spaces
    cleaned = TrimWhitespace(cleaned);
    while (!cleaned.empty() && (cleaned.back() == L'.' || cleaned.back() == L' ')) {
        cleaned.pop_back();
    }
    while (!cleaned.empty() && (cleaned.front() == L'.' || cleaned.front() == L' ')) {
        cleaned.erase(cleaned.begin());
    }

    // Limit length safely below MAX_PATH filename limits
    constexpr size_t kMaxStemLen = 140;
    if (cleaned.size() > kMaxStemLen) {
        cleaned.resize(kMaxStemLen);
        while (!cleaned.empty() && (cleaned.back() == L'.' || cleaned.back() == L' ')) {
            cleaned.pop_back();
        }
    }

    if (cleaned.empty()) {
        cleaned = std::wstring(fallback);
    }

    if (IsReservedWindowsDeviceName(ToUpperAscii(cleaned))) {
        cleaned = L"_" + cleaned;
    }

    return cleaned;
}

bool IsSafeLocalPath(const std::filesystem::path& path) {
    const auto str = path.wstring();
    if (str.empty()) {
        return false;
    }
    if (str.find(L'\0') != std::wstring::npos) {
        return false;
    }
    return true;
}

std::optional<std::uint64_t> GetAvailableDiskSpaceBytes(const std::filesystem::path& directory) {
    std::filesystem::path target = directory;
    std::error_code ec;
    while (!target.empty() && !std::filesystem::exists(target, ec)) {
        auto parent = target.parent_path();
        if (parent == target) {
            break;
        }
        target = std::move(parent);
    }
    if (target.empty()) {
        return std::nullopt;
    }

    ULARGE_INTEGER free_bytes_available{};
    if (!GetDiskFreeSpaceExW(target.c_str(), &free_bytes_available, nullptr, nullptr)) {
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(free_bytes_available.QuadPart);
}

bool CanReadFile(const std::filesystem::path& file_path, std::uint64_t* out_size_bytes) {
    if (!IsSafeLocalPath(file_path)) {
        return false;
    }
    HANDLE handle = CreateFileW(file_path.c_str(),
                                GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr,
                                OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL,
                                nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }

    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(handle, &info) != FALSE;
    const bool is_dir = ok && ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
    LARGE_INTEGER size{};
    const bool got_size = ok && !is_dir && GetFileSizeEx(handle, &size) != FALSE;
    CloseHandle(handle);

    if (!got_size) {
        return false;
    }
    if (out_size_bytes != nullptr) {
        *out_size_bytes = static_cast<std::uint64_t>(size.QuadPart);
    }
    return true;
}

bool CanWriteToDirectory(const std::filesystem::path& directory) {
    if (!IsSafeLocalPath(directory)) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(directory, ec)) {
        if (!std::filesystem::create_directories(directory, ec) || ec) {
            return false;
        }
    }
    if (!std::filesystem::is_directory(directory, ec)) {
        return false;
    }

    // Verify write permission by creating and immediately deleting a random probe file
    const auto probe = CreateUniqueTempFilePath(directory, L".soniclite_probe_", L".tmp");
    HANDLE handle = CreateFileW(probe.c_str(),
                                GENERIC_WRITE,
                                0,
                                nullptr,
                                CREATE_NEW,
                                FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                                nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    CloseHandle(handle);
    return true;
}

std::filesystem::path BuildOutputFilePath(const std::filesystem::path& output_dir,
                                          std::wstring_view base_stem,
                                          std::wstring_view extension_with_dot) {
    const std::wstring safe_stem = SanitizeFileName(base_stem, L"converted_audio");
    std::wstring ext(extension_with_dot);
    if (!ext.empty() && ext.front() != L'.') {
        ext.insert(ext.begin(), L'.');
    }
    return output_dir / (safe_stem + ext);
}

std::filesystem::path MakeUniqueOutputPath(const std::filesystem::path& desired_path) {
    std::error_code ec;
    if (!std::filesystem::exists(desired_path, ec)) {
        return desired_path;
    }
    const auto parent = desired_path.parent_path();
    const auto stem = desired_path.stem().wstring();
    const auto ext = desired_path.extension().wstring();

    for (int counter = 1; counter <= 9999; ++counter) {
        auto candidate = parent / (stem + L" (" + std::to_wstring(counter) + L")" + ext);
        if (!std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
    return CreateUniqueTempFilePath(parent, stem + L"_", ext);
}

std::filesystem::path CreateUniqueTempFilePath(const std::filesystem::path& temp_dir,
                                               std::wstring_view prefix,
                                               std::wstring_view extension_with_dot) {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<std::uint64_t> dist;

    std::error_code ec;
    for (int attempt = 0; attempt < 32; ++attempt) {
        std::wostringstream oss;
        oss << prefix << std::hex << std::setw(16) << std::setfill(L'0') << dist(gen)
            << extension_with_dot;
        auto candidate = temp_dir / oss.str();
        if (!std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
    return temp_dir / (std::wstring(prefix) + L"fallback" + std::wstring(extension_with_dot));
}

std::wstring FormatByteSize(std::uint64_t bytes) {
    static constexpr std::array<const wchar_t*, 5> kUnits = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double value = static_cast<double>(bytes);
    size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < kUnits.size()) {
        value /= 1024.0;
        ++unit;
    }
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(unit == 0 ? 0 : 1) << value << L" " << kUnits[unit];
    return oss.str();
}

std::wstring FormatDurationSeconds(double seconds) {
    if (seconds < 0.0) {
        seconds = 0.0;
    }
    const auto total_sec = static_cast<std::uint64_t>(seconds + 0.5);
    const auto hrs = total_sec / 3600;
    const auto mins = (total_sec % 3600) / 60;
    const auto secs = total_sec % 60;

    std::wostringstream oss;
    if (hrs > 0) {
        oss << std::setw(2) << std::setfill(L'0') << hrs << L":";
    }
    oss << std::setw(2) << std::setfill(L'0') << mins << L":"
        << std::setw(2) << std::setfill(L'0') << secs;
    return oss.str();
}

} // namespace soniclite

#include "core/source_validator.h"

#include "utilities/path_utils.h"

#include <algorithm>
#include <cwctype>

namespace soniclite {

namespace {

std::wstring ToLowerWide(std::wstring_view input) {
    std::wstring out;
    out.reserve(input.size());
    for (wchar_t ch : input) {
        out.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    return out;
}

bool LooksLikeUrlScheme(std::wstring_view text) {
    const auto pos = text.find(L"://");
    if (pos == std::wstring_view::npos || pos == 0) {
        return false;
    }
    // Exclude Windows drive letter like C:\...
    if (pos == 1) {
        return false;
    }
    for (size_t i = 0; i < pos; ++i) {
        const wchar_t c = text[i];
        if (!std::iswalnum(c) && c != L'+' && c != L'-' && c != L'.') {
            return false;
        }
    }
    return true;
}

std::wstring ExtractHostFromHttpUrl(std::wstring_view url) {
    const auto scheme_end = url.find(L"://");
    if (scheme_end == std::wstring_view::npos) {
        return {};
    }
    std::wstring_view rest = url.substr(scheme_end + 3);
    const auto slash = rest.find_first_of(L"/?#");
    std::wstring_view authority = slash == std::wstring_view::npos ? rest : rest.substr(0, slash);

    // Strip userinfo if present
    const auto at = authority.rfind(L'@');
    if (at != std::wstring_view::npos) {
        authority = authority.substr(at + 1);
    }

    // Handle bracketed IPv6 host
    if (!authority.empty() && authority.front() == L'[') {
        const auto close = authority.find(L']');
        if (close != std::wstring_view::npos) {
            return ToLowerWide(authority.substr(1, close - 1));
        }
        return {};
    }

    const auto colon = authority.rfind(L':');
    if (colon != std::wstring_view::npos) {
        authority = authority.substr(0, colon);
    }
    return ToLowerWide(authority);
}

bool IsYouTubeHost(std::wstring_view lower_host) {
    return lower_host == L"youtube.com" ||
           lower_host == L"www.youtube.com" ||
           lower_host == L"m.youtube.com" ||
           lower_host == L"music.youtube.com" ||
           lower_host == L"youtu.be" ||
           lower_host == L"www.youtu.be" ||
           lower_host.ends_with(L".youtube.com");
}

std::wstring ExtractStemFromUrlPath(std::wstring_view url) {
    const auto scheme_end = url.find(L"://");
    if (scheme_end == std::wstring_view::npos) {
        return L"downloaded_media";
    }
    std::wstring_view rest = url.substr(scheme_end + 3);
    const auto qpos = rest.find_first_of(L"?#");
    if (qpos != std::wstring_view::npos) {
        rest = rest.substr(0, qpos);
    }
    const auto slash = rest.rfind(L'/');
    if (slash == std::wstring_view::npos || slash + 1 >= rest.size()) {
        return L"downloaded_media";
    }
    std::filesystem::path leaf(rest.substr(slash + 1));
    return SanitizeFileName(leaf.stem().wstring(), L"downloaded_media");
}

} // namespace

std::wstring_view SourceKindToDisplayName(SourceKind kind) noexcept {
    switch (kind) {
        case SourceKind::LocalFile:           return L"Local File";
        case SourceKind::AuthorizedDirectUrl: return L"Direct URL";
        case SourceKind::YouTubeUrl:          return L"YouTube (Restricted)";
        case SourceKind::BlockedUrl:          return L"Blocked URL";
        case SourceKind::Invalid:             return L"Invalid";
    }
    return L"Invalid";
}

SourceValidationResult ValidateUserSourceInput(std::wstring_view raw_input) {
    SourceValidationResult res{};
    std::wstring trimmed = TrimWhitespace(raw_input);

    // Remove surrounding double quotes (common when copying Windows paths)
    if (trimmed.size() >= 2 && trimmed.front() == L'"' && trimmed.back() == L'"') {
        trimmed = trimmed.substr(1, trimmed.size() - 2);
        trimmed = TrimWhitespace(trimmed);
    }

    if (trimmed.empty()) {
        res.message = L"Please select a local media file or enter an authorized direct media URL.";
        return res;
    }

    // Check URL vs local file path
    if (LooksLikeUrlScheme(trimmed)) {
        const auto scheme_end = trimmed.find(L"://");
        const std::wstring scheme = ToLowerWide(trimmed.substr(0, scheme_end));

        if (scheme == L"file") {
            res.kind = SourceKind::BlockedUrl;
            res.message = L"file:// URLs are not accepted. Use Browse File to select a local media file.";
            return res;
        }
        if (scheme != L"http" && scheme != L"https") {
            res.kind = SourceKind::BlockedUrl;
            res.message = L"Unsupported URL scheme. Only http:// and https:// direct media URLs are supported.";
            return res;
        }

        const std::wstring host = ExtractHostFromHttpUrl(trimmed);
        if (host.empty()) {
            res.kind = SourceKind::Invalid;
            res.message = L"Invalid URL: missing hostname.";
            return res;
        }

        if (IsYouTubeHost(host)) {
            res.ok = false;
            res.kind = SourceKind::YouTubeUrl;
            res.normalized_source = trimmed;
            res.message =
                L"YouTube URL recognized, but direct downloading/stream extraction from YouTube is not supported by SonicLite Converter. "
                L"Please use Browse File to convert a locally available media file that you own or are authorized to process.";
            return res;
        }

        res.ok = true;
        res.kind = SourceKind::AuthorizedDirectUrl;
        res.normalized_source = trimmed;
        res.suggested_stem = ExtractStemFromUrlPath(trimmed);
        res.message = L"Direct URL syntax valid (destination security policy and media content will be checked before download).";
        return res;
    }

    // Treat as local file path
    std::filesystem::path file_path(trimmed);
    if (!IsSafeLocalPath(file_path)) {
        res.message = L"Invalid local file path.";
        return res;
    }

    std::error_code ec;
    if (!std::filesystem::exists(file_path, ec)) {
        res.message = L"Input file does not exist.";
        return res;
    }
    if (std::filesystem::is_directory(file_path, ec)) {
        res.message = L"The selected path is a folder, not a media file.";
        return res;
    }

    std::uint64_t size_bytes = 0;
    if (!CanReadFile(file_path, &size_bytes)) {
        res.message = L"Input file cannot be opened for reading. Check file permissions.";
        return res;
    }
    if (size_bytes == 0) {
        res.message = L"Input file is empty (0 bytes).";
        return res;
    }

    res.ok = true;
    res.kind = SourceKind::LocalFile;
    res.normalized_source = file_path.lexically_normal().wstring();
    res.suggested_stem = SanitizeFileName(file_path.stem().wstring(), L"converted_audio");
    res.file_size_bytes = size_bytes;
    res.message = L"Local file ready (" + FormatByteSize(size_bytes) + L").";
    return res;
}

bool HasSufficientDiskSpace(const std::filesystem::path& output_dir,
                            std::uint64_t required_bytes,
                            std::uint64_t* out_available_bytes) {
    const auto avail = GetAvailableDiskSpaceBytes(output_dir);
    if (!avail.has_value()) {
        return false;
    }
    if (out_available_bytes != nullptr) {
        *out_available_bytes = *avail;
    }
    return *avail >= required_bytes;
}

} // namespace soniclite

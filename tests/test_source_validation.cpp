#include "core/source_validator.h"
#include "network/url_policy.h"
#include "network/winhttp_client.h"
#include "utilities/path_utils.h"

#include <filesystem>
#include <fstream>
#include <iostream>

using namespace soniclite;

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

void TestUrlClassification() {
    auto r0 = ValidateUserSourceInput(L"   ");
    Check(!r0.ok && r0.kind == SourceKind::Invalid, "Blank input rejected");

    auto r1 = ValidateUserSourceInput(L"file:///C:/Windows/System32/calc.exe");
    Check(!r1.ok && r1.kind == SourceKind::BlockedUrl, "file:// URL rejected");

    auto r2 = ValidateUserSourceInput(L"ftp://example.com/audio.mp3");
    Check(!r2.ok && r2.kind == SourceKind::BlockedUrl, "ftp:// URL rejected");

    auto r3 = ValidateUserSourceInput(L"https://www.youtube.com/watch?v=dQw4w9WgXcQ");
    Check(!r3.ok && r3.kind == SourceKind::YouTubeUrl, "youtube.com recognized and disallowed for extraction");

    auto r4 = ValidateUserSourceInput(L"https://youtu.be/dQw4w9WgXcQ");
    Check(!r4.ok && r4.kind == SourceKind::YouTubeUrl, "youtu.be recognized and disallowed for extraction");

    auto r5 = ValidateUserSourceInput(L"https://example.org/media/sample_tone.wav");
    Check(r5.ok && r5.kind == SourceKind::AuthorizedDirectUrl, "Direct HTTPS URL passes syntax validation");
    Check(r5.suggested_stem == L"sample_tone", "URL stem extracted cleanly");
}

void TestSsrfAndUrlPolicy() {
    // Blocked hostnames
    Check(UrlPolicy::EvaluateUrl(L"http://localhost/audio.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "localhost blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://sub.localhost/audio.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "*.localhost blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://metadata.google.internal/computeMetadata/v1/", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "GCP metadata hostname blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://printer.local/sound.wav", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "*.local blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://intranet/sound.wav", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "Single-label internal hostname blocked");

    // Blocked IPv4 ranges
    Check(UrlPolicy::EvaluateUrl(L"http://127.0.0.1/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "127.0.0.1 loopback blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://10.0.0.5/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "10.0.0.0/8 private IPv4 blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://172.16.12.1/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "172.16.0.0/12 private IPv4 blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://192.168.1.1/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "192.168.0.0/16 private IPv4 blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://169.254.169.254/latest/meta-data/", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "169.254.169.254 cloud metadata IPv4 blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://0.0.0.0/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "0.0.0.0 unspecified IPv4 blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://100.64.0.1/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "100.64.0.0/10 CGNAT blocked");

    // Blocked IPv6 ranges
    Check(UrlPolicy::EvaluateUrl(L"http://[::1]/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "::1 IPv6 loopback blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://[fe80::1]/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "fe80::/10 IPv6 link-local blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://[fd00:ec2::254]/latest/", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "fd00::/7 IPv6 private/metadata blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://[::ffff:127.0.0.1]/a.mp3", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "IPv4-mapped IPv6 loopback blocked");
    Check(UrlPolicy::EvaluateUrl(L"http://[::ffff:169.254.169.254]/meta", false).status == UrlPolicyStatus::BlockedHostOrIp,
          "IPv4-mapped IPv6 cloud metadata blocked");

    // Embedded credentials rejected
    Check(!UrlPolicy::EvaluateUrl(L"https://user:secret@example.org/a.mp3", false).Allowed(),
          "Embedded credentials in URL rejected");

    // YouTube restricted
    Check(UrlPolicy::EvaluateUrl(L"https://www.youtube.com/watch?v=abc123", false).status == UrlPolicyStatus::YouTubeRestricted,
          "YouTube URL flagged as restricted");
    Check(UrlPolicy::EvaluateUrl(L"https://music.youtube.com/watch?v=abc123", false).status == UrlPolicyStatus::YouTubeRestricted,
          "YouTube Music URL flagged as restricted");

    // Public IPv4 literal allowed
    Check(UrlPolicy::EvaluateUrl(L"https://93.184.216.34/audio/test.mp3", false).Allowed(),
          "Public routable IPv4 allowed");

    // Redirect resolution & revalidation against SSRF
    const auto base = UrlPolicy::ParseUrl(L"https://cdn.example.org/files/track.mp3");
    Check(base.valid, "Base URL parsed cleanly");
    Check(UrlPolicy::ResolveRedirectUrl(base, L"/other/song.wav") == L"https://cdn.example.org/other/song.wav",
          "Root-relative redirect resolved");
    Check(UrlPolicy::ResolveRedirectUrl(base, L"next.ogg") == L"https://cdn.example.org/files/next.ogg",
          "Path-relative redirect resolved");
    const auto evil_redir = UrlPolicy::ResolveRedirectUrl(base, L"http://169.254.169.254/latest/meta-data/");
    Check(UrlPolicy::EvaluateUrl(evil_redir, false).status == UrlPolicyStatus::BlockedHostOrIp,
          "Redirect to cloud metadata IP blocked on revalidation");

    // Content-Type policy checks
    Check(WinHttpClient::IsAllowedMediaContentType(L"audio/mpeg"), "audio/mpeg allowed");
    Check(WinHttpClient::IsAllowedMediaContentType(L"audio/wav; charset=binary"), "audio/wav with params allowed");
    Check(WinHttpClient::IsAllowedMediaContentType(L"video/mp4"), "video/mp4 allowed");
    Check(WinHttpClient::IsAllowedMediaContentType(L"application/ogg"), "application/ogg allowed");
    Check(!WinHttpClient::IsAllowedMediaContentType(L"text/html; charset=utf-8"), "text/html rejected");
    Check(!WinHttpClient::IsAllowedMediaContentType(L"application/x-msdownload"), "executable mime rejected");

    // WinHttpClient rejects blocked destination & YouTube before making network transfer
    WinHttpClient client;
    const auto dl_ssrf = client.DownloadAuthorizedMedia(L"http://127.0.0.1:8080/internal.mp3",
                                                        std::filesystem::temp_directory_path());
    Check(!dl_ssrf.success && dl_ssrf.error_message.find(L"Blocked") != std::wstring::npos,
          "WinHttpClient enforces SSRF block on loopback");

    const auto dl_yt = client.DownloadAuthorizedMedia(L"https://www.youtube.com/watch?v=abc",
                                                      std::filesystem::temp_directory_path());
    Check(!dl_yt.success && dl_yt.error_message.find(L"YouTube") != std::wstring::npos,
          "WinHttpClient refuses YouTube extraction clearly");
}

void TestLocalFileValidation() {
    const auto temp_dir = std::filesystem::temp_directory_path();
    const auto non_existent = temp_dir / L"soniclite_does_not_exist_987654.wav";
    auto r_missing = ValidateUserSourceInput(non_existent.wstring());
    Check(!r_missing.ok, "Missing local file rejected");

    const auto empty_file = CreateUniqueTempFilePath(temp_dir, L"soniclite_empty_", L".wav");
    {
        std::ofstream ofs(empty_file, std::ios::binary);
    }
    auto r_empty = ValidateUserSourceInput(empty_file.wstring());
    Check(!r_empty.ok, "Zero-byte local file rejected");
    std::filesystem::remove(empty_file);

    const auto valid_file = CreateUniqueTempFilePath(temp_dir, L"soniclite_valid_", L".wav");
    {
        std::ofstream ofs(valid_file, std::ios::binary);
        ofs << "RIFF1234WAVE";
    }
    auto r_valid = ValidateUserSourceInput(valid_file.wstring());
    Check(r_valid.ok && r_valid.kind == SourceKind::LocalFile, "Non-empty readable local file accepted");
    Check(r_valid.file_size_bytes == 12, "File size measured accurately");

    auto r_quoted = ValidateUserSourceInput(L"\"" + valid_file.wstring() + L"\"");
    Check(r_quoted.ok && r_quoted.kind == SourceKind::LocalFile, "Quoted local path accepted");

    std::filesystem::remove(valid_file);

    std::uint64_t avail = 0;
    Check(HasSufficientDiskSpace(temp_dir, 1024, &avail) && avail > 1024, "Disk space check reports positive available bytes");
}

} // namespace

int main() {
    TestUrlClassification();
    TestSsrfAndUrlPolicy();
    TestLocalFileValidation();

    if (g_failures == 0) {
        std::cout << "All source validation, URL policy, and SSRF protection tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " test(s) failed.\n";
    return 1;
}

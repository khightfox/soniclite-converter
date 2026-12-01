#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace soniclite {

struct ParsedUrl {
    bool valid = false;
    bool is_https = false;
    std::wstring scheme;
    std::wstring host;
    std::uint16_t port = 0;
    std::wstring path_and_query;
    std::wstring normalized_url;
};

enum class UrlPolicyStatus {
    Allowed = 0,
    InvalidSyntax = 1,
    UnsupportedScheme = 2,
    YouTubeRestricted = 3,
    BlockedHostOrIp = 4,
    DnsResolutionFailed = 5
};

struct UrlPolicyResult {
    UrlPolicyStatus status = UrlPolicyStatus::InvalidSyntax;
    ParsedUrl parsed;
    std::vector<std::wstring> resolved_ips;
    std::wstring message;

    bool Allowed() const noexcept { return status == UrlPolicyStatus::Allowed; }
};

class UrlPolicy {
public:
    // Parse and validate URL syntax (scheme, host, port, no embedded credentials)
    static ParsedUrl ParseUrl(std::wstring_view raw_url, std::wstring* out_error = nullptr);

    // Resolve relative redirect Location against base URL
    static std::wstring ResolveRedirectUrl(const ParsedUrl& base, std::wstring_view location);

    // Pure IP / hostname SSRF checks (no network I/O, fully unit-testable)
    static bool IsBlockedIpv4(std::uint32_t ipv4_host_order) noexcept;
    static bool IsBlockedIpv6(const std::uint8_t addr[16]) noexcept;
    static bool IsBlockedIpString(std::wstring_view ip_text);
    static bool IsBlockedHostname(std::wstring_view lower_host);
    static bool IsYouTubeHostname(std::wstring_view lower_host);

    // Full policy evaluation: syntax + YouTube policy + hostname check + optional DNS resolution check
    static UrlPolicyResult EvaluateUrl(std::wstring_view raw_url, bool resolve_dns = true);
};

} // namespace soniclite

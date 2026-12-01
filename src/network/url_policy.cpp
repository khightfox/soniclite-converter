#include "network/url_policy.h"

#include "utilities/path_utils.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <cstring>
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

class WinsockScope {
public:
    WinsockScope() {
        WSADATA wsa{};
        ok_ = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~WinsockScope() {
        if (ok_) {
            WSACleanup();
        }
    }
    bool Ok() const noexcept { return ok_; }

private:
    bool ok_ = false;
};

} // namespace

bool UrlPolicy::IsYouTubeHostname(std::wstring_view lower_host) {
    return lower_host == L"youtube.com" ||
           lower_host == L"www.youtube.com" ||
           lower_host == L"m.youtube.com" ||
           lower_host == L"music.youtube.com" ||
           lower_host == L"youtu.be" ||
           lower_host == L"www.youtu.be" ||
           lower_host.ends_with(L".youtube.com");
}

bool UrlPolicy::IsBlockedHostname(std::wstring_view lower_host) {
    if (lower_host.empty()) {
        return true;
    }
    // Trim optional trailing FQDN dot
    while (!lower_host.empty() && lower_host.back() == L'.') {
        lower_host.remove_suffix(1);
    }
    if (lower_host.empty()) {
        return true;
    }

    if (lower_host == L"localhost" ||
        lower_host == L"ip6-localhost" ||
        lower_host == L"ip6-loopback" ||
        lower_host == L"metadata" ||
        lower_host == L"metadata.google.internal" ||
        lower_host == L"metadata.goog" ||
        lower_host == L"instance-data" ||
        lower_host.ends_with(L".localhost") ||
        lower_host.ends_with(L".local") ||
        lower_host.ends_with(L".internal") ||
        lower_host.ends_with(L".localdomain") ||
        lower_host.ends_with(L".home.arpa") ||
        lower_host.ends_with(L".lan")) {
        return true;
    }

    // Reject single-label hostnames (internal intranet hostnames like "intranet", "redis", "db")
    // unless it's an IP literal (which is checked separately by IsBlockedIpString).
    if (lower_host.find(L'.') == std::wstring_view::npos &&
        lower_host.find(L':') == std::wstring_view::npos) {
        return true;
    }

    return false;
}

bool UrlPolicy::IsBlockedIpv4(std::uint32_t ip) noexcept {
    const std::uint8_t a = static_cast<std::uint8_t>((ip >> 24) & 0xFF);
    const std::uint8_t b = static_cast<std::uint8_t>((ip >> 16) & 0xFF);
    const std::uint8_t c = static_cast<std::uint8_t>((ip >> 8) & 0xFF);

    if (a == 0) return true;                                  // 0.0.0.0/8 unspecified
    if (a == 10) return true;                                 // 10.0.0.0/8 private
    if (a == 100 && (b >= 64 && b <= 127)) return true;       // 100.64.0.0/10 CGNAT
    if (a == 127) return true;                                // 127.0.0.0/8 loopback
    if (a == 169 && b == 254) return true;                    // 169.254.0.0/16 link-local & cloud metadata
    if (a == 172 && (b >= 16 && b <= 31)) return true;        // 172.16.0.0/12 private
    if (a == 192 && b == 0 && c == 0) return true;            // 192.0.0.0/24 IETF protocol
    if (a == 192 && b == 0 && c == 2) return true;            // 192.0.2.0/24 TEST-NET-1
    if (a == 192 && b == 168) return true;                    // 192.168.0.0/16 private
    if (a == 198 && (b == 18 || b == 19)) return true;        // 198.18.0.0/15 benchmarking
    if (a == 198 && b == 51 && c == 100) return true;         // 198.51.100.0/24 TEST-NET-2
    if (a == 203 && b == 0 && c == 113) return true;          // 203.0.113.0/24 TEST-NET-3
    if (a >= 224) return true;                                // 224.0.0.0/4 multicast + 240.0.0.0/4 reserved
    return false;
}

bool UrlPolicy::IsBlockedIpv6(const std::uint8_t addr[16]) noexcept {
    // Unspecified (::) and Loopback (::1)
    bool first_15_zero = true;
    for (int i = 0; i < 15; ++i) {
        if (addr[i] != 0) {
            first_15_zero = false;
            break;
        }
    }
    if (first_15_zero && (addr[15] == 0 || addr[15] == 1)) {
        return true;
    }

    // IPv4-mapped IPv6 (::ffff:a.b.c.d)
    bool is_v4_mapped = true;
    for (int i = 0; i < 10; ++i) {
        if (addr[i] != 0) {
            is_v4_mapped = false;
            break;
        }
    }
    if (is_v4_mapped && addr[10] == 0xFF && addr[11] == 0xFF) {
        const std::uint32_t v4 =
            (static_cast<std::uint32_t>(addr[12]) << 24) |
            (static_cast<std::uint32_t>(addr[13]) << 16) |
            (static_cast<std::uint32_t>(addr[14]) << 8) |
            static_cast<std::uint32_t>(addr[15]);
        return IsBlockedIpv4(v4);
    }

    // NAT64 well-known prefix 64:ff9b::/96
    if (addr[0] == 0x00 && addr[1] == 0x64 && addr[2] == 0xFF && addr[3] == 0x9B &&
        addr[4] == 0 && addr[5] == 0 && addr[6] == 0 && addr[7] == 0 &&
        addr[8] == 0 && addr[9] == 0 && addr[10] == 0 && addr[11] == 0) {
        const std::uint32_t v4 =
            (static_cast<std::uint32_t>(addr[12]) << 24) |
            (static_cast<std::uint32_t>(addr[13]) << 16) |
            (static_cast<std::uint32_t>(addr[14]) << 8) |
            static_cast<std::uint32_t>(addr[15]);
        return IsBlockedIpv4(v4);
    }

    // Unique local / private IPv6: fc00::/7
    if ((addr[0] & 0xFE) == 0xFC) {
        return true;
    }

    // Link-local IPv6: fe80::/10
    if (addr[0] == 0xFE && (addr[1] & 0xC0) == 0x80) {
        return true;
    }

    // Deprecated site-local IPv6: fec0::/10
    if (addr[0] == 0xFE && (addr[1] & 0xC0) == 0xC0) {
        return true;
    }

    // Multicast: ff00::/8
    if (addr[0] == 0xFF) {
        return true;
    }

    // Documentation: 2001:db8::/32
    if (addr[0] == 0x20 && addr[1] == 0x01 && addr[2] == 0x0D && addr[3] == 0xB8) {
        return true;
    }

    // AWS IMDS IPv6 fd00:ec2::254 is already covered by fc00::/7 above
    return false;
}

bool UrlPolicy::IsBlockedIpString(std::wstring_view ip_text) {
    std::wstring clean(ip_text);
    if (clean.size() >= 2 && clean.front() == L'[' && clean.back() == L']') {
        clean = clean.substr(1, clean.size() - 2);
    }
    // Strip IPv6 zone index if present (e.g. fe80::1%12)
    const auto pct = clean.find(L'%');
    if (pct != std::wstring::npos) {
        clean.resize(pct);
    }

    IN_ADDR v4{};
    if (InetPtonW(AF_INET, clean.c_str(), &v4) == 1) {
        return IsBlockedIpv4(ntohl(v4.S_un.S_addr));
    }

    IN6_ADDR v6{};
    if (InetPtonW(AF_INET6, clean.c_str(), &v6) == 1) {
        return IsBlockedIpv6(v6.u.Byte);
    }

    return false;
}

ParsedUrl UrlPolicy::ParseUrl(std::wstring_view raw_url, std::wstring* out_error) {
    ParsedUrl result{};
    const std::wstring trimmed = TrimWhitespace(raw_url);
    if (trimmed.empty() || trimmed.size() > 4096) {
        if (out_error) *out_error = L"Invalid URL.";
        return result;
    }

    // Reject control characters or whitespace inside URL
    for (wchar_t ch : trimmed) {
        if (ch <= 0x20 || ch == 0x7F) {
            if (out_error) *out_error = L"Invalid URL: contains whitespace or control characters.";
            return result;
        }
    }

    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    std::array<wchar_t, 32> scheme{};
    std::array<wchar_t, 512> host{};
    std::array<wchar_t, 256> user{};
    std::array<wchar_t, 256> pass{};
    std::array<wchar_t, 2048> path{};
    std::array<wchar_t, 2048> extra{};

    uc.lpszScheme = scheme.data();
    uc.dwSchemeLength = static_cast<DWORD>(scheme.size());
    uc.lpszHostName = host.data();
    uc.dwHostNameLength = static_cast<DWORD>(host.size());
    uc.lpszUserName = user.data();
    uc.dwUserNameLength = static_cast<DWORD>(user.size());
    uc.lpszPassword = pass.data();
    uc.dwPasswordLength = static_cast<DWORD>(pass.size());
    uc.lpszUrlPath = path.data();
    uc.dwUrlPathLength = static_cast<DWORD>(path.size());
    uc.lpszExtraInfo = extra.data();
    uc.dwExtraInfoLength = static_cast<DWORD>(extra.size());

    if (!WinHttpCrackUrl(trimmed.c_str(), static_cast<DWORD>(trimmed.size()), 0, &uc)) {
        if (out_error) *out_error = L"Invalid URL format.";
        return result;
    }

    if (uc.dwUserNameLength > 0 || uc.dwPasswordLength > 0) {
        if (out_error) *out_error = L"URLs containing embedded credentials are not permitted.";
        return result;
    }

    const std::wstring lower_scheme = ToLowerWide(std::wstring_view(uc.lpszScheme, uc.dwSchemeLength));
    if (lower_scheme != L"http" && lower_scheme != L"https") {
        if (out_error) *out_error = L"Unsupported URL scheme. Only http:// and https:// are allowed.";
        return result;
    }

    std::wstring host_str(uc.lpszHostName, uc.dwHostNameLength);
    // Strip IPv6 brackets for consistent storage
    if (host_str.size() >= 2 && host_str.front() == L'[' && host_str.back() == L']') {
        host_str = host_str.substr(1, host_str.size() - 2);
    }
    host_str = ToLowerWide(host_str);
    if (host_str.empty()) {
        if (out_error) *out_error = L"Invalid URL: missing hostname.";
        return result;
    }

    std::wstring full_path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (full_path.empty()) {
        full_path = L"/";
    }
    if (uc.dwExtraInfoLength > 0) {
        // Strip fragment (#...) before sending over HTTP
        std::wstring_view extra_sv(uc.lpszExtraInfo, uc.dwExtraInfoLength);
        const auto hash = extra_sv.find(L'#');
        if (hash != std::wstring_view::npos) {
            extra_sv = extra_sv.substr(0, hash);
        }
        full_path.append(extra_sv);
    }

    result.valid = true;
    result.scheme = lower_scheme;
    result.is_https = (lower_scheme == L"https");
    result.host = host_str;
    result.port = uc.nPort != 0 ? static_cast<std::uint16_t>(uc.nPort)
                                : static_cast<std::uint16_t>(result.is_https ? 443 : 80);
    result.path_and_query = full_path;
    result.normalized_url = trimmed;
    return result;
}

std::wstring UrlPolicy::ResolveRedirectUrl(const ParsedUrl& base, std::wstring_view location) {
    const std::wstring loc = TrimWhitespace(location);
    if (loc.empty()) {
        return {};
    }
    if (loc.find(L"://") != std::wstring::npos) {
        return loc;
    }
    const bool default_port = (base.is_https && base.port == 443) || (!base.is_https && base.port == 80);
    const bool is_ipv6 = base.host.find(L':') != std::wstring::npos;
    std::wstring origin = base.scheme + L"://" + (is_ipv6 ? (L"[" + base.host + L"]") : base.host);
    if (!default_port) {
        origin += L":" + std::to_wstring(base.port);
    }

    if (loc.starts_with(L"//")) {
        return base.scheme + L":" + loc;
    }
    if (loc.front() == L'/') {
        return origin + loc;
    }

    // Relative path against base directory
    std::wstring base_dir = base.path_and_query;
    const auto q = base_dir.find(L'?');
    if (q != std::wstring::npos) base_dir.resize(q);
    const auto slash = base_dir.rfind(L'/');
    if (slash != std::wstring::npos) {
        base_dir.resize(slash + 1);
    } else {
        base_dir = L"/";
    }
    return origin + base_dir + loc;
}

UrlPolicyResult UrlPolicy::EvaluateUrl(std::wstring_view raw_url, bool resolve_dns) {
    UrlPolicyResult res{};

    std::wstring parse_err;
    res.parsed = ParseUrl(raw_url, &parse_err);
    if (!res.parsed.valid) {
        const std::wstring lower = ToLowerWide(TrimWhitespace(raw_url));
        if (lower.find(L"://") != std::wstring::npos &&
            !lower.starts_with(L"http://") && !lower.starts_with(L"https://")) {
            res.status = UrlPolicyStatus::UnsupportedScheme;
        } else {
            res.status = UrlPolicyStatus::InvalidSyntax;
        }
        res.message = parse_err.empty() ? L"Invalid URL." : parse_err;
        return res;
    }

    if (IsYouTubeHostname(res.parsed.host)) {
        res.status = UrlPolicyStatus::YouTubeRestricted;
        res.message =
            L"YouTube URL recognized. Direct downloading from YouTube is not supported by SonicLite Converter. "
            L"Please convert a locally available media file that you own or are authorized to process.";
        return res;
    }

    // Check literal IP address first
    IN_ADDR literal_v4{};
    IN6_ADDR literal_v6{};
    const bool is_literal_v4 = (InetPtonW(AF_INET, res.parsed.host.c_str(), &literal_v4) == 1);
    const bool is_literal_v6 = (InetPtonW(AF_INET6, res.parsed.host.c_str(), &literal_v6) == 1);

    if (is_literal_v4) {
        if (IsBlockedIpv4(ntohl(literal_v4.S_un.S_addr))) {
            res.status = UrlPolicyStatus::BlockedHostOrIp;
            res.message = L"Blocked destination: private, loopback, link-local, or internal IPv4 address is not allowed.";
            return res;
        }
        res.resolved_ips.push_back(res.parsed.host);
        res.status = UrlPolicyStatus::Allowed;
        res.message = L"Destination IP allowed.";
        return res;
    }

    if (is_literal_v6) {
        if (IsBlockedIpv6(literal_v6.u.Byte)) {
            res.status = UrlPolicyStatus::BlockedHostOrIp;
            res.message = L"Blocked destination: private, loopback, link-local, or internal IPv6 address is not allowed.";
            return res;
        }
        res.resolved_ips.push_back(res.parsed.host);
        res.status = UrlPolicyStatus::Allowed;
        res.message = L"Destination IP allowed.";
        return res;
    }

    if (IsBlockedHostname(res.parsed.host)) {
        res.status = UrlPolicyStatus::BlockedHostOrIp;
        res.message = L"Blocked destination: localhost, local network, or internal hostname is not allowed.";
        return res;
    }

    if (!resolve_dns) {
        res.status = UrlPolicyStatus::Allowed;
        res.message = L"URL passed static policy checks.";
        return res;
    }

    // Resolve DNS and verify EVERY returned address against SSRF rules
    WinsockScope wsa;
    if (!wsa.Ok()) {
        res.status = UrlPolicyStatus::DnsResolutionFailed;
        res.message = L"Failed to initialize Windows networking for DNS validation.";
        return res;
    }

    ADDRINFOW hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    ADDRINFOW* addr_list = nullptr;
    const int gai = GetAddrInfoW(res.parsed.host.c_str(), nullptr, &hints, &addr_list);
    if (gai != 0 || addr_list == nullptr) {
        res.status = UrlPolicyStatus::DnsResolutionFailed;
        res.message = L"Unable to resolve destination hostname.";
        return res;
    }

    bool blocked_any = false;
    for (ADDRINFOW* cur = addr_list; cur != nullptr; cur = cur->ai_next) {
        wchar_t ip_buf[INET6_ADDRSTRLEN]{};
        if (cur->ai_family == AF_INET) {
            const auto* sin = reinterpret_cast<const sockaddr_in*>(cur->ai_addr);
            if (IsBlockedIpv4(ntohl(sin->sin_addr.S_un.S_addr))) {
                blocked_any = true;
                break;
            }
            if (InetNtopW(AF_INET, &sin->sin_addr, ip_buf, ARRAYSIZE(ip_buf))) {
                res.resolved_ips.emplace_back(ip_buf);
            }
        } else if (cur->ai_family == AF_INET6) {
            const auto* sin6 = reinterpret_cast<const sockaddr_in6*>(cur->ai_addr);
            if (IsBlockedIpv6(sin6->sin6_addr.u.Byte)) {
                blocked_any = true;
                break;
            }
            if (InetNtopW(AF_INET6, &sin6->sin6_addr, ip_buf, ARRAYSIZE(ip_buf))) {
                res.resolved_ips.emplace_back(ip_buf);
            }
        }
    }
    FreeAddrInfoW(addr_list);

    if (blocked_any || res.resolved_ips.empty()) {
        res.status = UrlPolicyStatus::BlockedHostOrIp;
        res.message = L"Blocked destination: hostname resolves to a private, loopback, link-local, or disallowed IP address.";
        return res;
    }

    res.status = UrlPolicyStatus::Allowed;
    res.message = L"Destination hostname and resolved IP address passed security policy.";
    return res;
}

} // namespace soniclite

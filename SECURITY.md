# Security Policy

## Supported Versions

Security fixes apply to the latest release of SonicLite Converter on supported Windows 10 and Windows 11 systems.

## Security Architecture & Protections

SonicLite Converter is built with defense-in-depth for native desktop media processing:

1. **No Shell Execution / Argument Injection Protection**
   - `ffmpeg.exe` and `ffprobe.exe` are launched directly via `CreateProcessW` using structured argument lists and Windows `CommandLineToArgvW`-compliant quoting.
   - Untrusted input paths or URLs are never concatenated into `cmd.exe` or shell scripts.
   - Child processes are attached to a Windows Job Object (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) to prevent orphaned background processes.

2. **Authorized URL Handling & SSRF Protections**
   - Only `http://` and `https://` schemes are accepted for remote URLs (`file://`, `ftp://`, embedded credentials, and local paths via URL are rejected).
   - Hostnames and **all** DNS-resolved IPv4 and IPv6 addresses are validated against SSRF blocklists prior to connection:
     - `localhost`, `*.localhost`, `*.local`, `*.internal`, single-label intranet hostnames
     - Loopback (`127.0.0.0/8`, `::1`), RFC 1918 private networks (`10/8`, `172.16/12`, `192.168/16`), CGNAT (`100.64/10`), IPv6 Unique Local (`fc00::/7`)
     - Link-local & cloud metadata ranges (`169.254.0.0/16`, `fe80::/10`, `metadata.google.internal`)
     - IPv4-mapped IPv6 (`::ffff:0:0/96`) and NAT64 (`64:ff9b::/96`) embedded IPv4 addresses
   - Automatic HTTP redirects are disabled in WinHTTP; every redirect hop (up to 5 hops) is resolved manually and fully revalidated against DNS and SSRF policy.
   - TLS certificate validation is strictly enforced and never disabled.
   - Downloads enforce `Content-Type` validation, `Content-Length` and streaming byte caps, connection/read timeouts, and unpredictable temporary filenames.

3. **Restricted Platform Policy**
   - SonicLite Converter does **not** extract restricted YouTube streams, bypass DRM, bypass authentication, or circumvent platform download controls.

4. **Filesystem & Database Safety**
   - Generated filenames are sanitized against illegal Windows characters, control characters, path separators, trailing dots, and reserved Windows device names (`CON`, `NUL`, `PRN`, `AUX`, `COM1`–`COM9`, `LPT1`–`LPT9`).
   - Conversions write to unpredictable temporary `.part` paths and move atomically to the final filename only after successful completion. Incomplete temporary outputs are removed on error or cancellation.
   - All SQLite queries use prepared statements with parameter binding (`sqlite3_prepare_v2` + `sqlite3_bind_*`) and `SQLITE_OMIT_LOAD_EXTENSION`.
   - User data, settings, history, and logs are stored strictly in per-user `%APPDATA%\SonicLite Converter` — never inside `Program Files`.
   - Normal operation requires standard user privileges (`asInvoker`), installs no background services, and collects zero telemetry.

## Reporting a Vulnerability

Please report suspected security vulnerabilities responsibly via GitHub Security Advisories (private vulnerability reporting) rather than opening a public issue. Include:

- Affected SonicLite Converter version and architecture (`x64` / `x86`).
- Minimal reproduction steps or proof-of-concept input.
- Impact assessment.

We aim to acknowledge reports promptly and issue a fix and advisory after verification.

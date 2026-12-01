# Security Design & Hardening Verification

This document supplements the top-level [SECURITY.md](../SECURITY.md) with implementation references and verification status.

## Implemented Controls

| Security Control | Implementation Location | Automated Verification |
|---|---|---|
| Safe process launch (no shell / `cmd.exe`) | `src/ffmpeg/ffmpeg_runner.cpp` (`CreateProcessW` + `QuoteWindowsArgument`) | `test_ffmpeg_conversion` (`TestWindowsArgumentQuoting`) |
| Orphan child process prevention | `src/ffmpeg/ffmpeg_runner.cpp` (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) | `test_ffmpeg_conversion`, `test_task_queue` |
| Deadlock-free stdout/stderr capture | `src/ffmpeg/ffmpeg_runner.cpp` (dedicated concurrent reader threads + byte cap) | `test_ffmpeg_conversion` |
| Filename & path sanitization | `src/utilities/path_utils.cpp` (`SanitizeFileName` + reserved Windows names) | `test_conversion_profiles` |
| Atomic temp-output staging & cleanup | `src/core/conversion_service.cpp` (`CreateUniqueTempFilePath` + `MoveFileExW`) | `test_ffmpeg_conversion` |
| SSRF IPv4/IPv6/hostname/DNS blocklist | `src/network/url_policy.cpp` (`UrlPolicy::EvaluateUrl`) | `test_source_validation` |
| Per-hop redirect revalidation | `src/network/winhttp_client.cpp` (`WINHTTP_OPTION_REDIRECT_POLICY_NEVER` + manual loop) | `test_source_validation` |
| Strict TLS verification (never bypassed) | `src/network/winhttp_client.cpp` (`WINHTTP_FLAG_SECURE`, no ignore flags) | Code audit |
| Content-Type & max download size cap | `src/network/winhttp_client.cpp` | `test_source_validation` |
| YouTube policy enforcement (no extraction) | `src/core/source_validator.cpp`, `src/network/url_policy.cpp` | `test_source_validation` |
| Parameterized SQLite queries (no SQLi) | `src/database/database.cpp`, `src/database/history_repository.cpp` | `test_settings` (SQLi probe test) |
| Per-user data storage (`%APPDATA%`) | `src/app/app_config.cpp` (`FOLDERID_RoamingAppData`) | `test_settings`, live launch |
| Log redaction & size rotation | `src/utilities/logger.cpp` (`RedactSensitiveText`, 1 MB rotation) | `test_settings` |
| Standard user execution (`asInvoker`) | `resources/app.manifest`, `installer/windows-*.iss` (`PrivilegesRequired=lowest`) | Installer test |

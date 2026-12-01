# Contributing to SonicLite Converter

Thank you for considering contributing to **SonicLite Converter**!

## Guiding Principles

Before submitting changes, keep the project's non-negotiable engineering goals in mind:

1. **Native Win32 C++20 only** — No Electron, WebView, Qt, .NET, Python, or heavy UI frameworks.
2. **Small, fast, low-memory** — Keep startup instant and idle memory/CPU minimal.
3. **Security first** — Never introduce shell command concatenation, unvalidated URL redirects, disabled TLS verification, or raw SQL string concatenation.
4. **Authorized media only** — Do not submit PRs implementing YouTube stream extraction, DRM bypass, authentication bypass, or scraping of restricted platforms.
5. **Honest architecture verification** — Never mix x86 and x64 dependencies and never claim support for an untested architecture.

## Development Workflow

1. Follow [docs/BUILDING.md](docs/BUILDING.md) to configure and build locally.
2. Compile cleanly with MSVC `/W4 /permissive-` (zero new warnings).
3. Run all automated tests via CTest:
   ```powershell
   ctest --preset win64-release --output-on-failure
   ```
4. Add unit or integration tests in `tests/` for new features or bug fixes.
5. Update documentation (`README.md`, `docs/`, `THIRD_PARTY_NOTICES.md`) if behavior or dependencies change.

## Pull Request Checklist

- [ ] Code compiles cleanly in Debug and Release without warnings.
- [ ] All CTest suites pass.
- [ ] No build artifacts, personal logs, private media files, or unlicensed binaries are committed.
- [ ] Third-party license implications have been reviewed and documented.

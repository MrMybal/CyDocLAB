# Changelog

## [0.1.3] - 2026-12-05
<!-- cyinstaller: severity=recommended -->

### Added

- Native CyMCPSDK 0.8.0 server with on-demand discovery, category counts and native paginated result grep.
- Embedded Code Mode enabled in the distributed server, with an explicit option for ordinary calls.
- Automatically discover the bundled AI guide and bilingual CyDoc manual; read document bodies only on demand.
- Shared application-owned CyInsightLib tracing with static labels and private payloads excluded.

### Changed

- Preserve existing CyToolsCore jobs, analysis modes, permissions and user data.
- Build and publish Windows/Linux updates locally; repository workflows are manual-only.

## [0.1.2] - 2026-11-28
<!-- cyinstaller: severity=recommended -->

### Added

- Linux Debian package alongside the offline setup and portable distribution.
- Documented migration from the previous Ed25519 release to a fresh GitHub-mode installation.

### Changed

- Explicitly allow custom setup destinations while retaining the CyDocLab folder name and existing locations.
- Wait for analysis worker finalization before CLI report export.
- Refresh the Windows and Linux CyInstaller engines with prepared-update and recovery fixes.
- Use explicit GitHub trust mode with HTTPS and SHA-256; no release signing key is required.
- Preserve installed user data and isolated portable data across updates and rollback.
- Reopen the last document after an updater relaunch and retain saved case notes.
- Refresh the English and French offline manual and download links.

## [0.1.1] - 2026-11-28
<!-- cyinstaller: severity=recommended -->

### Added

- Linux x64 desktop packages with a private Python runtime.
- Autonomous Windows and Linux portable archives with preserved local data.
- Verified shared OCR language files through the optional CyModelHub client.

### Changed

- Upgrade the bilingual manual reader to CyDoc 0.2.0, with tutorials and troubleshooting.
- Open help in the selected language with correctly encoded local paths.
- Support the OpenSSL 3.0 API supplied by Ubuntu 24.04.

## [0.1.0] - 2026-11-26
<!-- cyinstaller: severity=recommended -->

### Added

- Windows x64 setup with CyInstaller and a bundled Python runtime.
- Startup confirmation and a CyInstaller update action in Settings.
- Per-user settings, case notes and job reports outside the installed program.

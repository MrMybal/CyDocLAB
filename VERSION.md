# CyDocLab 0.1.2

[Français](VERSION.fr.md) · [README](README.md)

The project remains in development. This release updates the desktop, distribution packages and bilingual manual.

## Changes

- Linux x64 desktop launcher, native runtime and CyInstaller packaging.
- Windows and Linux portable copies with local data and a bundled update engine.
- OCR language files can be resolved from verified CyModelHub packages as well as a local directory.
- CyDoc 0.2.0 reader with guided investigations, symptom-based troubleshooting and accessible diagrams.
- Localized help links that encode installation paths correctly.

## Platforms and limits

The binary targets are Windows x64 and Linux x64 with Ubuntu 24.04 as the Linux baseline. Other Linux distributions require compatible desktop libraries and glibc 2.39 or newer. macOS and other architectures are not packaged.

OCR language models and the optional CyModelHub service are installed separately. Trust and historical-evidence configuration determines the scope of signature and archive validation. Existing local data should be backed up before changing distribution type.

## Release delivery

Windows setup, Linux .run/.deb and complete portables use the refreshed CyInstaller engine. GitHub mode uses HTTPS and SHA-256 without a release signing key. Online updates require release assets accessible without authentication; offline installers and portables remain available. Ed25519 installations require the fresh-install migration described in the manual.

# CyDocLab 0.1.0

[Français](VERSION.fr.md) · [README](README.md)

The project is in development. This source snapshot includes the C++20 engine, the optional CyUI panels and the desktop workspace.

## Included

- PDF object and revision inventory, page fonts and static actions.
- Optional OCR comparison and visual scan analysis.
- Optional Office macro, embedded object and external reference inspection.
- Optional PDF signature, timestamp and historical trust validation.
- CyToolsCore desktop, CLI and MCP entry points, with job-local JSON summaries.
- English and French offline documentation generated with CyDoc.

## Verified scope and limits

The Windows x64 build was exercised with the six desktop analysis modes through CyToolsCore CLI. The Windows launcher displayed a PDF report from a different working directory. MCP stdio ran a PDF analysis. The Linux launcher source awaits platform validation.

Signature and archive results depend on the configured trust and historical evidence. OCR requires separately installed language data. The desktop form exposes the main analysis options. Advanced controls are available through the C++ API.

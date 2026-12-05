<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/en/overview">Offline manual</a><br>
      <a href="https://github.com/MrMybal/CyDocLAB">GitHub repository</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle">
      <strong>Document forensics</strong><br><sub>C++20</sub>
    </td>
    <td width="300" align="right" valign="top">
      <p><sub>Application license</sub><br><a href="LICENSE"><strong>Apache-2.0</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.md"><strong>0.1.3</strong></a><br><strong>IN DEVELOPMENT</strong></p>
    </td>
  </tr>
</table>

<h1 align="center">CyDocLab</h1>

Optional [CyMCPSDK 0.8.0 integration](docs/MCP.md): on-demand discovery, API categories, native paginated result grep, documentation resources and embedded Code Mode. Enable `CYDOCLAB_WITH_MCP` or `CYDOCLAB_BUILD_MCP_SERVER`; existing CyToolsCore interfaces remain available.

CyDocLab is a C++20 toolkit for technical document review. It produces typed reports on PDF structure, Office content, scanned pages and digital signatures.

> **In development · 0.1.3**
>
> See the [installation options](#installation) and [version notes and limitations](VERSION.md) for platform support and feature coverage.

## Use CyDocLab

| Entry point | Purpose |
| --- | --- |
| `CyDocLab::cydoclab` | Analyze document bytes and integrate the results in a native application. |
| `CyDocLab::ui` | Add report panels to an existing CyUI and Dear ImGui application. |
| `CyDocLab.exe` | Analyze documents in a desktop workspace backed by CyToolsCore. |

The engine inventories PDF revisions, objects, fonts and actions. Optional modules detect OCR and scan discrepancies, inventory Office macros and external links, and validate PDF signatures, timestamps and eIDAS evidence. CyToolsCore gives the desktop app, CLI and MCP a shared analysis operation. The desktop shows the typed report and saves a JSON summary.

Indicators have forensic context. Review their location, coverage and diagnostic evidence against the original file.

---

## Installation

Build the C++20 core with CMake 3.21+ and a CMake package for qpdf 12+. The binary targets are Windows x64 and Linux x64 (Ubuntu 24.04 baseline, glibc 2.39+). Linux graphical use requires compatible X11 or Wayland desktop libraries.

The desktop additionally requires the CyUI checkout, SDL3 3.2+ and a private Python 3.11+ environment with the CyToolsCore 0.14.1 platform wheel. The OCR module uses local language files or verified shared CyModelHub models. See the [desktop guide](app/README.md) and [optional components and C++ examples](docs/reference.fr.md).

### Packaged application

Release delivery uses GitHub mode (HTTPS and SHA-256), without an Ed25519 release signature. Online updates require GitHub release assets accessible without authentication; use offline installers or portables when access is restricted. Earlier Ed25519 installations need the [documented fresh-install migration](Documentation/Documentation.html#/en/desktop/trust-migration).

The Windows setup and Linux `.run` propose the `CyDocLab` folder and allow another writable destination. Existing installations keep their location; the `.deb` follows its system package layout. Use the setup for a per-user installation, or extract the portable archive into a writable directory:

| Platform | Installer | Portable copy |
| --- | --- | --- |
| Windows x64 | [CyDocLab-0.1.3-win-x64-setup.exe](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-win-x64-setup.exe) | [CyDocLab-0.1.3-win-x64-portable.zip](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-win-x64-portable.zip) |
| Linux x64 | [CyDocLab-0.1.3-linux-x64-setup.run](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-linux-x64-setup.run) / [.deb](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-linux-x64.deb) | [CyDocLab-0.1.3-linux-x64-portable.zip](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-linux-x64-portable.zip) |

On Linux, make the setup executable before running it. Start a portable copy with `CyDocLab.exe` on Windows or `./CyDocLab.sh` on Linux. Python is bundled. Keep `_cyinstall/`, `CyInstallerUpdate` and the complete application directory together; the portable copy stores its data under `data/` and preserves it during updates. OCR language models and the optional CyModelHub service remain separate.

### Get the source

```sh
git clone https://github.com/MrMybal/CyDocLAB.git
cd CyDocLAB
```

### Build the core

With qpdf in CMake's package search path:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

For desktop builds, configure with `CYDOCLAB_BUILD_APP=ON` and `CYDOCLAB_CYUI_SOURCE_DIR` pointing at the CyUI checkout. The output under the build directory includes `standalone/`. For host integration, see the [CyUI integration guide](ui/README.md).

### Read the manual

Open [Documentation/Documentation.html](Documentation/Documentation.html#/en/overview) locally with the entire `Documentation/` directory. The reader uses CyDoc 0.2.0; CyDocLab remains at 0.1.3. No server or Node.js is needed to read it.

| Your task | Guide |
| --- | --- |
| Review your first PDF or scanned page | [Guided investigation](Documentation/Documentation.html#/en/quickstart/first-review) |
| Understand findings and coverage | [Analysis guide](Documentation/Documentation.html#/en/analysis/review-map) |
| Check signatures and trust | [Signature guide](Documentation/Documentation.html#/en/trust/signatures) |
| Resolve an error or missing result | [Troubleshooting](Documentation/Documentation.html#/en/troubleshooting) |
| Integrate the engine or panels | [C++ integration](Documentation/Documentation.html#/en/integration/core) |

The desktop's **Manual** entry opens the same reader in the selected application language. The [documentation workspace](.CyDocBuild/README.md) describes local generation and maintenance.

---

## License

CyDocLab uses [Apache License 2.0](LICENSE). Dependencies keep their own terms.

| Dependency · source | License or notices | Use |
| --- | --- | --- |
| [qpdf](https://github.com/qpdf/qpdf) | [Apache-2.0](https://github.com/qpdf/qpdf/blob/main/LICENSE.txt) | Core PDF parsing |
| [PDFium](https://pdfium.googlesource.com/pdfium/) | [BSD-style and bundled notices](https://pdfium.googlesource.com/pdfium/+/refs/heads/main/LICENSE). The [Windows build scripts](https://github.com/bblanchon/pdfium-binaries) are MIT. | Optional rendering and PDF text extraction |
| [Tesseract](https://github.com/tesseract-ocr/tesseract), [Leptonica](https://github.com/DanBloomberg/leptonica) | [Apache-2.0](https://github.com/tesseract-ocr/tesseract/blob/main/LICENSE), [BSD-2-Clause](https://github.com/DanBloomberg/leptonica/blob/master/leptonica-license.txt) | Optional OCR |
| CyImageLab | MIT notice in its installed package | Optional scan analysis |
| [miniz](https://github.com/richgel999/miniz), [pugixml](https://github.com/zeux/pugixml) | [MIT](https://github.com/richgel999/miniz/blob/master/LICENSE), [MIT](https://github.com/zeux/pugixml/blob/master/LICENSE.md) | Optional ZIP and Office XML readers |
| [OpenSSL](https://github.com/openssl/openssl), [libxml2](https://gitlab.gnome.org/GNOME/libxml2) | [Apache-2.0](https://github.com/openssl/openssl/blob/master/LICENSE.txt), [MIT](https://gitlab.gnome.org/GNOME/libxml2/-/blob/master/Copyright) | Signature and trust-list modules |
| [libcurl](https://curl.se/libcurl/) | [curl license](https://curl.se/docs/copyright.html) | Optional synchronization and revocation retrieval |
| [CyUI](https://github.com/MrMybal/CyUI), [Dear ImGui](https://github.com/ocornut/imgui), [CyToolsCore](https://github.com/MrMybal/CyToolsCore), [SDL](https://github.com/libsdl-org/SDL) | MIT for CyUI, ImGui and CyToolsCore. [zlib](https://github.com/libsdl-org/SDL/blob/main/LICENSE.txt) for SDL. | Panels and desktop runtime |
| [Python 3.14.10](https://www.python.org/) | [PSF license and bundled notices](https://docs.python.org/3.14/license.html) | Private runtime in application distributions |
| [CyModelHub client](https://github.com/MrMybal/CyModelHub) | [MIT](https://github.com/MrMybal/CyModelHub/blob/main/LICENSE-MIT) | Optional shared OCR model discovery; the service is installed separately |
| [Microsoft Visual C++ runtime](https://learn.microsoft.com/visualstudio/releases/2022/redistribution) | Microsoft redistributable terms | Private runtime files included in Windows packages |
| [CyDoc](https://github.com/MrMybal/CyDoc) | [MIT](.CyDocBuild/vendor/CyDoc-LICENSE.txt) | Offline manual reader · CyDoc 0.2.0 |

[Version notes](VERSION.md) · [French README](README.fr.md) · [Technical reference](docs/reference.fr.md)

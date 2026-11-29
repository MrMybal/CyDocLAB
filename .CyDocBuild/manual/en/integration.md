---
id: integration
title: C++ integration
description: Consume typed reports or display them in an existing CyUI application.
section: Integrate
order: 6
revision: 2
previous: overview#entry-points
next:
kind: guide
---

## Link the C++20 core {#core}

**Prerequisites:** a CMake installation of CyDocLab and qpdf 12 or later accessible to the consuming project. Use CMake 3.21+ and a C++20 compiler.

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE CyDocLab::cydoclab)
```

```cpp
#include <cydoclab/pdf.hpp>

const auto document = cydoclab::Document::open("invoice.pdf");
const auto report = cydoclab::inspect_pdf(document);
```

Keep `document` available for further object inspection. The report exposes the digest, PDF version, pages, revisions, objects, indicators, completeness flags and warnings. Check completeness and warnings alongside the findings.

`Document::open` and analysis operations can throw `cydoclab::Error`. Catch it at the host's task boundary and inspect `code()` with the message. The default input limit is 128 MiB; `InputLimits` and `PdfOptions` allow deliberate resource limits. Raising a limit should follow a review of the input and available resources.

Optional modules add PDFium, OCR, visual analysis, Office inspection, signatures and eIDAS support. Require the installed components your host uses, for example:

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS office signatures)
target_link_libraries(my_app PRIVATE
    CyDocLab::cydoclab CyDocLab::office CyDocLab::signatures)
```

The component must have been enabled in the installed build. A missing component is a configuration problem, not an empty analysis result.

## Draw a report with CyUI {#ui}

Add the CyUI checkout and the `ui/` subdirectory to the host project, then link `CyDocLab::ui`. Give CyUI the host's ImGui target through `CYUI_IMGUI_TARGET` when one already exists, so the panels share its context and backend.

1. Call `cydoclab::ui::register_translations()` at startup, before concurrent rendering.
2. Select the locale in CyUI; English is the default and `cyui::setLocale("fr")` selects French.
3. Keep reports and panel state alive while drawing inside the host's ImGui frame.
4. Handle returned object-selection requests by calling `read_pdf_object` for the same document and requested revision.

The host owns file loading, worker threads, error handling, trust decisions and preview textures. Panels consume reports in read-only form. Use a stable panel ID and reset OCR or visual selection state when changing document or page. A scan preview must use the raster corresponding to the report's coordinates.

## Choose an integration boundary {#ownership}

| Responsibility | Owner |
| --- | --- |
| Reading bytes, scheduling work and handling errors | Host application. |
| Typed analysis and diagnostic reports | CyDocLab engine and enabled modules. |
| Drawing panels in an existing frame | CyDocLab UI library, using the host's context. |
| Trust anchors, network permission and evidence policy | Host application and its operator. |

Keep expensive analysis off the rendering thread. Read [interpretation guidance](doc:overview#interpretation) before presenting a finding as a conclusion, and [signature checks](doc:trust#signatures) when consuming validation results.

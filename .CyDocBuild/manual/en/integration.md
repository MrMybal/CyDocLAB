---
id: integration
title: C++ integration
description: Link the core or add reusable CyUI widgets.
section: Integrate
order: 4
revision: 1
---

## Link the C++20 core {#core}

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE CyDocLab::cydoclab)
```

```cpp
#include <cydoclab/pdf.hpp>

const auto document = cydoclab::Document::open("invoice.pdf");
const auto report = cydoclab::inspect_pdf(document);
```

The core requires qpdf 12 or later. Optional modules add PDFium, OCR, visual analysis, Office inspection, signatures and eIDAS support. Use the corresponding installed CMake components when your application depends on them.

## Draw a report with CyUI {#ui}

Add the CyUI checkout and the `ui/` subdirectory to the host project, then link `CyDocLab::ui`. Give CyUI the host's ImGui target when one already exists. Call `cydoclab::ui::register_translations()` at startup, select the locale in CyUI and draw the panel inside the host's frame.

The host owns file loading, worker threads, trust decisions and preview textures. The panels consume existing reports and return an object selection to the host when needed.

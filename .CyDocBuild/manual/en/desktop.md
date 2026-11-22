---
id: desktop
title: Desktop application
description: Run a local analysis or export its JSON summary.
section: Start
order: 1
revision: 1
---

## Analyze a file {#run}

1. Open `CyDocLab.exe` in the Windows build. Keep its `app/` and private Python runtime beside it.
2. In **Workspace**, choose a file or drop it into the window.
3. Select an analysis mode. The build configuration determines which modes are available.
4. For OCR or PDF visual analysis, choose the one-based page number. OCR also needs a local directory of Tesseract language data and installed languages such as `eng` or `fra+eng`.
5. Run the analysis. Inspect the detailed report and use **Copy summary JSON** for a portable summary.

CyToolsCore automatically imports a private copy of the input into the job. The desktop session stores the summary under `data/jobs`. A cancellation requested during a native call is applied at the job boundary.

## Options and troubleshooting {#options}

**Options** controls language, theme and text size. English is the default and French is available immediately. Use **Application log** to inspect local errors. The build must include the relevant module and its dependencies. The original document remains available at its original location.

The command-line entry point is `app/tool.py` under the same private runtime. For an analysis run via the CLI, use the CyToolsCore `--export-dir` option to retain the job bundle outside its temporary session.

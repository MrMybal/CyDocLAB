---
id: desktop
title: Desktop application
description: Open a document, run the analyses and review the findings.
section: Start
order: 1
revision: 2
---

## Analyze a file {#run}

1. Open `CyDocLab.exe` in the Windows build. Keep its `app/` and private Python runtime beside it.
2. Drop a file into the window, click the drop zone or use **Open…** (`Ctrl+O`). Recent documents are listed on the start page.
3. CyDocLab reads the file, computes its SHA-256 and selects the analyses that apply to its format. With **Run automatically on open**, they start at once. Otherwise review the list on the **Overview** and use **Run analyses** (`F5`).
4. Analyses run one after another. The status bar shows the analysis in progress and **Cancel** stops the queue.
5. Review the **Findings** on the **Overview**. Each row has a priority, its analysis and a short explanation. Select a row to open the analysis on the matching item.

CyToolsCore imports a private copy of the input into each job. The desktop session stores each JSON summary under `data/jobs`. A cancellation requested during a native call is applied at the job boundary.

## Read the findings {#findings}

Priorities order the review. They are not verdicts.

| Priority | Examples |
| --- | --- |
| High | JavaScript or launch actions, macros, ActiveX controls, an invalid signature, forbidden changes after signing, text added over a scan. |
| Medium | Incremental updates, embedded objects, links with indicators, repeated scan regions, a signature that could not be verified. |
| Low | Links, inconclusive OCR blocks, incomplete coverage, legacy digests. |
| Info | Parser diagnostics, encryption, trust not checked. |
| Confirmed | Checks that passed, such as a signature that covers the whole file. |

Click a priority tile to show only that priority. The filter field searches the titles and details.

## Analysis views {#views}

Each analysis has a page in the sidebar. A badge shows the number of points to examine, `OK` when there are none, `…` while the analysis waits or runs and `!` after a failure. A dash marks an analysis that does not apply to the open format.

- **PDF structure** lists indicators, revisions, objects, fonts and diagnostics. Select an item to display the object syntax in the detail pane.
- **Office inspection** lists macros, embedded objects and external references, with an explanation of each indicator.
- **OCR comparison** and **Scan inspection** show the page beside the findings. Use the wheel to zoom, drag to move and double-click to fit. Select a finding in the list or on the image to frame it. Use the page selector to analyze another page.
- **PDF signatures** summarizes each signature, then details its signers, changes after signing, timestamps and long-term validation evidence.

**Run again**, **Copy JSON summary** and **Report folder** act on the displayed analysis.

## Options and troubleshooting {#options}

**Settings** controls language, theme and text size, and stores the default analysis options: the Tesseract data folder and languages for OCR, PEM trust anchors for signatures and the historical LOTL signer digest for ASiC-E archives. English is the default and French is available immediately. Use **Application log** to inspect local errors. The build must include the relevant module and its dependencies. The original document remains available at its original location.

The command-line entry point is `app/tool.py` under the same private runtime. For an analysis run via the CLI, use the CyToolsCore `--export-dir` option to retain the job bundle outside its temporary session.

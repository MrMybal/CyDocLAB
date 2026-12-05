---
id: desktop
title: Desktop application
description: Open a file, review findings, configure OCR and save a report.
section: Start
parent: overview
order: 1
revision: 7
previous: overview
next: quickstart#first-review
kind: guide
---

Use this page as a reference to the desktop controls. For a guided first run, follow [your first investigation](doc:quickstart#first-review).

## Analyze a file {#run}

1. Open `CyDocLab.exe` under Windows or `CyDocLab.sh` in a Linux build. Keep `app/` and the private Python runtime with the launcher.
2. Drop a file into the window, click the drop zone or use **Open…** (`Ctrl+O`). The start page also lists recent documents.
3. Check the filename, format and SHA-256 on the **Overview**. CyDocLab selects analyses that apply to the format. With **Run automatically on open**, they start at once; otherwise review the selection and choose **Run analyses** (`F5`).
4. Watch the status bar as analyses run one after another. **Cancel** stops the queue; a cancellation during a native call takes effect when that call finishes.
5. Review the **Findings**. Select a row to open its analysis at the matching item.

Each CyToolsCore job imports a private copy of the input and keeps its JSON summary under the active data directory's `jobs/` folder. Portable builds normally use `data/jobs`. Installed builds use their user data directory; **Settings → Open the job folder** opens the actual location.

## Read the findings {#findings}

Priorities order the review. They are not verdicts.

| Priority | Examples |
| --- | --- |
| High | JavaScript or launch actions, macros, ActiveX controls, an invalid signature, forbidden changes after signing, text added over a scan. |
| Medium | Incremental updates, embedded objects, links with indicators, repeated scan regions, a signature that could not be verified. |
| Low | Links, inconclusive OCR blocks, incomplete coverage, legacy digests. |
| Info | Parser diagnostics, encryption, trust not checked. |
| Confirmed | Checks that passed, such as a signature covering the whole file. |

Click a priority tile to filter by that priority. The filter field searches titles and details. Clear both filters before concluding that no findings exist. Check the analysis status and coverage as well.

## Analysis views {#views}

Each analysis has a sidebar page. A badge shows the number of points to examine, `OK` when there are none, `…` while queued or running and `!` after a failure. A dash marks an analysis that does not apply to the current format. A module absent from the build cannot run.

- **PDF structure** lists indicators, revisions, objects, fonts and diagnostics. Select an item to inspect its syntax. See [PDF structure](doc:analysis#pdf).
- **Office inspection** lists macros, embedded objects and external references. Targets are inspected statically. See [Office](doc:analysis#office).
- **OCR comparison** and **Scan inspection** show the page beside the findings. Use the wheel to zoom, drag to move and double-click to fit. Select a finding in the list or image to frame it. Choose one page or **Every page** in the analysis options. See [the scan tutorial](doc:quickstart#scan-review).
- **PDF signatures** separates signers, signed coverage, changes, timestamps and long-term evidence. See [signature checks](doc:trust#signatures).

**Run again**, **Copy JSON summary** and **Report folder** act on the displayed analysis.

## Options and troubleshooting {#options}

**Settings** controls language, theme, text size and default analysis options. English is the default and French is available. Signature options accept PEM trust anchors; ASiC-E options accept an independently obtained historical LOTL signer fingerprint.

For OCR, set the Tesseract languages, for example `fra+eng`, and choose one source:

| Source | Configuration |
| --- | --- |
| Local language files | Select the directory containing the matching `fra.traineddata` and `eng.traineddata` files. |
| Shared CyModelHub models | Enable **Use CyModelHub for OCR**, then **Load CyModelHub catalog**. **Automatic by language** resolves each requested language; selecting an entry restricts resolution to that package. |

Shared models must be available and verified in CyModelHub, use format `traineddata`, and declare each language file at the package root. CyDocLab reads them at their shared locations. Prepare missing or ambiguous models in CyModelHub, or return to local files. See [OCR troubleshooting](doc:troubleshooting#ocr).

Use **Application log** for local errors and [troubleshooting](doc:troubleshooting) for symptom-based checks. The command-line entry point is `app/tool.py` under the same private runtime. A CLI analysis needs the CyToolsCore `--export-dir` option to retain its job bundle outside the temporary session.

## Keep notes and export {#reports}

On the **Overview**, fill in the case reference, analyst and notes. Notes are kept for that document and included in **Export report**. Save the HTML report to a chosen file after the analyses you need have finished.

The exported report contains the current results and available page illustrations. It does not run missing analyses. Keep the JSON summaries when you need their structured data, and record unresolved coverage or trust questions in your notes. If the displayed digest and an analysis digest disagree, reopen the document and rerun the affected analyses before exporting.

## Install and update {#updates}

Version 0.1.3 is available as a Windows x64 offline setup, Linux x64 .run or .deb, and complete portable ZIPs for both systems. Linux targets Ubuntu 24.04 (glibc 2.39+). A .deb installs the program system-wide; its settings and reports stay in each user's normal XDG data directory. It does not add a publisher APT repository.

The Windows setup and Linux .run propose CyDocLab as the final folder name, under the existing per-user parent. You can select another destination when you have write permission; Program Files is not required. The .deb uses its system package location. Changing a default does not move an installed copy. To change an installed location, close the app, back up its data outside the program folders, uninstall while retaining the data, then reinstall into an empty destination. Do not rename an installed folder or edit its registration; portable copies keep their separate supported move behavior.

**Settings → Check for updates** opens the CyInstaller engine belonging to this installation or portable folder. It prepares the files, asks the application to close normally, then applies and relaunches it. Notes are saved during a normal close. Keep the whole portable folder together, including data/ and _cyinstall/; move it only while the application and updater are closed.

This release uses explicit GitHub mode: the configured repository, HTTPS and SHA-256 digests protect delivery. It has no Ed25519 release signature. Online checks and downloads need GitHub release assets accessible without authentication. If access is restricted, use the downloaded offline installer or portable archive.

### Migrate an Ed25519 copy {#trust-migration}

The published 0.1.0 release and prepared 0.1.1 copies use Ed25519. Their trusted update policy rejects a switch to GitHub mode through an ordinary update. Do not delete their trust files or force a downgrade.

Close the old application and updater, and back up the real data directory outside both program folders. For an installed copy, uninstall the old program while retaining its data, then install 0.1.3 into an empty program directory. The per-user data paths are unchanged. For a portable copy, extract 0.1.3 into a new folder, then copy the backed-up data/ into that new copy after comparing existing files. Never copy the old _cyinstall/ or cached executables. Keep the old backup until the new application opens the same settings, notes and reports.

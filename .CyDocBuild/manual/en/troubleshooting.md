---
id: troubleshooting
title: Troubleshooting
description: Start from a symptom, check its cause and recognize recovery.
section: Help
order: 5
revision: 1
previous: trust#signatures
next:
kind: guide
---

Start with the exact error shown in the analysis or **Application log**. Record the file digest, selected analysis and relevant options so you can repeat the same check.

## The file does not open or its format is unknown {#input}

**Check:** confirm that the path is accessible and the selected file is the intended input. An extension alone does not establish a supported format. The library's default input limit is 128 MiB; a host can configure it differently.

**Remedy:** use an accessible copy of a supported document and read the parser diagnostic. A developer can review `InputLimits` deliberately for an oversized input. A malformed or password-protected file may need preparation in its originating application; retain the original and identify any derived copy separately.

**Success:** the **Overview** shows the expected format and SHA-256, and applicable analyses become available. See [opening a file](doc:desktop#run).

## An analysis is missing, waiting or failed {#analyses}

| Symptom | Check and remedy | Recognize recovery |
| --- | --- | --- |
| Not included in the build | Check the listed modules and their native dependencies. Use a build containing the required module. | The analysis is available for a compatible format. |
| Dash beside an analysis | Check whether it applies to the current file format. | A compatible document offers the expected check. |
| Queued or running | Inspect the status bar. Jobs run sequentially; cancellation waits for the current native call to finish. | The queue finishes or reports cancellation. |
| Failure badge `!` | Open the analysis error and **Application log**; correct the reported dependency, input or option problem, then rerun. | The analysis finishes with a report and explicit coverage. |

## OCR cannot load its languages or gives inconclusive results {#ocr}

**Check:** compare the requested language names, such as `fra+eng`, with the language files. In local mode, the selected folder must contain those `.traineddata` files.

In CyModelHub mode, the package must use format `traineddata`, declare the expected language files at its root and pass availability verification. **Automatic by language** may resolve languages from separate directories; a selected catalog entry restricts resolution to that package.

**Remedy:** correct the local path or language selection. For shared models, prepare or verify the package in CyModelHub, select an unambiguous entry and reload the catalog. If the service is unavailable, install or start CyModelHub; a custom service location can be supplied with `CYMODELHUB_SERVICE` before launching CyDocLab. Local language files remain an alternative.

**Success:** OCR finishes using the requested languages. Then inspect confidence and scan coverage; successfully loading a model does not make every block conclusive. Follow the [scan tutorial](doc:quickstart#scan-review).

## Findings seem to be missing or the preview is empty {#findings}

**Check:** clear the priority tile and text filter. Verify that the analysis actually ran on the desired page, or enable **Every page**. Read coverage and parser diagnostics. A missing preview may reflect unavailable rendering support or a page without a usable isolated scan.

**Remedy:** select the intended page and rerun the appropriate available analysis. A failed or incomplete check needs its own explanation even when the findings list is empty.

**Success:** the report states what was examined, and selecting an available finding locates its evidence. See [analysis views](doc:desktop#views).

## A signature or archive remains indeterminate {#trust}

**Check:** identify which result is unresolved: integrity, certificate trust, signed coverage, later changes, timestamp trust or revocation. Check PEM anchors and the independently obtained historical LOTL fingerprint where applicable.

**Remedy:** supply the required independent evidence through the available options or library API. A current revocation endpoint may not provide evidence for an old timestamp; preserve the unresolved result if suitable evidence is unavailable.

**Success:** the relevant check has a supported outcome and documented coverage. An integrity success alone does not resolve trust. See [signatures and historical trust](doc:trust).

## The report or data is not where expected {#reports}

**Check:** use **Report folder** for the displayed analysis and **Settings → Open the job folder** for the active data directory. Installed builds use user data storage; portable builds normally use a nearby `data/` folder.

**Remedy:** wait for the needed analyses, add your notes and use **Export report** again to an accessible destination. For CLI jobs, request `--export-dir` to retain their bundle. If the file digest changed, reopen and rerun affected analyses before relying on the export.

**Success:** the saved HTML report opens and contains the intended current results and notes. See [notes and reports](doc:desktop#reports).

## The offline manual does not open correctly {#manual}

**Check:** keep `Documentation.html`, `DocAI.md` and the full `DocData/` folder together in `Documentation/`. The application's **Manual** entry opens that HTML file.

**Remedy:** restore the complete documentation directory from the same distribution. Open `Documentation.html` directly in a browser. If manual search returns too little, clear its content and language filters.

**Success:** you can open a page, follow a section link, switch between English and French, search and read the analysis map without a server.

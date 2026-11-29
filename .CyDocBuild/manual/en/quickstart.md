---
id: quickstart
title: Your first investigation
description: Review a PDF step by step, then examine a scanned page.
section: Start
parent: desktop
order: 2
revision: 1
previous: desktop#run
next: analysis#review-map
kind: guide
---

## Review a PDF {#first-review}

**Goal:** identify a PDF, examine one finding and save a report that states what was checked.

**Before you start:** use a complete desktop build and a PDF whose origin and expected contents you know. The PDF structure analysis needs the core; OCR, rendering and signatures require their optional modules. A first run does not require configuring every optional module.

```steps
{"items":[{"title":"Open and identify the PDF","body":"Start CyDocLab and use **Open…** (Ctrl+O). On the **Overview**, compare the name, format and SHA-256 with the file you intended to review.","result":"The document is identified as PDF and its digest is visible.","troubleshooting":"If identification fails, read the message and follow [file and format checks](doc:troubleshooting#input)."},{"title":"Run the applicable checks","body":"If automatic analysis has not started, select the available checks you need and choose **Run analyses** (F5). Wait for the queue to finish.","result":"Each selected analysis finishes or shows an explicit error. The status bar returns to an idle state.","troubleshooting":"A missing module and a failed analysis need different remedies; see [analysis availability](doc:troubleshooting#analyses)."},{"title":"Examine a finding","body":"Clear the priority and text filters. Select a finding to open its detail view. For a structure finding, inspect its object and revision; for another type, use the matching [analysis guide](doc:analysis#review-map).","result":"You can identify the finding's location, its explanation and the relevant coverage or diagnostics. If there are no findings, inspect coverage and diagnostics anyway.","troubleshooting":"An empty list alone does not establish complete coverage; see [missing findings](doc:troubleshooting#findings)."},{"title":"Record the scope and save","body":"Return to the **Overview**. Add a case reference and notes describing the checks performed and remaining questions. Choose **Export report** and a destination HTML file.","result":"The saved report contains the current findings and your notes. Keep it with the original file's recorded digest.","troubleshooting":"If the report lacks a result, complete the analysis and export again. See [reports and data](doc:troubleshooting#reports)."}]}
```

A PDF with no indicators can still have incomplete revision recovery or other diagnostics. Read [how to interpret findings](doc:overview#interpretation) before writing a conclusion.

## Examine a scanned page {#scan-review}

**Goal:** locate a text discrepancy and judge whether the scan coverage supports it.

**Before you start:** use a PDF containing a scanned page and a build with OCR and the required rendering support. Configure the actual page languages and their language files in [OCR options](doc:desktop#options).

```steps
{"items":[{"title":"Choose the page and language data","body":"Open **OCR comparison**. Choose the page to inspect, or **Every page** for a broader run. Set languages such as fra+eng using local language files or verified CyModelHub models.","result":"The options refer to the intended page range and available language files.","troubleshooting":"If the model cannot be opened, follow [OCR model checks](doc:troubleshooting#ocr)."},{"title":"Run and locate the evidence","body":"Run the analysis. Select a reported block in the list or on the page preview. Zoom with the wheel, drag to move and double-click to fit.","result":"The selected block is framed on the corresponding raster. Compare the original PDF text, isolated scan OCR and rendered-page OCR where available.","troubleshooting":"If there is no usable scan or preview, inspect the coverage and diagnostics; do not treat the missing view as a clean result."},{"title":"Qualify the discrepancy","body":"Compare confidence, location and the visible page. A hidden OCR layer or recognition error can explain a difference. Add a note stating what you observed and what remains uncertain.","result":"Your conclusion refers to the specific page, block and coverage, rather than treating an OCR suggestion as proof of alteration."}]}
```

For repeated ink regions or local noise changes, continue with [visual scan analysis](doc:analysis#scans). For a signed PDF, examine [integrity and trust separately](doc:trust#signatures).

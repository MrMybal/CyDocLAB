---
id: analysis
title: Structure, text and scan analysis
description: Choose the next check and understand its evidence and coverage.
section: Analyze
order: 3
revision: 2
previous: quickstart#first-review
next: trust#signatures
kind: guide
---

## Choose the next check {#review-map}

Start from the question you need to answer. PDF structure, OCR, visual analysis and signatures describe different aspects of the same file; Office inspection applies to supported Office containers.

The map links to the relevant explanations. Scroll normally to continue reading. Use **Explore graph** to pan and zoom; **Text view: nodes and connections** lists the same nodes and links without manipulating the canvas.

```graph
{"id":"review-map","title":"Choose a document check","controls":"minimal","nodes":[{"id":"question","title":"Review question","description":"Choose the aspect to examine; each check has its own coverage.","x":0,"y":120,"outputs":[{"id":"structure","label":"Structure","type":"exec"},{"id":"text","label":"Text / scan","type":"exec"},{"id":"signature","label":"Signature","type":"exec"},{"id":"office","label":"Office","type":"exec"}]},{"id":"pdf","title":"PDF structure","description":"Revisions, objects, fonts and static actions.","x":370,"y":0,"inputs":[{"id":"in","label":"Check","type":"exec"}],"link":"doc:analysis#pdf"},{"id":"scans","title":"Text and scans","description":"OCR differences, scan coverage and visual leads.","x":370,"y":110,"inputs":[{"id":"in","label":"Check","type":"exec"}],"link":"doc:analysis#scans"},{"id":"trust","title":"Signatures and trust","description":"Integrity, trust, signed scope and later changes.","x":370,"y":220,"inputs":[{"id":"in","label":"Check","type":"exec"}],"link":"doc:trust#signatures"},{"id":"office","title":"Office inspection","description":"Macros, embedded objects and external references.","x":370,"y":330,"inputs":[{"id":"in","label":"Check","type":"exec"}],"link":"doc:analysis#office"}],"links":[{"from":["question","structure"],"to":["pdf","in"]},{"from":["question","text"],"to":["scans","in"]},{"from":["question","signature"],"to":["trust","in"]},{"from":["question","office"],"to":["office","in"]}]}
```

Direct links: [PDF structure](doc:analysis#pdf) · [Text and scans](doc:analysis#scans) · [Signatures](doc:trust#signatures) · [Office](doc:analysis#office).

## PDF structure {#pdf}

The structure analysis inventories revisions, cross-reference entries, page font resources, signature dictionaries and static actions.

1. Open **Revisions** to see which objects appeared, moved or disappeared. The history runs from the oldest recovered revision to the latest.
2. Select an object to inspect its syntax. **Objects** shows the latest cross-reference view; the inspector can show an earlier revision when its boundary is recoverable.
3. Read **Indicators** for evidence such as JavaScript, launch actions and external targets. Inspect the object path and target with the document.
4. Check completeness flags and parser diagnostics before deciding how much of the file was examined.

An object marked as replaced can have unchanged content at a different offset. An incremental update alone does not establish a suspicious modification.

When rendering support is available, the desktop can compare recovered PDF revisions visually. Select the revisions and page, then inspect the side-by-side or difference view. A page-size mismatch requires side-by-side review. The comparison shows rendered changes on that page; use object details to understand their cause.

## Office {#office}

The Office module reads supported Open XML and compound-file structures. It inventories VBA projects, Excel 4.0 macro artifacts, embedded objects and external references.

Open a macro, embedded-object or reference finding and review its location, relationship type, target and signals. Targets are inert text and the inspection is static: it does not execute macros or visit external links. An inventory of a VBA project does not by itself explain everything that its code could do.

If the format is unsupported or an analysis fails, read the diagnostic. See [file and format checks](doc:troubleshooting#input).

## OCR and visual analysis {#scans}

OCR compares original PDF text with OCR of the isolated scan and the rendered page. Select a block to locate the evidence in the preview and compare the available text sources. Check scan coverage and confidence before interpreting a proposed addition or replacement.

Visual analysis locates similar ink regions and local discontinuities in noise or the block grid. Select a region, compare it with its surroundings and inspect the diagnostic context. Similar shapes or pixel statistics are leads that require an explanation.

A hidden OCR layer, low-quality scan or recognition error can explain differences. A page with no usable isolated scan has different coverage from a fully compared page. Follow the [scan tutorial](doc:quickstart#scan-review) for a practical sequence, or [OCR troubleshooting](doc:troubleshooting#ocr) for language and model errors.

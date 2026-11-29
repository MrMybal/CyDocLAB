---
id: overview
title: CyDocLab manual
description: Choose a workflow for reviewing PDF, Office and scanned documents.
section: Start
order: 0
revision: 4
previous:
next: desktop#run
kind: guide
---

CyDocLab helps you review a document's structure, text, scanned pages and digital signatures. It produces findings with locations and diagnostics so you can compare them with the original file.

The application is in development at version 0.1.2. The offline manual uses the CyDoc 0.2.0 reader; these are separate versions.

## Pick an entry point {#entry-points}

| Entry point | Use | Start here |
| --- | --- | --- |
| Desktop application | Open a file, run the available analyses and review or export findings. | [Desktop guide](doc:desktop#run), then [first investigation](doc:quickstart#first-review). |
| C++20 core | Analyze original bytes and consume typed reports in your own application. | [C++ integration](doc:integration#core). |
| CyUI panels | Display reports in your existing Dear ImGui context. | [Panel integration](doc:integration#ui). |

Already have a question about a result? Read [structure, Office and scan analysis](doc:analysis), [signatures and historical trust](doc:trust), or [troubleshooting](doc:troubleshooting).

## From a file to a review {#workflow}

The desktop imports a private copy into each analysis job. It identifies the document and computes its SHA-256, then runs the analyses that apply to the format and are included in your build.

```diagram
{"type":"flow","title":"Document review workflow","description":"Identify the file, run applicable analyses, then review their evidence and coverage before writing a conclusion.","nodes":[{"id":"document","label":"File and SHA-256","x":20,"y":20},{"id":"analysis","label":"Applicable analyses","x":300,"y":20},{"id":"review","label":"Findings and coverage","x":580,"y":20}],"edges":[{"from":"document","to":"analysis"},{"from":"analysis","to":"review"}]}
```

Use the [first investigation tutorial](doc:quickstart#first-review) to follow this workflow, or the [analysis map](doc:analysis#review-map) to choose what to examine next.

## Interpret findings in context {#interpretation}

The core opens documents read-only and computes a SHA-256 digest for the analyzed bytes. An annotation, incremental update, hidden OCR layer or repeated scan region can have a legitimate explanation. Review each finding's location, coverage and diagnostics with the original document.

A priority tells you what to examine first. A successful check applies to its stated scope; an incomplete search or an indeterminate validation leaves that question open. See [finding priorities](doc:desktop#findings) and [signature checks](doc:trust#signatures).

## Find your way around the manual {#navigation}

Search from the header or press `Ctrl+K`. Results can lead directly to a matching section. If results seem incomplete, clear the content and code-language filters. Use the page outline for sections, the breadcrumb to return to a parent topic, and the previous/next links for the suggested reading path.

Switch between English and French with the language selector; page and section addresses stay the same. Diagrams have a text explanation and an enlargement button. The analysis graph also has a text view with direct links. Reading mode hides the desktop navigation; use its toggle again or the compact menu to return to the tree.

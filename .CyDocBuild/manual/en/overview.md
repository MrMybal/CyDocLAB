---
id: overview
title: CyDocLab manual
description: Inspect PDF, Office and scanned documents.
section: Start
order: 0
revision: 1
---

CyDocLab is a C++20 document forensics toolkit for technical investigations and document review. It inventories document structures, exposes visual and text discrepancies, and reports evidence used to validate signatures.

## Pick an entry point {#entry-points}

| Entry point | Use |
| --- | --- |
| C++20 core | Analyze original bytes and consume typed reports in your own application. |
| CyUI panels | Display existing reports in your Dear ImGui context. |
| Desktop application | Open a document, run a CyToolsCore job and inspect the results. |

Read the [desktop guide](doc:desktop), [analysis guide](doc:analysis) or [C++ integration guide](doc:integration). See also [signatures and historical trust](doc:trust).

## Interpret findings in context {#interpretation}

The core opens documents read-only and computes a SHA-256 digest for the analyzed bytes. An annotation, incremental update, hidden OCR layer or repeated scan region can have a legitimate explanation. Review the reported location and coverage with the original document. An incomplete search or an indeterminate validation leaves the corresponding question open.

---
id: analysis
title: Structure, text and scan analysis
description: Find PDF structure, Office references and differences in scans.
section: Analyze
order: 2
revision: 1
---

## PDF structure {#pdf}

The structure analysis inventories revisions, cross-reference entries, page font resources, signature dictionaries and static actions. Start with **Revisions** to see which objects appeared, moved or disappeared. **Objects** exposes the latest cross-reference view. The object inspector can show an earlier revision when its boundary is recoverable. **Indicators** lists evidence such as JavaScript, launch actions and external targets.

An object marked as replaced can have the same content at a different offset. The report's completeness flags describe which portions were examined.

## Office {#office}

The Office module reads supported Open XML and compound-file structures. It inventories VBA projects, Excel 4.0 macro artifacts, embedded objects and external references. Review the relationship type, location and signals alongside each target. The targets are inert text and the inspection is static.

## OCR and visual analysis {#scans}

OCR compares original PDF text with the OCR of the isolated scan and the rendered page. Check the scan coverage and confidence before interpreting a proposed addition or replacement. Visual analysis locates similar ink regions and local discontinuities in noise or the block grid. Use the available raster preview to locate selected evidence. Similar shape or pixel statistics are forensic leads that need context.

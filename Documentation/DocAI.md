# Documentation integration notes for coding assistants

This file is for assistants working on the application's documentation. The human manual opens through Documentation.html. Do not import this file into its content, navigation or search index.

```json
{
  "application": "CyDocLab",
  "version": "0.1.3",
  "entry": "Documentation.html",
  "manifest": "DocData/manifest.json",
  "defaultLocale": "en",
  "publishedLocales": [
    "en",
    "fr"
  ],
  "modules": [
    "graph"
  ]
}
```

## Human reader first

Write the manual for people using the application: clear tasks, useful examples, readable media captions and accessible controls. Preserve the application's own terminology and logo. Show complete labels in tooltips when space requires truncation.

Keep documentation build instructions, AI instructions, migration inventories, audit results and verification history outside the human manual. Store assistant guidance in this DocAI.md sidecar, and keep private working records in the source repository. Mark existing internal Markdown with audience: internal or audience: ai to exclude it from an export.

## Languages

English is the source/default language; a complete French translation is mandatory. Keep the same page IDs and explicit anchors across translations. Translate prose, titles, descriptions, captions, annotations and media explanations; code and API identifiers retain their proper spelling. Do not copy original-language prose into another locale, use placeholders, or declare a partially translated manual complete.

The build fails before publishing when English or French has missing/empty pages or explicitly outdated sourceRevision values. Additional incomplete locales are withheld. This structural check cannot judge translation quality: read the translations before publishing. Do not restore a mixed-language fallback banner or expose incomplete languages in the selector.

## Files and integration

Ship Documentation.html, this DocAI.md, and the complete DocData directory together. The HTML is the reader itself; all runtime scripts, media, styles, notices, manifests and optional version exports are inside DocData. Open the HTML through file:// with no web server, runtime CDN or remote font.

Source Markdown, asset inputs, tooling and the build configuration belong in App/.CyDocBuild/. The CLI looks for .CyDocBuild/cydoc.config.json by default; its output is the sibling App/Documentation/. Edit those inputs and rebuild. Do not edit generated data.js or manifest.json by hand. Authored media and logos use logical assets/ paths; do not prepend DocData in the source content. Custom readers use context.assetUrl for display and retain logical paths for binary providers and annotation identities.

Review documentation against the application's current UI, behavior and public APIs, then correct obsolete descriptions. Organize topics and subpages as a tree. Public function APIs, signatures, includes, imports and modules may be documented; never publish raw source listings or implementation bodies. apiIndex creates API-only references; the legacy sourceIndex option does not restore source browsing. Keep source trees outside the manual's assets.

Select only useful optional modules. A gallery also needs each item's reader; only mesh requires Three.js. Keep image enlargement inside the documentation window and preserve keyboard, touch and Escape controls.

Use Documentation.html#/LOCALE/PAGE/ANCHOR for contextual help, with correctly encoded stable IDs. Preserve existing deep links or add validated aliases. Legacy index.html files may remain solely as compatibility redirects. Test the exported manual and the application's help entry on the target platform; report only checks actually performed.

## CyDocLab MCP agent guide

The optional native MCP integration uses CyMCPSDK 0.8.0. Search categories with
cy_tools_search({view:"categories"}), search within a category, load the selected
schema with cy_tools_describe and execute through cy_tools_call. All host
operations remain discoverable; their original policies and schemas apply.

Core snapshot operations: document.list, document.info, pdf.inspect,
pdf.read_object, metadata.inspect and metadata.parse_time. Obtain opaque document
IDs from document.list. Only explicitly imported documents owned by the current
principal are visible. The CyToolsCore analyze CLI retains its other analysis
modes and job lifecycle. Native parsers finish their current call before release.

Use grep:{text,ignore_case?,limit?,context_lines?} on cy_tools_call to filter
natively before transmission. Continue with cy_resources_grep using resource.uri,
all the same options and nextCursor. Never replay a command to read another page.
Follow resource manifests/chunks. Results are private, bounded and temporary.

The distributed server enables Code Mode and its documentation index by default.
--no-code-mode and --no-documentation retain explicit fallback modes. If
cy_tools_execute is exposed, pass
an async JavaScript function body that calls the API and returns only useful
fields. The interpreter is inside the application; there is no Node.js, shell,
filesystem or network API. A script failure never replays or rolls back actions.
Without Code Mode, use the five discovery/call/resource tools normally.

Optional cy_tools_search({view:"documentation"}) lists AI/app links. An index link
does not download documents. Only readable:true entries have authorized resource
callbacks; read them with cy_resources_read. The full CyDoc manual manifest can
be explicitly exposed as cydoclab://docs/manual-data (or a configured URI), with
localized HTML for every page. The CyDoc reader link remains available separately.

For developer configuration, read docs/MCP.md in the source checkout. CLI clients
without dynamic tools use their native MCP connection. Traces use an application-
owned shared CyInsightLib 0.1.1 session and static labels, excluding arguments,
scripts, links and result contents.

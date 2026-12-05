# CyMCPSDK 0.8.0

CyDocLab's Python CLI and desktop use CyToolsCore. Their `analyze` operation, optional analysis modes, job permissions, schemas and cancellation behavior are preserved. The optional `CyDocLab::mcp` C++ target adds discovery, native result grep and embedded Code Mode. Its snapshot adapter covers the C++ core; hosts may also wrap their entire existing registry without changing any operation. The optional `cydoclab_mcp_server` provides native MCP over stdio on Windows/Linux.

## Build and configuration

Use CMake 3.24+, C++20 and qpdf 12+. Supply an installed **CyMCPSDK 0.8.0** package in `CMAKE_PREFIX_PATH`, or select a checkout of [upstream v0.8.0](https://github.com/MrMybal/CyMCPSDK/tree/ba03f643fd8173f9aae4e0b1b0e9c313300fe3a5):

```sh
cmake -S . -B build/mcp -DCYDOCLAB_BUILD_MCP_SERVER=ON \
  -DCYDOCLAB_CYMCP_SOURCE_DIR=/sources/CyMCPSDK \
  -DCYMCP_BUILD_CODE_MODE=ON
cmake --build build/mcp --config Release --parallel
ctest --test-dir build/mcp -C Release --output-on-failure --parallel 8
```

Repeat in a separate directory with `CYMCP_BUILD_CODE_MODE=OFF`. A Code Mode build also supports the five-tool runtime mode; requesting Code Mode from a build without it returns `Unsupported`.

| CMake setting | Default | Effect |
| --- | --- | --- |
| `CYDOCLAB_WITH_MCP` | OFF | Build/install `CyDocLab::mcp`. No dependency is added to the default core build. |
| `CYDOCLAB_BUILD_MCP_SERVER` | OFF | Enable the adapter and the desktop stdio server. |
| `CYDOCLAB_CYMCP_SOURCE_DIR` | empty | Explicit SDK checkout; otherwise require its installed 0.8.0 package. |
| `CYMCP_BUILD_CODE_MODE` | ON | Link `CyMCP::CodeMode`; runtime activation defaults to ON in the native server and remains explicitly configurable. |
| `CYMCP_QUICKJS_SOURCE_DIR` | empty | Offline QuickJS-NG 0.18.0 source override; otherwise the SDK fetches its pinned revision. |
| `CYMCP_ENABLE_INSIGHT` | OFF | Instrument adapter and SDK using the shared CyInsightLib runtime. |
| `CYMCP_INSIGHT_FETCH` | ON in SDK | Fetch pinned CyInsightLib 0.1.1 if no shared target/package is supplied. |

Code Mode statically embeds QuickJS-NG and needs a C11 compiler. For Android, enable only `CYDOCLAB_WITH_MCP`, supply qpdf and SDK dependencies built for Android, and use NDK 26+ for Code Mode. Discovery, resources, grep and Code Mode require no process transport. The stdio server and Python/SDL desktop remain desktop components. Parent-supplied CyMCP targets must be version 0.8.0 and match the requested configuration.

## Host API, policies and ownership

```cpp
#include <cydoclab/mcp.hpp>

auto operations = std::make_shared<cymcp::Registry>(host_operation_policy);
auto resources = std::make_shared<cymcp::ResourceRegistry>(host_resource_policy);
cydoclab::McpDocuments documents;
auto id = documents.add(authorized_snapshot, principal);
documents.register_tools(*operations);
// Add other real application operations with their original schemas/policies.
cydoclab::McpOptions options;
options.code_mode = false;
cydoclab::McpIntegration integration(operations, resources, options);
// provider.tools = integration.tools(); // supported dynamic-tool connections
// McpServerOptions.resources = integration.resources(); // native MCP transport
```

`McpIntegration` always wraps the **entire** registry in `ToolGateway` or `CodeModeGateway`. It does not replace the host's policy or alter schemas, annotations, cancellation or context. Full descriptions remain searchable; full schemas are loaded only with `cy_tools_describe`. Categories use the prefix before the first dot.

| Category | Count | Included core operations |
| --- | --- | --- |
| `document` | 2 | `document.list`, `document.info`: owner-scoped names, formats, sizes, digests and opaque IDs. |
| `pdf` | 2 | `pdf.inspect`, `pdf.read_object`: structure, static indicators, revisions, warnings/findings and historical object syntax. |
| `metadata` | 2 | `metadata.inspect`, `metadata.parse_time`: image/PDF properties, history, findings and date parsing. |

The host imports immutable snapshots after its normal authorization flow. No operation accepts a filesystem path. The default total document quota is 128 MiB / 128 documents. Host removal prevents new lookups; in-flight calls retain their snapshot until completion. Cancellation is checked before and after synchronous analysis; native parsers, like the existing desktop, finish their current call before resources are released. Request identity, principal, cancellation and transport scope propagate through the SDK. Office/OCR/visual/signature/archive operations remain available through the existing CyToolsCore interface; this core adapter does not weaken their path/model/trust policies.

## CLI connection

```sh
cydoclab_mcp_server --input /private/invoice.pdf --documentation-root /app/Documentation
# When compiled with Code Mode:
cydoclab_mcp_server --input /private/invoice.pdf --documentation-root /app/Documentation --code-mode
```

Configure the executable and structured arguments as a **stdio MCP server** in the agent's native MCP settings. The launching user explicitly selects imported files. Each child belongs to its local principal and exposes no network listener. Standard output contains MCP frames only. Repeat `--input` to import multiple files; omit it for an empty document list.

Codex `app-server` and compatible API providers may accept `integration.tools()` as dynamic tools. CLI adapters without dynamic tool support, including `codex-exec`, Claude Code and ACP agents, use native MCP. There is no automatic route substitution after `Unsupported`. JavaScript executes inside CyDocLab; Code Mode starts no Node.js, shell, JavaScript service or helper process.

## Discovery, grep and Code Mode

```json
{"name":"cy_tools_search","arguments":{"view":"categories"}}
{"name":"cy_tools_search","arguments":{"category":"pdf","query":"historical"}}
{"name":"cy_tools_describe","arguments":{"name":"pdf.read_object"}}
{"name":"cy_tools_call","arguments":{"name":"document.list","arguments":{}}}
```

Use the returned document ID for further calls. Follow `nextCursor` with identical view/category/query filters. Category counts cover every registered operation; execution still requires the original policy.

```json
{"name":"cy_tools_call","arguments":{"name":"pdf.inspect","arguments":{"document":"RETURNED_ID"},"grep":{"text":"javascript","ignore_case":true,"limit":10,"context_lines":1}}}
```

This operation runs once. Keep `resource.uri` and continue with `cy_resources_grep`, copying every grep option plus `uri` and `cursor:nextCursor`. Do not reexecute the command to obtain another page. Grep is literal and native, with ASCII case folding, bounded context and pagination; it requires no executable. Owner checks, `resources.read`, quotas and TTL remain enforced. `ResultFilterFailed` means the command already finished; never retry a mutation to recover a missing result.

Construct the **shared** `ResourceRegistry` with explicit `ResourceOptions` to change retention: defaults are 64 MiB retained bytes, 128 results, five-minute TTL and 32 KiB chunks. Grep cursors expire after 60 seconds. Disk spooling remains opt-in.

With Code Mode enabled at build and runtime, pass this function body as `cy_tools_execute({code: ...})`:

```js
const docs = await tools.call('document.list', {});
const id = docs.documents[0].id;
const report = await tools.call('pdf.inspect', {document: id});
const info = await tools.call('document.info', {document: id});
return {sha256: info.sha256, findings: report.findings};
```

Only the selected return value and completed call count leave the VM. Native grep is also available in the third `tools.call` argument; `resources.grep` continues its retained result. `McpOptions::execution` exposes SDK limits: 64 MiB VM memory, 256 KiB stack, five seconds active CPU/bridge budget, 1 MiB source, 16 MiB per JSON transfer and one worker by default. Raise `workers` only for concurrency-safe handlers. Timeouts, script/filter failures and cancellation never replay or roll back completed operations. See [the review example](../examples/mcp-review.js).

## Documentation on demand

The shipped server enables Code Mode (when compiled) and automatically discovers its bundled documentation index. Use `--no-code-mode` and `--no-documentation` to disable them. Document bodies remain unloaded until requested. `--documentation-root` selects the AI guide, the complete CyDoc reader link and the bilingual full manual manifest. Only the guide and manifest are explicitly registered readable resources. Their bodies are loaded on first authorized read, bounded (4 MiB by default) and frozen for subsequent chunks. Only filesystem metadata is inspected during registration.

`--config examples/mcp-config.json` supports `code_mode`, `page_size`, `inline_bytes` and an optional `documentation` array. Files are relative to the config. Each link has `id`, `title`, `uri`, optional `kind` (`ai`/`app`), free-form `format`, `mime_type`, `description`, `language`, `version`. Optional `resource_file` explicitly registers a host-selected local **text** resource for that exact URI. The SDK validates metadata. Formats include `markdown`, `cydoc`, `html`, `pdf`, `openapi` and custom labels. Keep binary PDFs as reader links or use a host-provided binary `Resource`; the text helper performs no conversion.

```json
{"name":"cy_tools_search","arguments":{"view":"documentation","kind":"ai"}}
{"name":"cy_resources_read","arguments":{"uri":"cydoclab://docs/ai"}}
```

An index link alone downloads nothing and grants no filesystem/network access. `readable` means an authorized registered resource exists. Follow manifests and chunk links for large bodies. `--documentation-root` provides the local CyDoc reader URL; the JSON example exposes readable content without assuming an installation path. In C++, set `options.gateway.documentation` and register the necessary `Resource` callbacks in the same registry. No link values or bodies enter bootstrap schemas.

## CyInsight and checks

CyMCPSDK 0.8.0 requires the pinned **CyInsightLib 0.1.1 shared runtime** for tracing. Supply its installed package or `FETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB`; `CYMCP_INSIGHT_FETCH=OFF` prevents network fallback. The SDK verifies that the target is shared and exposes its headers. Rebuild all components with the same ABI and tracing mode. Distribute the shared runtime and its MIT notice, plus the QuickJS-NG MIT notice for Code Mode builds.

An installed SDK retains its own tracing mode (`CyMCPSDK_INSIGHT_ENABLED`); disabling a source-build option cannot remove instrumentation from precompiled libraries. The stdio application owns one `cyi::Session`, activated only by `CYDOCLAB_TRACE_FILE`. All adapter and SDK scopes use static labels. Arguments, scripts, document URLs, result contents and dynamic errors are excluded from captures. The session outlives the server, snapshots and VM workers. Embedders own their session; the adapter never starts/stops a capture or writes a trace file.

CTest covers discovery/schema/categories, paginated native grep with invocation counting, optional documentation/formats, policies/ownership, cancellation, real PDF calls, concurrent calls/VMs, native stdio and trace privacy. Code Mode builds exercise both runtime modes. Run CTest serially and with `--parallel 8` in both builds. Python is a development-time dependency for the stdio test only. Run Gitleaks on history and an exported source tree including new files, with redaction enabled. Report only platform checks actually executed.

## Français

`CYDOCLAB_WITH_MCP` ajoute une passerelle C++ CyMCPSDK 0.8.0 ; `CYDOCLAB_BUILD_MCP_SERVER` ajoute le serveur MCP natif sur stdio pour Windows/Linux. L’adaptateur du cœur expose six fonctions, classées dans `document`, `pdf` et `metadata`, sur des instantanés importés explicitement et appartenant à un principal. La CLI CyToolsCore conserve ses analyses optionnelles, schémas et permissions. L’hôte peut envelopper son registre complet sans en supprimer de fonctions.

Les binaires distribués activent Code Mode par défaut. `CYMCP_BUILD_CODE_MODE=ON` le compile ; `--no-code-mode` conserve les cinq outils sans exécution JavaScript. Le moteur JavaScript est embarqué dans l’application ; aucun Node.js, shell ou processus auxiliaire n’exécute les scripts. Les CLI sans outils dynamiques utilisent leur connexion MCP native.

Découvrir avec `view:"categories"`, rechercher par `category`, charger le schéma par `cy_tools_describe` et appeler par `cy_tools_call`. Ajouter `grep` pour filtrer nativement avant transmission. Continuer avec `cy_resources_grep`, le `resource.uri` conservé, les mêmes options et `nextCursor`, sans relancer l’analyse.

L’index documentaire embarqué est activé par défaut dans le serveur livré, sans lire les documents. `--no-documentation` le désactive. `--documentation-root` sélectionne le guide IA et le manuel CyDoc, et expose explicitement le guide et le manifeste bilingue en ressources lisibles à la demande. `--config` permet d’ajouter des liens de tout format documenté ; `resource_file` autorise séparément la lecture d’un texte choisi par l’hôte. L’index ne télécharge aucun document. Le premier accès autorisé fige un instantané borné.

`CYMCP_ENABLE_INSIGHT=ON` utilise un seul runtime partagé CyInsightLib 0.1.1. L’application possède la session et `CYDOCLAB_TRACE_FILE` active la capture. Les noms sont statiques ; paramètres, scripts, liens et résultats en sont exclus. L’adaptateur s’embarque sur Android sans le serveur stdio ; qpdf et les dépendances doivent être fournis pour la cible. Les commandes ci-dessus vérifient les deux modes et les tests en parallèle ; une compilation desktop ne constitue pas une preuve d’exécution Android.

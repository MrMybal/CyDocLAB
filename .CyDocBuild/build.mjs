import { execFileSync } from 'node:child_process';
import { copyFile, readFile, writeFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';

const workspace = fileURLToPath(new URL('.', import.meta.url));
const mode = process.argv[2] || 'build';
if (!['build', 'check'].includes(mode)) throw new Error('Expected build or check');
execFileSync(process.execPath, [
  fileURLToPath(new URL('node_modules/cydoc/tools/cli.mjs', import.meta.url)),
  mode, 'cydoc.config.json'
], { cwd: workspace, stdio: 'inherit' });

// Keep the original reader shell and local classic-script bootstrap. Customize
// only host-owned shell metadata; page content always comes from the compiler.
const entry = new URL('../Documentation/Documentation.html', import.meta.url);
let html = await readFile(entry, 'utf8');
html = html.replace('<html lang="fr">', '<html lang="en">')
  .replace(/<meta name="description" content="[^"]*">/, '<meta name="description" content="CyDocLab — PDF, Office, scan and signature review.">')
  .replace(/<title>[^<]*<\/title>/, '<title>CyDocLab — Manual</title>')
  .replace(/<noscript>[\s\S]*?<\/noscript>/, '<noscript>Enable JavaScript to read the manual. Activez JavaScript pour lire le manuel.</noscript>');
await writeFile(entry, html);
await copyFile(new URL('vendor/CyDoc-LICENSE.txt', import.meta.url),
  new URL('../Documentation/DocData/CyDoc-LICENSE.txt', import.meta.url));
const provenance = JSON.parse(await readFile(new URL('vendor/cydoc-source.json', import.meta.url), 'utf8'));
await writeFile(new URL('../Documentation/DocData/cydoc-version.json', import.meta.url),
  JSON.stringify(provenance, null, 2) + '\n');

// Host-owned assistant guidance stays outside the human manual/search index.
const aiFile = new URL('../Documentation/DocAI.md', import.meta.url);
const marker = '\n## CyDocLab MCP agent guide\n';
const ai = (await readFile(aiFile, 'utf8')).split(marker)[0];
await writeFile(aiFile, ai + marker + `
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
`);

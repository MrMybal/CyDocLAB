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

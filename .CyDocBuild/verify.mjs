import assert from 'node:assert/strict';
import { readFile, access } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { createDocumentation, createLink, parseLink, hasAnchor } from 'cydoc';

const read = async path => readFile(new URL(path, import.meta.url), 'utf8');
const manifest = JSON.parse(await read('../Documentation/DocData/manifest.json'));
const docs = createDocumentation(manifest);
assert.equal(manifest.version, JSON.parse(await read('../app/CyTool.json')).version); // Host version, independent of CyDoc.
assert.deepEqual(docs.availableLocales().map(locale => locale.code), ['en', 'fr']);
assert.equal(manifest.pages.length, 14);
const legacy = {
  overview: ['entry-points', 'interpretation'],
  desktop: ['run', 'findings', 'views', 'options'],
  analysis: ['pdf', 'office', 'scans'],
  trust: ['signatures', 'archives'],
  integration: ['core', 'ui', 'L1', 'L2', 'code-2-L1', 'code-2-L2', 'code-2-L3', 'code-2-L4']
};
for (const locale of ['en', 'fr']) {
  for (const [id, anchors] of Object.entries(legacy)) {
    const page = docs.resolve(id, locale)?.page;
    assert.ok(page && page.locale === locale, 'Missing legacy page: ' + locale + '/' + id);
    for (const anchor of anchors) {
      assert.ok(hasAnchor(page, anchor), 'Missing legacy anchor: ' + id + '#' + anchor);
      const route = parseLink(createLink({ locale, pageId: id, anchor }));
      assert.equal(route.anchor, anchor);
      assert.equal(docs.resolve(route.pageId, route.locale).page.id, id);
    }
  }
}
for (const en of docs.pages('en')) {
  const fr = docs.resolve(en.id, 'fr').page;
  assert.notEqual(fr.text, en.text, 'Untranslated page: ' + en.id);
  assert.ok(!/\uFFFD|Ã[\u0080-\u00BF]|Â[\u0080-\u00BF]|â[€†]/.test(en.text + fr.text), 'Invalid UTF-8 or mojibake in ' + en.id);
  assert.equal(fr.sourceRevision, en.revision, 'Stale translation: ' + en.id);
  assert.deepEqual(fr.headings.map(h => h.id), en.headings.map(h => h.id));
  for (const key of ['parent', 'previous', 'next', 'kind']) assert.equal(fr[key], en[key]);
  assert.ok(!/migration inventor|verification history|audit results/i.test(en.text + fr.text));
}
for (const locale of ['en', 'fr']) {
  const query = locale === 'en' ? 'CyModelHub' : 'révocation';
  const results = docs.search(query, locale, 20);
  assert.ok(results.length);
  assert.ok(results.some(result => result.anchor), 'Search should target matching sections');
  for (const result of results) {
    assert.equal(result.page.locale, locale);
    if (result.anchor) assert.ok(hasAnchor(result.page, result.anchor));
  }
}
const provenance = JSON.parse(await read('vendor/cydoc-source.json'));
const archive = await readFile(new URL('vendor/' + provenance.archive, import.meta.url));
assert.equal(createHash('sha256').update(archive).digest('hex'), provenance.sha256);
const installed = JSON.parse(await read('node_modules/cydoc/package.json'));
assert.equal(installed.version, '0.2.0');
const html = await read('../Documentation/Documentation.html');
assert.ok(!/type=["']module/.test(html));
assert.ok(!/<(?:script|link)[^>]+(?:src|href)=["']https?:/i.test(html));
for (const match of html.matchAll(/(?:src|href)="(DocData\/[^"]+)"/g)) {
  await access(new URL('../Documentation/' + match[1], import.meta.url));
}
for (const file of ['viewer.js', 'viewer.css', 'data.js', 'media-graph.js', 'CyDoc-LICENSE.txt', 'cydoc-version.json']) {
  await access(new URL('../Documentation/DocData/' + file, import.meta.url));
}

for (const filename of ['README.md', 'README.fr.md', 'app/README.md', 'ui/README.md', '.CyDocBuild/README.md', '.CyDocBuild/README.fr.md']) {
  const url = new URL('../' + filename, import.meta.url);
  const markdown = (await readFile(url, 'utf8')).replace(/\x60\x60\x60[\s\S]*?\x60\x60\x60/g, '');
  assert.ok(!/\uFFFD|Ã[\u0080-\u00BF]|Â[\u0080-\u00BF]|â[€†]/.test(markdown), 'Invalid UTF-8 or mojibake in ' + filename);
  for (const match of markdown.matchAll(/\]\(([^)]+)\)|<a[^>]+href="([^"]+)"/g)) {
    const href = match[1] || match[2];
    if (/^[a-z][\w+.-]*:/i.test(href) || href.startsWith('#')) continue;
    const target = new URL(href, url);
    const hash = target.hash;
    target.hash = '';
    await access(target);
    if (hash.startsWith('#/')) {
      const route = parseLink(hash);
      const page = docs.resolve(route.pageId, route.locale)?.page;
      assert.ok(page, 'Broken help link in ' + filename + ': ' + href);
      if (route.anchor) assert.ok(hasAnchor(page, route.anchor), 'Broken help anchor: ' + href);
    }
  }
}

console.log('Verified: 14 pages, EN/FR parity, all legacy pages/anchors, reading paths, local search, archive provenance and offline bootstrap.');

# CyDocLab documentation workspace

[Français](README.fr.md)

The human manual is generated from `manual/en/` and `manual/fr/`. Edit these inputs and rebuild; do not edit generated bundles or manifests. Keep working files under `internal/`, outside the content roots. Assistant guidance is generated separately as `Documentation/DocAI.md` and never appears in the reader's tree or search.

## Build locally

Use Node.js 22+ and run from the repository root:

```sh
npm ci --prefix .CyDocBuild --omit=optional
npm run build --prefix .CyDocBuild
npm run check --prefix .CyDocBuild
npm run verify --prefix .CyDocBuild
```

Both build and check regenerate and validate the export. The wrapper `build.mjs` invokes the pinned CLI, updates the host's shell metadata and copies its license and version provenance into `DocData/`. No GitHub Actions or server is needed.

Open [the English manual](../Documentation/Documentation.html#/en/overview) or [the French manual](../Documentation/Documentation.html#/fr/overview) directly from disk. Distribute the complete `Documentation/` directory. CMake's desktop payload and the platform packaging scripts already copy this directory; regenerate it before preparing an application bundle. Library consumers have no Node.js dependency.

## Preserve addresses and translations

English is the source and default locale. Update `revision` when its meaning changes, translate the full page, then set the matching French `sourceRevision`. Both required locales must be complete and current.

Keep existing page IDs, explicit heading anchors and media/node/port IDs. Translations use the same identifiers, `parent`, `previous` and `next`. A parent defines the tree and breadcrumb; previous/next define a reading path independently. Use `doc:page#anchor` links inside the manual and `Documentation.html#/en/page/anchor` or `#/fr/page/anchor` from outside. Preserve old routes or add validated aliases when moving a public address.

The existing overview, desktop, analysis, trust and integration pages remain. Two child/task additions provide tutorials and symptom-based help. Only the `graph` media module is enabled. The workflow diagram is compiled SVG and needs no extra reader. There is no application logo in the repository; retain the default book icon.

## CyDoc provenance and future updates

The MIT CyDoc 0.2.0 archive was built from main commit [9837f815cdaa67e3206f68e15d04f4700f040dbf](https://github.com/MrMybal/CyDoc/tree/9837f815cdaa67e3206f68e15d04f4700f040dbf). Its exact archive hash is recorded in `vendor/cydoc-source.json`; npm's lockfile also pins its integrity. CyDoc is consumed as a local archive, not as an unverified registry package.

The archive contains the version's guides in `node_modules/cydoc/ai/`: read `README.md`, `UPDATE.md`, `INTEGRATION.md` and `AUTHORING.md` before the next migration. To recreate an archive from a clean checkout of that commit, run `npm ci`, `npm run build` and `npm pack` there; copy the resulting package into `vendor/`, then update its provenance and dependency lock. Keep the checkout and temporary build outputs under `internal/` if preparing them here.

Verify links, old anchors, translation revisions, search, the tree, reading paths, diagram enlargement and graph text/exploration views. Open the real export through `file://` in both languages, at desktop and narrow sizes. Reports and browser evidence belong under `internal/`, never in the human manual. Test native help on a target build before claiming native integration validation.

# CyDocLab documentation workspace

Edit the English originals in `manual/en/` and their French translations in `manual/fr/`. Keep page IDs and explicit heading anchors identical. Increment `revision` on the English page when its meaning changes, then match `sourceRevision` after updating its French translation.

The documentation build requires Node.js 22 or newer. From the repository root:

```sh
npm ci --prefix .CyDocBuild --omit=optional
npm run build --prefix .CyDocBuild
```

Open `Documentation/Documentation.html` from disk. Distribute the complete `Documentation/` directory together. The reader uses local assets and search. Project builds and library consumers have no Node.js dependency.

The pinned MIT CyDoc 0.1.0 package was built from revision `e038c474577e1f305df3eba421f2b9c03b0f1d8d`. The source archive, license and generation dependency lock are included. [CyDoc source](https://github.com/MrMybal/CyDoc/tree/e038c474577e1f305df3eba421f2b9c03b0f1d8d)

The export uses the standard CyDoc book favicon from its MIT-licensed assets.

GitHub Actions validates the source and exports the manual as a repository artifact.

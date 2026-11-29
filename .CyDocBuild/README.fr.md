# Espace documentaire de CyDocLab

[English](README.md)

Le manuel humain est généré depuis `manual/en/` et `manual/fr/`. Modifiez ces sources puis régénérez ; ne modifiez pas les bundles ou manifestes générés. Gardez les fichiers de travail sous `internal/`, hors des racines de contenu. Les instructions pour assistants sont générées séparément dans `Documentation/DocAI.md` et ne figurent jamais dans l’arbre ni la recherche du lecteur.

## Générer localement

Utilisez Node.js 22+ et lancez ces commandes depuis la racine du dépôt :

```sh
npm ci --prefix .CyDocBuild --omit=optional
npm run build --prefix .CyDocBuild
npm run check --prefix .CyDocBuild
npm run verify --prefix .CyDocBuild
```

Build et check régénèrent et valident tous deux l’export. Le script `build.mjs` appelle la CLI épinglée, adapte les métadonnées de la page d’entrée et copie la licence ainsi que la provenance de version sous `DocData/`. Ni GitHub Actions ni serveur ne sont nécessaires.

Ouvrez directement depuis le disque le [manuel anglais](../Documentation/Documentation.html#/en/overview) ou le [manuel français](../Documentation/Documentation.html#/fr/overview). Distribuez le dossier `Documentation/` complet. La cible CMake du bureau et les scripts de paquetage des plateformes copient déjà ce dossier ; régénérez-le avant de préparer un paquet applicatif. Les consommateurs de la bibliothèque n’ont pas besoin de Node.js.

## Préserver les adresses et les traductions

L’anglais est la langue source et par défaut. Incrémentez `revision` lorsque le sens change, traduisez la page entière, puis renseignez le `sourceRevision` français correspondant. Les deux langues obligatoires doivent être complètes et à jour.

Gardez les identifiants de pages, ancres explicites et identifiants de médias, nœuds et ports existants. Les traductions utilisent les mêmes identifiants, `parent`, `previous` et `next`. Un parent définit l’arbre et le fil d’Ariane ; précédent/suivant définit indépendamment le parcours de lecture. Utilisez `doc:page#anchor` dans le manuel et `Documentation.html#/en/page/anchor` ou `#/fr/page/anchor` depuis l’extérieur. Préservez les anciennes routes ou ajoutez des alias validés lorsqu’une adresse publique se déplace.

Les pages de présentation, bureau, analyses, confiance et intégration sont conservées. Deux ajouts ciblés fournissent des tutoriels et une aide par symptôme. Seul le module média `graph` est activé. Le schéma du parcours est compilé en SVG sans lecteur supplémentaire. Le dépôt ne contient pas de logo applicatif ; conservez l’icône de livre par défaut.

## Provenance de CyDoc et prochaines mises à jour

L’archive MIT CyDoc 0.2.0 a été construite depuis le commit main [9837f815cdaa67e3206f68e15d04f4700f040dbf](https://github.com/MrMybal/CyDoc/tree/9837f815cdaa67e3206f68e15d04f4700f040dbf). Son empreinte exacte figure dans `vendor/cydoc-source.json` ; le verrou npm épingle aussi son intégrité. CyDoc est consommé comme archive locale, pas comme paquet de registre non vérifié.

L’archive fournit les guides de cette version sous `node_modules/cydoc/ai/` : lisez `README.md`, `UPDATE.md`, `INTEGRATION.md` et `AUTHORING.md` avant la prochaine migration. Pour recréer une archive depuis une copie propre de ce commit, lancez `npm ci`, `npm run build` et `npm pack` dans cette copie ; placez le paquet obtenu sous `vendor/` puis actualisez sa provenance et le verrou des dépendances. Gardez la copie et les sorties temporaires sous `internal/` si vous les préparez ici.

Vérifiez les liens, les anciennes ancres, les révisions de traduction, la recherche, l’arbre, les parcours, l’agrandissement du schéma et les vues textuelle et d’exploration du graphe. Ouvrez le véritable export en `file://` dans les deux langues, sur grand écran et en largeur réduite. Les comptes rendus et preuves navigateur restent sous `internal/`, jamais dans le manuel humain. Testez l’aide native sur une compilation cible avant d’annoncer sa validation.

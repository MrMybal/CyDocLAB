---
id: overview
title: Manuel CyDocLab
description: Choisir un parcours pour examiner les PDF, les documents Office et les scans.
section: Découvrir
order: 0
sourceRevision: 5
previous:
next: desktop#run
kind: guide
---

CyDocLab aide à examiner la structure, le texte, les pages numérisées et les signatures numériques d’un document. Il produit des constats avec des emplacements et des diagnostics pour les comparer au fichier d’origine.

L’application est en développement, en version 0.1.3. Le manuel hors ligne utilise le lecteur CyDoc 0.2.0 ; ces versions sont distinctes.

## Choisir un point d’entrée {#entry-points}

| Point d’entrée | Usage | Pour commencer |
| --- | --- | --- |
| Application de bureau | Ouvrir un fichier, lancer les analyses disponibles et examiner ou exporter les constats. | [Guide du bureau](doc:desktop#run), puis [première investigation](doc:quickstart#first-review). |
| Cœur C++20 | Analyser les octets d’origine et exploiter des rapports typés dans votre application. | [Intégration C++](doc:integration#core). |
| Panneaux CyUI | Afficher des rapports dans votre contexte Dear ImGui existant. | [Intégration des panneaux](doc:integration#ui). |

Vous cherchez à comprendre un résultat ? Consultez [l’analyse de structure, des documents Office et des scans](doc:analysis), les [signatures et la confiance historique](doc:trust), ou le [dépannage](doc:troubleshooting).

## Du fichier à son examen {#workflow}

Le bureau importe une copie privée dans chaque job d’analyse. Il identifie le document et calcule son SHA-256, puis lance les analyses adaptées au format et incluses dans votre compilation.

```diagram
{"type":"flow","title":"Parcours d’examen d’un document","description":"Identifier le fichier, lancer les analyses adaptées, puis examiner leurs preuves et leur couverture avant de formuler une conclusion.","nodes":[{"id":"document","label":"Fichier et SHA-256","x":20,"y":20},{"id":"analysis","label":"Analyses adaptées","x":300,"y":20},{"id":"review","label":"Constats et couverture","x":580,"y":20}],"edges":[{"from":"document","to":"analysis"},{"from":"analysis","to":"review"}]}
```

Suivez le [tutoriel de première investigation](doc:quickstart#first-review) pour parcourir ces étapes, ou utilisez la [carte des analyses](doc:analysis#review-map) pour choisir la suite de l’examen.

## Interpréter les constats dans leur contexte {#interpretation}

Le cœur ouvre les documents en lecture seule et calcule un SHA-256 des octets analysés. Une annotation, une mise à jour incrémentale, une couche OCR masquée ou une zone répétée d’un scan peut avoir une explication légitime. Examinez l’emplacement, la couverture et les diagnostics de chaque constat avec le document d’origine.

Une priorité indique quoi examiner d’abord. Un contrôle réussi s’applique à son périmètre déclaré ; une recherche incomplète ou une validation indéterminée laisse la question ouverte. Consultez les [priorités des constats](doc:desktop#findings) et les [contrôles des signatures](doc:trust#signatures).

## Se repérer dans le manuel {#navigation}

Cherchez depuis l’en-tête ou appuyez sur `Ctrl+K`. Les résultats peuvent ouvrir directement la section correspondante. Si les résultats semblent incomplets, effacez les filtres de contenu et de langage de code. Utilisez le sommaire pour les rubriques, le fil d’Ariane pour revenir au sujet parent et les liens précédent/suivant pour le parcours suggéré.

Le sélecteur de langue permet de passer de l’anglais au français ; les adresses des pages et des rubriques restent identiques. Les schémas proposent une explication textuelle et un bouton d’agrandissement. Le graphe des analyses possède aussi une vue textuelle avec des liens directs. Le mode lecture masque la navigation sur grand écran ; désactivez-le ou utilisez le menu compact pour retrouver l’arbre.

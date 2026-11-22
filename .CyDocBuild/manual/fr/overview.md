---
id: overview
title: Manuel CyDocLab
description: Inspecter les PDF, documents Office et scans.
section: Découvrir
order: 0
sourceRevision: 1
---

CyDocLab est une boîte à outils C++20 d’analyse forensique pour l’examen de documents et les investigations techniques. Elle inventorie les structures, repère des écarts visuels ou textuels et présente les preuves utilisées pour valider les signatures.

## Choisir un point d’entrée {#entry-points}

| Point d’entrée | Usage |
| --- | --- |
| Cœur C++20 | Analyser les octets originaux et exploiter les rapports typés dans votre application. |
| Panneaux CyUI | Afficher des rapports existants dans votre contexte Dear ImGui. |
| Application de bureau | Ouvrir un document, lancer un job CyToolsCore et examiner les résultats. |

Consultez le [guide de l’application](doc:desktop), le [guide des analyses](doc:analysis) ou le [guide d’intégration C++](doc:integration). Voir aussi [les signatures et la confiance historique](doc:trust).

## Replacer les constats dans leur contexte {#interpretation}

Le cœur ouvre les documents en lecture seule et calcule l’empreinte SHA-256 des octets analysés. Une annotation, une mise à jour incrémentale, une couche OCR masquée ou une zone de scan répétée peut avoir une explication légitime. Examinez la localisation et la couverture déclarées avec le document original. Une recherche incomplète ou une validation indéterminée laisse la question correspondante ouverte.

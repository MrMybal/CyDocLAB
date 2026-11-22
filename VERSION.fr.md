# CyDocLab 0.1.0

[English](VERSION.md) · [README français](README.fr.md)

Le projet est en développement. Cette version source comprend le moteur C++20, les panneaux CyUI optionnels et l’application de bureau.

## Contenu

- Inventaire des objets, des révisions, des polices et des actions statiques PDF.
- Comparaison OCR et analyse visuelle optionnelles des scans.
- Inspection optionnelle des macros, des objets incorporés et des références externes Office.
- Validation optionnelle des signatures PDF, des horodatages et de la confiance historique.
- Points d’entrée bureau, CLI et MCP sur CyToolsCore, avec résumés JSON dans les espaces de jobs.
- Manuel hors ligne français et anglais généré avec CyDoc.

## Vérifications et limites

Le build Windows x64 a été testé dans les six modes de l’application via la CLI CyToolsCore. Le lanceur Windows a affiché un rapport PDF depuis un autre dossier de travail. MCP stdio a exécuté une analyse PDF. Le lanceur Linux reste à valider sur sa plateforme.

Les résultats de vérification des signatures et des archives dépendent de la confiance configurée et des preuves disponibles. L’OCR nécessite des données de langue installées séparément. Le formulaire couvre les options principales. Les contrôles avancés sont accessibles via l’API C++.

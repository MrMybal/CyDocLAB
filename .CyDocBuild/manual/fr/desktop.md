---
id: desktop
title: Application de bureau
description: Lancer une analyse locale ou exporter son résumé JSON.
section: Découvrir
order: 1
sourceRevision: 1
---

## Analyser un fichier {#run}

1. Ouvrez `CyDocLab.exe` dans le build Windows. Conservez le dossier `app/` et le runtime Python privé à côté.
2. Dans **Espace de travail**, choisissez un fichier ou déposez-le dans la fenêtre.
3. Sélectionnez un mode d’analyse. Les modes disponibles dépendent de la configuration du build.
4. Pour l’OCR ou l’analyse visuelle d’un PDF, choisissez la page en commençant à 1. L’OCR demande aussi un répertoire local de données Tesseract et des langues installées, par exemple `eng` ou `fra+eng`.
5. Lancez l’analyse. Consultez le rapport détaillé et utilisez **Copier le résumé JSON** pour obtenir un résumé portable.

CyToolsCore importe automatiquement une copie privée du fichier dans le job. La session de bureau stocke le résumé sous `data/jobs`. Une annulation demandée pendant un appel natif prend effet à la fin de l’appel.

## Options et diagnostic {#options}

**Options** permet de choisir la langue, le thème et la taille du texte. L’anglais est la langue initiale et le français est disponible immédiatement. Ouvrez le **Journal de l’application** pour consulter les erreurs locales. Le build doit inclure le module correspondant et ses dépendances. Le document original reste à son emplacement d’origine.

Le point d’entrée en ligne de commande est `app/tool.py` dans le même runtime privé. Pour une analyse lancée en CLI, utilisez l’option CyToolsCore `--export-dir` afin de conserver l’export du job hors de sa session temporaire.

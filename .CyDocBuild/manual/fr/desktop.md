---
id: desktop
title: Application de bureau
description: Ouvrir un document, lancer les analyses et examiner les constats.
section: Découvrir
order: 1
sourceRevision: 2
---

## Analyser un fichier {#run}

1. Ouvrez `CyDocLab.exe` dans le build Windows. Conservez le dossier `app/` et le runtime Python privé à côté.
2. Déposez un fichier dans la fenêtre, cliquez sur la zone de dépôt ou utilisez **Ouvrir…** (`Ctrl+O`). La page d’accueil liste les documents récents.
3. CyDocLab lit le fichier, calcule son SHA-256 et sélectionne les analyses adaptées à son format. Avec **Lancer à l’ouverture**, elles démarrent aussitôt. Sinon, vérifiez la liste dans la **Vue d’ensemble** et utilisez **Lancer les analyses** (`F5`).
4. Les analyses s’exécutent l’une après l’autre. La barre d’état indique l’analyse en cours et **Annuler** arrête la file.
5. Examinez les **Constats** de la **Vue d’ensemble**. Chaque ligne indique une priorité, son analyse et une courte explication. Sélectionnez une ligne pour ouvrir l’analyse sur l’élément concerné.

CyToolsCore importe une copie privée du fichier dans chaque job. La session de bureau stocke chaque résumé JSON sous `data/jobs`. Une annulation demandée pendant un appel natif prend effet à la fin de l’appel.

## Lire les constats {#findings}

Les priorités ordonnent l’examen. Ce ne sont pas des verdicts.

| Priorité | Exemples |
| --- | --- |
| Élevée | JavaScript ou actions de lancement, macros, contrôles ActiveX, signature invalide, modifications interdites après signature, texte ajouté sur un scan. |
| Moyenne | Mises à jour incrémentales, objets incorporés, liens signalés, zones répétées d’un scan, signature non vérifiable. |
| Faible | Liens, blocs OCR non concluants, couverture incomplète, condensats obsolètes. |
| Info | Diagnostics de l’analyseur, chiffrement, confiance non vérifiée. |
| Conforme | Contrôles réussis, par exemple une signature qui couvre tout le fichier. |

Cliquez sur une tuile de priorité pour n’afficher que cette priorité. Le champ de filtre cherche dans les titres et les détails.

## Vues d’analyse {#views}

Chaque analyse a sa page dans la barre latérale. Un badge indique le nombre de points à examiner, `OK` s’il n’y en a aucun, `…` pendant l’attente ou l’exécution et `!` après un échec. Un tiret signale une analyse qui ne s’applique pas au format ouvert.

- **Structure PDF** liste les indicateurs, les révisions, les objets, les polices et les diagnostics. Sélectionnez un élément pour afficher la syntaxe de l’objet dans le volet de détail.
- **Inspection Office** liste les macros, les objets incorporés et les références externes, avec l’explication de chaque indicateur.
- **Comparaison OCR** et **Inspection du scan** affichent la page à côté des constats. Utilisez la molette pour zoomer, glissez pour vous déplacer et double-cliquez pour ajuster. Sélectionnez un constat dans la liste ou sur l’image pour le cadrer. Le sélecteur de page analyse une autre page.
- **Signatures PDF** résume chaque signature, puis détaille ses signataires, les changements après signature, les horodatages et les preuves de validation à long terme.

**Relancer**, **Copier le résumé JSON** et **Dossier du rapport** agissent sur l’analyse affichée.

## Options et diagnostic {#options}

**Paramètres** règle la langue, le thème et la taille du texte, et conserve les options d’analyse par défaut : dossier et langues Tesseract pour l’OCR, ancres de confiance PEM pour les signatures et empreinte du signataire LOTL historique pour les archives ASiC-E. L’anglais est la langue initiale et le français est disponible immédiatement. Ouvrez le **Journal de l’application** pour consulter les erreurs locales. Le build doit inclure le module correspondant et ses dépendances. Le document original reste à son emplacement d’origine.

Le point d’entrée en ligne de commande est `app/tool.py` dans le même runtime privé. Pour une analyse lancée en CLI, utilisez l’option CyToolsCore `--export-dir` afin de conserver l’export du job hors de sa session temporaire.

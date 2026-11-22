---
id: analysis
title: Analyse de la structure, du texte et des scans
description: Examiner les PDF, les références Office et les écarts dans les scans.
section: Analyser
order: 2
sourceRevision: 1
---

## Structure PDF {#pdf}

L’analyse de structure inventorie les révisions, les entrées de références croisées, les polices par page, les dictionnaires de signature et les actions statiques. Ouvrez **Révisions** pour voir les objets apparus, déplacés ou disparus. **Objets** présente la vue courante des références croisées. L’inspecteur d’objets peut afficher une révision antérieure lorsque sa limite peut être retrouvée. **Indicateurs** recense notamment le JavaScript, les actions de lancement et les cibles externes.

Un objet signalé comme remplacé peut avoir le même contenu à une position différente. Les indicateurs de complétude précisent les parties examinées.

## Office {#office}

Le module Office lit les structures Open XML et les conteneurs OLE pris en charge. Il inventorie les projets VBA, les traces de macros Excel 4.0, les objets incorporés et les références externes. Examinez le type de relation, l’emplacement et les signaux associés à chaque cible. Les cibles restent du texte inerte et l’inspection est statique.

## OCR et analyse visuelle {#scans}

L’OCR compare le texte du PDF à l’OCR du scan isolé et de la page rendue. Vérifiez la couverture du scan et la confiance avant d’interpréter un ajout ou un remplacement signalé. L’analyse visuelle localise des régions d’encre similaires et des ruptures locales du bruit ou de la grille de blocs. Lorsqu’il est disponible, l’aperçu du raster situe le constat sélectionné. Une similarité de forme ou de statistiques de pixels constitue une piste à examiner dans son contexte.

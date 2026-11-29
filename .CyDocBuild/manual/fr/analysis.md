---
id: analysis
title: Analyse de structure, du texte et des scans
description: Choisir le prochain contrôle et comprendre ses preuves et sa couverture.
section: Analyser
order: 3
sourceRevision: 2
previous: quickstart#first-review
next: trust#signatures
kind: guide
---

## Choisir le prochain contrôle {#review-map}

Partez de la question à résoudre. La structure PDF, l’OCR, l’analyse visuelle et les signatures décrivent différents aspects d’un même fichier ; l’inspection Office concerne les conteneurs Office pris en charge.

La carte mène aux explications correspondantes. Faites défiler normalement pour poursuivre la lecture. Utilisez **Explorer le graphe** pour déplacer et zoomer la vue ; **Vue textuelle : nœuds et connexions** liste les mêmes nœuds et liens sans manipuler le canevas.

```graph
{"id":"review-map","title":"Choisir un contrôle documentaire","controls":"minimal","nodes":[{"id":"question","title":"Question d’examen","description":"Choisir l’aspect à examiner ; chaque contrôle possède sa propre couverture.","x":0,"y":120,"outputs":[{"id":"structure","label":"Structure","type":"exec"},{"id":"text","label":"Texte / scan","type":"exec"},{"id":"signature","label":"Signature","type":"exec"},{"id":"office","label":"Office","type":"exec"}]},{"id":"pdf","title":"Structure PDF","description":"Révisions, objets, polices et actions statiques.","x":370,"y":0,"inputs":[{"id":"in","label":"Contrôle","type":"exec"}],"link":"doc:analysis#pdf"},{"id":"scans","title":"Texte et scans","description":"Écarts OCR, couverture du scan et pistes visuelles.","x":370,"y":110,"inputs":[{"id":"in","label":"Contrôle","type":"exec"}],"link":"doc:analysis#scans"},{"id":"trust","title":"Signatures et confiance","description":"Intégrité, confiance, périmètre signé et changements ultérieurs.","x":370,"y":220,"inputs":[{"id":"in","label":"Contrôle","type":"exec"}],"link":"doc:trust#signatures"},{"id":"office","title":"Inspection Office","description":"Macros, objets incorporés et références externes.","x":370,"y":330,"inputs":[{"id":"in","label":"Contrôle","type":"exec"}],"link":"doc:analysis#office"}],"links":[{"from":["question","structure"],"to":["pdf","in"]},{"from":["question","text"],"to":["scans","in"]},{"from":["question","signature"],"to":["trust","in"]},{"from":["question","office"],"to":["office","in"]}]}
```

Liens directs : [Structure PDF](doc:analysis#pdf) · [Texte et scans](doc:analysis#scans) · [Signatures](doc:trust#signatures) · [Office](doc:analysis#office).

## Structure PDF {#pdf}

L’analyse de structure inventorie les révisions, les entrées de références croisées, les ressources de polices des pages, les dictionnaires de signatures et les actions statiques.

1. Ouvrez **Révisions** pour voir les objets apparus, déplacés ou supprimés. L’historique va de la plus ancienne révision récupérée à la plus récente.
2. Sélectionnez un objet pour examiner sa syntaxe. **Objets** montre la dernière vue des références croisées ; l’inspecteur peut montrer une révision antérieure lorsque sa limite est récupérable.
3. Consultez les **Indicateurs** pour les éléments comme JavaScript, les actions de lancement et les cibles externes. Examinez le chemin de l’objet et sa cible avec le document.
4. Vérifiez les indicateurs de complétude et les diagnostics de l’analyseur avant de déterminer quelle part du fichier a été examinée.

Un objet marqué comme remplacé peut avoir un contenu inchangé à un autre emplacement. Une mise à jour incrémentale ne démontre pas, à elle seule, une modification suspecte.

Lorsque le rendu est disponible, le bureau peut comparer visuellement les révisions PDF récupérées. Choisissez les révisions et la page, puis examinez la vue côte à côte ou la vue des différences. Des dimensions de page différentes nécessitent l’examen côte à côte. La comparaison montre les changements rendus sur cette page ; les détails des objets aident à en comprendre la cause.

## Office {#office}

Le module Office lit les structures Open XML et de fichiers composés prises en charge. Il inventorie les projets VBA, les éléments de macros Excel 4.0, les objets incorporés et les références externes.

Ouvrez un constat de macro, d’objet incorporé ou de référence, puis examinez l’emplacement, le type de relation, la cible et les signaux. Les cibles sont du texte inerte et l’inspection est statique : elle n’exécute pas les macros et ne visite pas les liens externes. L’inventaire d’un projet VBA n’explique pas, à lui seul, tous les effets possibles de son code.

Si le format n’est pas pris en charge ou si une analyse échoue, lisez le diagnostic. Voir les [vérifications du fichier et du format](doc:troubleshooting#input).

## OCR et analyse visuelle {#scans}

L’OCR compare le texte PDF d’origine avec l’OCR du scan isolé et de la page rendue. Sélectionnez un bloc pour localiser les éléments dans l’aperçu et comparez les sources de texte disponibles. Vérifiez la couverture du scan et la confiance avant d’interpréter un ajout ou remplacement proposé.

L’analyse visuelle localise les zones d’encre similaires et les discontinuités locales du bruit ou de la grille de blocs. Sélectionnez une zone, comparez-la à son voisinage et examinez les diagnostics associés. Les formes similaires ou statistiques de pixels constituent des pistes qui demandent une explication.

Une couche OCR masquée, un scan de mauvaise qualité ou une erreur de reconnaissance peut expliquer les écarts. Une page sans scan isolé exploitable n’a pas la même couverture qu’une page entièrement comparée. Suivez le [tutoriel sur les scans](doc:quickstart#scan-review) pour une démarche pratique ou le [dépannage OCR](doc:troubleshooting#ocr) pour les erreurs de langue et de modèle.

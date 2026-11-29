---
id: quickstart
title: Votre première investigation
description: Examiner un PDF pas à pas, puis étudier une page numérisée.
section: Découvrir
parent: desktop
order: 2
sourceRevision: 1
previous: desktop#run
next: analysis#review-map
kind: guide
---

## Examiner un PDF {#first-review}

**Objectif :** identifier un PDF, examiner un constat et enregistrer un rapport précisant les contrôles réalisés.

**Avant de commencer :** utilisez une compilation complète du bureau et un PDF dont vous connaissez l’origine et le contenu attendu. L’analyse de structure PDF nécessite le cœur ; l’OCR, le rendu et les signatures demandent leurs modules optionnels. Un premier essai ne nécessite pas de configurer tous les modules optionnels.

```steps
{"items":[{"title":"Ouvrir et identifier le PDF","body":"Démarrez CyDocLab et utilisez **Ouvrir…** (Ctrl+O). Dans la **Vue d’ensemble**, comparez le nom, le format et le SHA-256 avec le fichier que vous vouliez examiner.","result":"Le document est identifié comme PDF et son empreinte est visible.","troubleshooting":"Si l’identification échoue, lisez le message et suivez les [vérifications du fichier et du format](doc:troubleshooting#input)."},{"title":"Lancer les contrôles adaptés","body":"Si l’analyse automatique n’a pas démarré, sélectionnez les contrôles disponibles nécessaires et choisissez **Lancer les analyses** (F5). Attendez la fin de la file.","result":"Chaque analyse sélectionnée se termine ou affiche une erreur explicite. La barre d’état revient au repos.","troubleshooting":"Un module absent et une analyse en échec demandent des remèdes différents ; voir la [disponibilité des analyses](doc:troubleshooting#analyses)."},{"title":"Examiner un constat","body":"Effacez les filtres de priorité et de texte. Sélectionnez un constat pour ouvrir son détail. Pour la structure, examinez l’objet et sa révision ; pour les autres types, utilisez le [guide d’analyse correspondant](doc:analysis#review-map).","result":"Vous pouvez identifier l’emplacement du constat, son explication et la couverture ou les diagnostics associés. En l’absence de constats, examinez tout de même la couverture et les diagnostics.","troubleshooting":"Une liste vide ne démontre pas une couverture complète ; voir les [constats manquants](doc:troubleshooting#findings)."},{"title":"Noter le périmètre et enregistrer","body":"Revenez à la **Vue d’ensemble**. Ajoutez une référence de dossier et des notes décrivant les contrôles réalisés et les questions restantes. Choisissez **Exporter le rapport** et un fichier HTML de destination.","result":"Le rapport enregistré contient les constats courants et vos notes. Conservez-le avec l’empreinte relevée du fichier d’origine.","troubleshooting":"S’il manque un résultat, terminez l’analyse puis exportez à nouveau. Voir les [rapports et données](doc:troubleshooting#reports)."}]}
```

Un PDF sans indicateurs peut tout de même présenter une récupération incomplète des révisions ou d’autres diagnostics. Lisez [l’interprétation des constats](doc:overview#interpretation) avant de formuler une conclusion.

## Examiner une page numérisée {#scan-review}

**Objectif :** localiser un écart de texte et déterminer si la couverture du scan permet de l’interpréter.

**Avant de commencer :** utilisez un PDF contenant une page numérisée et une compilation avec OCR et prise en charge du rendu nécessaire. Configurez les langues réelles de la page et leurs fichiers dans les [options OCR](doc:desktop#options).

```steps
{"items":[{"title":"Choisir la page et les données de langue","body":"Ouvrez **Comparaison OCR**. Choisissez la page à examiner ou **Toutes les pages** pour un périmètre plus large. Renseignez les langues, comme fra+eng, avec des fichiers locaux ou des modèles CyModelHub vérifiés.","result":"Les options désignent les pages voulues et des fichiers de langue disponibles.","troubleshooting":"Si le modèle ne s’ouvre pas, suivez les [vérifications des modèles OCR](doc:troubleshooting#ocr)."},{"title":"Lancer et localiser les éléments","body":"Lancez l’analyse. Sélectionnez un bloc signalé dans la liste ou sur l’aperçu de la page. Zoomez avec la molette, glissez pour vous déplacer et double-cliquez pour ajuster.","result":"Le bloc sélectionné est cadré sur le raster correspondant. Comparez le texte PDF d’origine, l’OCR du scan isolé et l’OCR de la page rendue lorsqu’ils sont disponibles.","troubleshooting":"En l’absence de scan ou d’aperçu exploitable, examinez la couverture et les diagnostics ; une vue manquante ne vaut pas résultat sans anomalie."},{"title":"Qualifier l’écart","body":"Comparez la confiance, l’emplacement et la page visible. Une couche OCR masquée ou une erreur de reconnaissance peut expliquer un écart. Notez votre observation et les incertitudes restantes.","result":"Votre conclusion désigne la page, le bloc et la couverture concernés, sans considérer une suggestion OCR comme une preuve d’altération."}]}
```

Pour les zones d’encre répétées ou les changements locaux de bruit, poursuivez avec [l’analyse visuelle des scans](doc:analysis#scans). Pour un PDF signé, examinez [l’intégrité et la confiance séparément](doc:trust#signatures).

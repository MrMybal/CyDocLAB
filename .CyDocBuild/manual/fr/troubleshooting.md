---
id: troubleshooting
title: Résolution des problèmes
description: Partir d’un symptôme, vérifier sa cause et reconnaître le rétablissement.
section: Aide
order: 5
sourceRevision: 1
previous: trust#signatures
next:
kind: guide
---

Partez de l’erreur exacte affichée dans l’analyse ou le **Journal de l’application**. Notez l’empreinte du fichier, l’analyse choisie et les options pertinentes pour pouvoir refaire le même contrôle.

## Le fichier ne s’ouvre pas ou son format est inconnu {#input}

**Vérification :** confirmez que le chemin est accessible et que le fichier sélectionné est le bon. Une extension ne démontre pas à elle seule qu’un format est pris en charge. La limite d’entrée par défaut de la bibliothèque est de 128 Mio ; un hôte peut la configurer autrement.

**Remède :** utilisez une copie accessible d’un document pris en charge et lisez le diagnostic de l’analyseur. Un développeur peut réexaminer `InputLimits` pour une entrée trop volumineuse. Un fichier mal formé ou protégé par mot de passe peut nécessiter une préparation dans son application d’origine ; conservez l’original et identifiez séparément toute copie dérivée.

**Réussite :** la **Vue d’ensemble** affiche le format et le SHA-256 attendus, et les analyses adaptées deviennent disponibles. Voir [l’ouverture d’un fichier](doc:desktop#run).

## Une analyse est absente, en attente ou en échec {#analyses}

| Symptôme | Vérification et remède | Reconnaître le rétablissement |
| --- | --- | --- |
| Absente de la compilation | Vérifiez les modules indiqués et leurs dépendances natives. Utilisez une compilation contenant le module requis. | L’analyse est disponible pour un format compatible. |
| Tiret à côté d’une analyse | Vérifiez si elle s’applique au format du fichier courant. | Un document compatible propose le contrôle attendu. |
| En attente ou en cours | Consultez la barre d’état. Les jobs sont séquentiels ; l’annulation attend la fin de l’appel natif courant. | La file se termine ou signale l’annulation. |
| Badge d’échec `!` | Ouvrez l’erreur et le **Journal de l’application** ; corrigez la dépendance, l’entrée ou l’option signalée, puis relancez. | L’analyse se termine avec un rapport et une couverture explicite. |

## L’OCR ne charge pas ses langues ou reste non concluant {#ocr}

**Vérification :** comparez les noms de langues demandées, comme `fra+eng`, avec les fichiers de langue. En mode local, le dossier choisi doit contenir les fichiers `.traineddata` correspondants.

En mode CyModelHub, le paquet doit utiliser le format `traineddata`, déclarer les fichiers attendus à sa racine et réussir le contrôle de disponibilité. **Automatique par langue** peut résoudre les langues depuis plusieurs dossiers ; une entrée du catalogue sélectionnée limite la résolution à ce paquet.

**Remède :** corrigez le chemin local ou les langues choisies. Pour les modèles partagés, préparez ou vérifiez le paquet dans CyModelHub, sélectionnez une entrée non ambiguë et rechargez le catalogue. Si le service est indisponible, installez ou démarrez CyModelHub ; un emplacement personnalisé peut être fourni avec `CYMODELHUB_SERVICE` avant le lancement de CyDocLab. Les fichiers de langue locaux restent une alternative.

**Réussite :** l’OCR se termine avec les langues demandées. Examinez ensuite la confiance et la couverture du scan ; le chargement réussi d’un modèle ne rend pas tous les blocs concluants. Suivez le [tutoriel sur les scans](doc:quickstart#scan-review).

## Des constats semblent absents ou l’aperçu est vide {#findings}

**Vérification :** effacez la tuile de priorité et le filtre de texte. Vérifiez que l’analyse a porté sur la page voulue, ou activez **Toutes les pages**. Lisez la couverture et les diagnostics de l’analyseur. Un aperçu absent peut refléter un rendu indisponible ou une page sans scan isolé exploitable.

**Remède :** choisissez la page voulue et relancez l’analyse disponible appropriée. Un contrôle en échec ou incomplet demande sa propre explication, même si la liste des constats est vide.

**Réussite :** le rapport précise ce qui a été examiné, et la sélection d’un constat disponible localise ses éléments. Voir les [vues d’analyse](doc:desktop#views).

## Une signature ou une archive reste indéterminée {#trust}

**Vérification :** identifiez le résultat non résolu : intégrité, confiance dans le certificat, périmètre signé, changements ultérieurs, confiance dans l’horodatage ou révocation. Vérifiez les ancres PEM et l’empreinte LOTL historique obtenue indépendamment lorsqu’elles s’appliquent.

**Remède :** fournissez les preuves indépendantes requises via les options disponibles ou l’API. Un point de distribution actuel peut ne pas fournir de preuve pour un horodatage ancien ; conservez le résultat non résolu si aucune preuve adaptée n’est disponible.

**Réussite :** le contrôle concerné possède un résultat étayé et une couverture documentée. La réussite de l’intégrité ne résout pas à elle seule la confiance. Voir les [signatures et la confiance historique](doc:trust).

## Le rapport ou les données ne sont pas à l’endroit attendu {#reports}

**Vérification :** utilisez **Dossier du rapport** pour l’analyse affichée et **Paramètres → Ouvrir le dossier des jobs** pour le répertoire de données actif. Les installations utilisent les données utilisateur ; les compilations portables utilisent normalement un dossier `data/` voisin.

**Remède :** attendez les analyses nécessaires, ajoutez vos notes puis utilisez **Exporter le rapport** vers une destination accessible. Pour les jobs CLI, demandez `--export-dir` pour conserver leur contenu. Si l’empreinte du fichier a changé, rouvrez-le et relancez les analyses concernées avant d’utiliser l’export.

**Réussite :** le rapport HTML enregistré s’ouvre et contient les résultats courants et les notes voulus. Voir les [notes et rapports](doc:desktop#reports).

## Le manuel hors ligne ne s’ouvre pas correctement {#manual}

**Vérification :** conservez `Documentation.html`, `DocAI.md` et le dossier `DocData/` complet ensemble dans `Documentation/`. L’entrée **Manuel** de l’application ouvre ce fichier HTML.

**Remède :** restaurez le répertoire de documentation complet depuis la même distribution. Ouvrez directement `Documentation.html` dans un navigateur. Si la recherche du manuel renvoie trop peu de résultats, effacez ses filtres de contenu et de langue.

**Réussite :** vous pouvez ouvrir une page, suivre un lien de rubrique, passer de l’anglais au français, chercher et lire la carte des analyses sans serveur.

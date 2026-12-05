---
id: desktop
title: Application de bureau
description: Ouvrir un fichier, examiner les constats, configurer l’OCR et enregistrer un rapport.
section: Découvrir
parent: overview
order: 1
sourceRevision: 7
previous: overview
next: quickstart#first-review
kind: guide
---

Cette page décrit les commandes du bureau. Pour un premier essai guidé, suivez [votre première investigation](doc:quickstart#first-review).

## Analyser un fichier {#run}

1. Ouvrez `CyDocLab.exe` sous Windows ou `CyDocLab.sh` dans une compilation Linux. Conservez `app/` et le runtime Python privé avec le lanceur.
2. Déposez un fichier dans la fenêtre, cliquez sur la zone de dépôt ou utilisez **Ouvrir…** (`Ctrl+O`). L’accueil liste aussi les documents récents.
3. Vérifiez le nom, le format et le SHA-256 dans la **Vue d’ensemble**. CyDocLab sélectionne les analyses adaptées au format. Avec **Lancer à l’ouverture**, elles démarrent aussitôt ; sinon, vérifiez la sélection et choisissez **Lancer les analyses** (`F5`).
4. Suivez la barre d’état pendant l’exécution des analyses, l’une après l’autre. **Annuler** arrête la file ; une annulation pendant un appel natif prend effet à la fin de cet appel.
5. Examinez les **Constats**. Sélectionnez une ligne pour ouvrir l’analyse sur l’élément correspondant.

Chaque job CyToolsCore importe une copie privée de l’entrée et conserve son résumé JSON dans le sous-dossier `jobs/` du répertoire de données actif. Les compilations portables utilisent normalement `data/jobs`. Les installations utilisent leur répertoire de données utilisateur ; **Paramètres → Ouvrir le dossier des jobs** ouvre l’emplacement réel.

## Lire les constats {#findings}

Les priorités ordonnent l’examen. Ce ne sont pas des verdicts.

| Priorité | Exemples |
| --- | --- |
| Élevée | JavaScript ou actions de lancement, macros, contrôles ActiveX, signature invalide, modifications interdites après signature, texte ajouté sur un scan. |
| Moyenne | Mises à jour incrémentales, objets incorporés, liens signalés, zones répétées d’un scan, signature non vérifiable. |
| Faible | Liens, blocs OCR non concluants, couverture incomplète, condensats obsolètes. |
| Info | Diagnostics de l’analyseur, chiffrement, confiance non vérifiée. |
| Conforme | Contrôles réussis, par exemple une signature couvrant tout le fichier. |

Cliquez sur une tuile de priorité pour filtrer cette priorité. Le champ de filtre cherche dans les titres et les détails. Effacez les deux filtres avant de conclure à l’absence de constats. Vérifiez aussi l’état de l’analyse et sa couverture.

## Vues d’analyse {#views}

Chaque analyse a sa page dans la barre latérale. Un badge indique le nombre de points à examiner, `OK` s’il n’y en a aucun, `…` pendant l’attente ou l’exécution et `!` après un échec. Un tiret signale une analyse inadaptée au format courant. Un module absent de la compilation ne peut pas s’exécuter.

- **Structure PDF** liste les indicateurs, les révisions, les objets, les polices et les diagnostics. Sélectionnez un élément pour examiner sa syntaxe. Voir [la structure PDF](doc:analysis#pdf).
- **Inspection Office** liste les macros, les objets incorporés et les références externes. Les cibles sont examinées statiquement. Voir [Office](doc:analysis#office).
- **Comparaison OCR** et **Inspection du scan** affichent la page à côté des constats. Utilisez la molette pour zoomer, glissez pour vous déplacer et double-cliquez pour ajuster. Sélectionnez un constat dans la liste ou l’image pour le cadrer. Choisissez une page ou **Toutes les pages** dans les options. Voir [le tutoriel sur les scans](doc:quickstart#scan-review).
- **Signatures PDF** distingue signataires, périmètre signé, changements, horodatages et preuves à long terme. Voir [les contrôles des signatures](doc:trust#signatures).

**Relancer**, **Copier le résumé JSON** et **Dossier du rapport** agissent sur l’analyse affichée.

## Options et diagnostic {#options}

**Paramètres** règle la langue, le thème, la taille du texte et les options d’analyse par défaut. L’anglais est la langue initiale et le français est disponible. Les signatures acceptent des ancres de confiance PEM ; les archives ASiC-E acceptent une empreinte du signataire LOTL historique obtenue indépendamment.

Pour l’OCR, renseignez les langues Tesseract, par exemple `fra+eng`, puis choisissez une source :

| Source | Configuration |
| --- | --- |
| Fichiers de langue locaux | Sélectionnez le dossier contenant les fichiers `fra.traineddata` et `eng.traineddata` correspondants. |
| Modèles CyModelHub partagés | Activez **Utiliser CyModelHub pour l’OCR**, puis **Charger le catalogue CyModelHub**. **Automatique par langue** résout chaque langue demandée ; une entrée sélectionnée limite la résolution à ce paquet. |

Les modèles partagés doivent être disponibles et vérifiés dans CyModelHub, utiliser le format `traineddata` et déclarer chaque fichier de langue à la racine du paquet. CyDocLab les lit à leurs emplacements partagés. Préparez les modèles absents ou ambigus dans CyModelHub, ou revenez aux fichiers locaux. Voir [le dépannage OCR](doc:troubleshooting#ocr).

Ouvrez le **Journal de l’application** pour les erreurs locales et le [dépannage](doc:troubleshooting) pour les vérifications par symptôme. Le point d’entrée en ligne de commande est `app/tool.py` dans le même runtime privé. Une analyse CLI nécessite l’option CyToolsCore `--export-dir` pour conserver le job hors de la session temporaire.

## Conserver les notes et exporter {#reports}

Dans la **Vue d’ensemble**, renseignez la référence du dossier, l’analyste et les notes. Les notes sont conservées pour ce document et incluses dans **Exporter le rapport**. Enregistrez le rapport HTML à l’emplacement choisi après la fin des analyses nécessaires.

Le rapport exporté contient les résultats courants et les illustrations de pages disponibles. Il n’exécute pas les analyses manquantes. Conservez les résumés JSON si vous avez besoin de données structurées et notez les questions de couverture ou de confiance non résolues. Si l’empreinte affichée et celle d’une analyse diffèrent, rouvrez le document et relancez les analyses concernées avant l’export.

## Installer et mettre à jour {#updates}

La version 0.1.3 propose un setup hors ligne Windows x64, des installateurs Linux x64 .run et .deb, et une archive portable complète pour chaque système. Linux cible Ubuntu 24.04 (glibc 2.39+). Le .deb installe le programme pour la machine ; ses réglages et rapports restent dans le dossier XDG de chaque utilisateur. Il n'ajoute aucun dépôt APT éditeur.

Le setup Windows et le .run Linux proposent CyDocLab comme nom final du dossier, sous le parent utilisateur déjà prévu. Vous pouvez choisir une autre destination si vous avez les droits d'écriture ; Program Files n'est pas imposé. Le .deb utilise son emplacement système de paquet. Changer un défaut ne déplace pas une copie installée. Pour changer son emplacement, fermez l'application, sauvegardez ses données hors des dossiers du programme, désinstallez en conservant les données, puis réinstallez dans une destination vide. Ne renommez pas un dossier installé et ne modifiez pas son enregistrement ; les portables gardent leur mécanisme distinct de déplacement pris en charge.

**Paramètres → Rechercher des mises à jour** ouvre le moteur CyInstaller de cette installation ou de ce dossier portable. Il prépare les fichiers, demande la fermeture normale de l'application, puis applique la mise à jour et la relance. Les notes sont enregistrées à la fermeture normale. Conservez tout le dossier portable, dont data/ et _cyinstall/, et déplacez-le uniquement quand l'application et l'updater sont fermés.

Cette release choisit explicitement le mode GitHub : dépôt configuré, HTTPS et empreintes SHA-256. Elle ne possède pas de signature de release Ed25519. Les recherches et téléchargements en ligne nécessitent des assets GitHub accessibles sans authentification. Si cet accès est restreint, utilisez l'installateur hors ligne ou l'archive portable téléchargés.

### Migrer une copie Ed25519 {#trust-migration}

La release publiée 0.1.0 et les copies préparées 0.1.1 utilisent Ed25519. Leur politique de confiance refuse le passage au mode GitHub par une mise à jour ordinaire. Ne supprimez pas leurs fichiers de confiance et ne forcez pas ce changement.

Fermez l'ancienne application et son updater, puis sauvegardez le véritable dossier de données hors des deux dossiers du programme. Pour une installation, désinstallez l'ancien programme en conservant ses données, puis installez 0.1.3 dans un dossier applicatif vide. Les chemins de données utilisateur sont inchangés. Pour une copie portable, extrayez 0.1.3 dans un nouveau dossier et copiez-y le data/ sauvegardé après comparaison des fichiers existants. Ne recopiez jamais l'ancien _cyinstall/ ni ses exécutables en cache. Gardez la sauvegarde jusqu'à retrouver les réglages, notes et rapports dans la nouvelle application.

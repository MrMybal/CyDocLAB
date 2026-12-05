---
id: integration
title: Intégration C++
description: Exploiter les rapports typés ou les afficher dans une application CyUI existante.
section: Intégrer
order: 6
sourceRevision: 4
previous: overview#entry-points
next:
kind: guide
---

## Lier le cœur C++20 {#core}

**Prérequis :** une installation CMake de CyDocLab et qpdf 12 ou ultérieur accessible au projet consommateur. Utilisez CMake 3.21+ et un compilateur C++20.

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE CyDocLab::cydoclab)
```

```cpp
#include <cydoclab/pdf.hpp>

const auto document = cydoclab::Document::open("facture.pdf");
const auto report = cydoclab::inspect_pdf(document);
```

Gardez `document` disponible pour examiner ensuite les objets. Le rapport expose l’empreinte, la version PDF, les pages, révisions, objets, indicateurs, drapeaux de complétude et avertissements. Vérifiez la complétude et les avertissements avec les constats.

`Document::open` et les opérations d’analyse peuvent lever `cydoclab::Error`. Interceptez cette exception à la frontière des tâches de l’hôte et examinez `code()` avec le message. La limite d’entrée par défaut est de 128 Mio ; `InputLimits` et `PdfOptions` permettent de fixer des limites de ressources adaptées. Avant d’augmenter une limite, examinez l’entrée et les ressources disponibles.

Les modules optionnels ajoutent PDFium, l’OCR, l’analyse visuelle, l’inspection Office, les signatures et eIDAS. Exigez les composants installés utilisés par l’hôte, par exemple :

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS office signatures)
target_link_libraries(my_app PRIVATE
    CyDocLab::cydoclab CyDocLab::office CyDocLab::signatures)
```

Le composant doit avoir été activé dans la compilation installée. Un composant absent constitue un problème de configuration, pas un résultat d’analyse vide.

## Connecter un agent avec MCP {#mcp}

L’intégration C++ optionnelle utilise CyMCPSDK 0.8.0. Activez `CYDOCLAB_BUILD_MCP_SERVER` avec CMake 3.24+ pour compiler le serveur natif sur stdio pour Windows/Linux. Lancez-le avec `--input facture.pdf` ; répétez `--input` pour les autres fichiers autorisés. Configurez cet exécutable et ses arguments comme serveur MCP sur stdio dans votre agent. Ses six fonctions du cœur couvrent l’identité des documents importés, la structure et les objets PDF, ainsi que les métadonnées des images et PDF. La CLI CyToolsCore existante conserve les analyses optionnelles décrites ailleurs dans ce manuel.

Demandez à l’agent de lister les catégories d’API, de rechercher dans une catégorie, de charger le schéma choisi puis d’appeler la fonction. Les rapports volumineux peuvent être filtrés par le grep natif avec des lignes de contexte. Continuez avec le curseur du résultat conservé pour éviter de réexécuter la commande. L’hôte contrôle toujours les accès, les limites de ressources et la propriété des documents.

`--documentation-root` désigne le dossier `Documentation` installé. Il rend le guide IA et le manuel CyDoc complet découvrables, et expose explicitement le guide et le manifeste bilingue pour une lecture à la demande. Un lien d’index ne télécharge pas le document lié.

Les binaires distribués activent Code Mode et l’index documentaire embarqué par défaut. Compilez avec `CYMCP_BUILD_CODE_MODE=ON` pour le même comportement depuis les sources. L’interpréteur s’exécute dans l’application ; les scripts peuvent appeler les API enregistrées et retourner les champs sélectionnés. Utilisez `--no-code-mode` pour les appels ordinaires et `--no-documentation` pour désactiver l’index. Les documents restent lus uniquement à la demande. Les CLI sans outils dynamiques utilisent leur connexion MCP native. Aucun runtime JavaScript ne doit être installé séparément.

## Afficher un rapport avec CyUI {#ui}

Ajoutez le dépôt CyUI et le sous-dossier `ui/` au projet hôte, puis liez `CyDocLab::ui`. Fournissez la cible ImGui de l’hôte à CyUI via `CYUI_IMGUI_TARGET` lorsqu’elle existe pour partager son contexte et son backend.

1. Appelez `cydoclab::ui::register_translations()` au démarrage, avant le rendu concurrent.
2. Choisissez la langue dans CyUI ; l’anglais est la langue par défaut et `cyui::setLocale("fr")` sélectionne le français.
3. Conservez les rapports et l’état des panneaux pendant le dessin dans la frame ImGui de l’hôte.
4. Traitez les demandes de sélection d’objet renvoyées en appelant `read_pdf_object` pour le même document et la révision demandée.

L’hôte gère le chargement des fichiers, les threads de travail, les erreurs, les décisions de confiance et les textures d’aperçu. Les panneaux affichent les rapports en lecture seule. Utilisez un identifiant de panneau stable et réinitialisez l’état de sélection OCR ou visuel lors d’un changement de document ou de page. L’aperçu d’un scan doit utiliser le raster correspondant aux coordonnées du rapport.

## Choisir la frontière d’intégration {#ownership}

| Responsabilité | Responsable |
| --- | --- |
| Lecture des octets, planification des tâches et gestion des erreurs | Application hôte. |
| Analyse typée et rapports de diagnostic | Moteur CyDocLab et modules activés. |
| Dessin des panneaux dans une frame existante | Bibliothèque UI CyDocLab, avec le contexte de l’hôte. |
| Ancres de confiance, autorisation réseau et politique de preuve | Application hôte et son opérateur. |

Exécutez les analyses coûteuses hors du thread de rendu. Lisez les [conseils d’interprétation](doc:overview#interpretation) avant de présenter un constat comme une conclusion, et les [contrôles des signatures](doc:trust#signatures) pour exploiter les résultats de validation.

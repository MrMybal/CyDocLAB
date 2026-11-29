# Panneaux CyDocLab pour CyUI

[Guide d’intégration du manuel](../Documentation/Documentation.html#/fr/integration/ui) · [Principes d’interprétation](../Documentation/Documentation.html#/fr/overview/interpretation)

`CyDocLab::ui` est une bibliothèque statique C++20. Elle dessine dans une fenêtre Dear ImGui de l’application hôte. Les fonctions d’affichage reçoivent des rapports en lecture seule. L’hôte gère le chargement des documents, les tâches d’analyse, la configuration de confiance, les erreurs et l’accès au réseau.

## CMake

Ajouter CyUI et le module d’interface dans le projet hôte. Si le projet possède déjà une cible ImGui, la transmettre à CyUI via `CYUI_IMGUI_TARGET` pour partager le même contexte et le même backend.

```cmake
set(CYDOCLAB_SOURCE_DIR "/chemin/vers/CyDocLab")
set(CYUI_BUILD_DEMO OFF)
set(CYUI_BUILD_AUDIO OFF)
set(CYUI_BUILD_GALLERY OFF)
# set(CYUI_IMGUI_TARGET my_app_imgui) # Si l’hôte fournit déjà ImGui.
add_subdirectory("/chemin/vers/CyUI" cyui)

# Utiliser une installation de CyDocLab ou remplacer cette ligne par
# add_subdirectory("${CYDOCLAB_SOURCE_DIR}" cydoclab).
find_package(CyDocLab 0.1 CONFIG REQUIRED)
add_subdirectory("${CYDOCLAB_SOURCE_DIR}/ui" cydoclab-ui)
target_link_libraries(my_app PRIVATE CyDocLab::ui)
```

Les vues PDF et document fonctionnent avec le cœur seul. Ajouter les composants nécessaires à `find_package(CyDocLab ... COMPONENTS ...)` pour les exiger au moment de la configuration, ou activer les options `CYDOCLAB_WITH_*` correspondantes lors d’une compilation depuis les sources.

| Panneau | Fonction | Composant d’analyse |
| --- | --- | --- |
| Identité du document et empreinte SHA-256 | `draw_document` | Cœur |
| Révisions, objets, polices et indicateurs PDF | `draw_pdf`, `draw_pdf_object` | Cœur |
| Macros, objets incorporés et références Office | `draw_office` | `office` |
| Écarts entre texte PDF, scan et rendu | `draw_ocr` | `ocr` |
| Zones répétées et discontinuités de pixels | `draw_visual` | `visual` |
| Signatures, changements après signature, horodatages, PAdES et DSS | `draw_signatures` | `signatures` |
| Listes LOTL et TSL authentifiées | `draw_trusted_lists` | `eidas` |
| Provenance ASiC-E, horodatages et preuves de révocation | `draw_archive` | `eidas_archive` |

## Disposition des panneaux

Chaque panneau affiche un en-tête, des tuiles de synthèse et un sélecteur de vue, puis remplit la hauteur restante de la fenêtre avec une liste et un volet de détail séparés par une poignée. Les panneaux OCR et visuel affichent la page dans une vue zoomable : molette pour zoomer, glisser pour se déplacer, double-clic pour ajuster. Un clic sur une zone sélectionne le constat correspondant.

Les états (`PdfPanelState`, `OfficePanelState`, `OcrPanelState`, `VisualPanelState`, `SignaturePanelState`) conservent la vue et la sélection. L’hôte peut les modifier pour ouvrir un panneau sur un élément précis, par exemple `ocr_state.selected_block` et `ocr_state.view.focus`. `draw_signatures(id, report)` sans état garde sa sélection dans le stockage de la fenêtre ImGui.

`<cydoclab/ui_widgets.hpp>` expose les briques communes : tuiles (`stat_tiles`), volets (`split_panes`), lignes de liste (`list_row`), bouton de copie et taille lisible. `set_panel_titles(false)` masque les titres des panneaux quand l’hôte titre déjà ses vues.

## Cycle de rendu

Appeler `cydoclab::ui::register_translations()` au démarrage avant le rendu concurrent. L’hôte configure CyUI dans son contexte, puis peut choisir `cyui::setLocale("fr")`. L’anglais est la langue par défaut. Les noms de fichiers, liens, extraits et diagnostics du moteur restent affichés tels qu’ils sont fournis.

```cpp
#include <cydoclab/ui.hpp>

// État conservé par l’application pour ce panneau.
cydoclab::ui::PdfPanelState pdf_state;

// Durant une frame Dear ImGui, à partir d’un rapport déjà calculé.
if (ImGui::Begin("Document")) {
    cydoclab::ui::draw_document("identity", document);
    if (const auto request = cydoclab::ui::draw_pdf("structure", report, pdf_state)) {
        // Le choix d’un objet demande à l’hôte de récupérer sa syntaxe.
        // Utiliser read_pdf_object(document, request->object, options, request->revision).
        request_object_details(*request);
    }
    // Variante intégrée : transmettre les détails de l’objet sélectionné pour les afficher
    // dans le volet de détail, draw_pdf("structure", report, pdf_state, &object_details).
    if (selected_object && object_details) {
        cydoclab::ui::draw_pdf_object("syntax", *selected_object, *object_details);
    }
}
ImGui::End();
```

Passer un identifiant stable à chaque panneau dans une même fenêtre et conserver ses rapports en vie pendant le dessin. Créer un nouvel état de sélection OCR ou visuel lors d’un changement de document ou de page. L’hôte peut passer une `ScanPreview` qui référence sa texture du raster exact du rapport. Le panneau y trace les rectangles du constat sélectionné. Les coordonnées sont mesurées depuis le coin supérieur gauche du raster. Pour un rapport produit à partir d’une image PDF incorporée, utiliser l’image incorporée correspondante comme aperçu.

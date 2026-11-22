---
id: integration
title: Intégration C++
description: Lier le cœur ou intégrer les panneaux CyUI.
section: Intégrer
order: 4
sourceRevision: 1
---

## Lier le cœur C++20 {#core}

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE CyDocLab::cydoclab)
```

```cpp
#include <cydoclab/pdf.hpp>

const auto document = cydoclab::Document::open("facture.pdf");
const auto report = cydoclab::inspect_pdf(document);
```

Le cœur requiert qpdf 12 ou ultérieur. Les modules optionnels ajoutent PDFium, l’OCR, l’analyse visuelle, l’inspection Office, les signatures et eIDAS. Utilisez les composants CMake installés correspondants lorsque votre application en dépend.

## Afficher un rapport avec CyUI {#ui}

Ajoutez le dépôt CyUI et le sous-dossier `ui/` au projet hôte, puis liez `CyDocLab::ui`. Fournissez à CyUI la cible ImGui de l’hôte lorsqu’elle existe. Appelez `cydoclab::ui::register_translations()` au démarrage, sélectionnez la langue dans CyUI et dessinez le panneau dans une frame de l’hôte.

L’hôte gère le chargement des fichiers, les threads de travail, les décisions de confiance et les textures d’aperçu. Les panneaux affichent des rapports existants et renvoient à l’hôte la sélection d’un objet lorsque nécessaire.

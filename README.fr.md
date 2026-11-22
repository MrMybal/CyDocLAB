<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/fr/overview">Manuel hors ligne</a><br>
      <a href="https://github.com/MrMybal/CyDocLAB">Dépôt GitHub</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle">
      <strong>Analyse forensique de documents</strong><br><sub>C++20</sub>
    </td>
    <td width="300" align="right" valign="top">
      <p><sub>Licence de l’application</sub><br><a href="LICENSE"><strong>Apache-2.0</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.fr.md"><strong>0.1.0</strong></a><br><strong>EN DÉVELOPPEMENT</strong></p>
    </td>
  </tr>
</table>

<h1 align="center">CyDocLab</h1>

CyDocLab est une boîte à outils C++20 pour l’examen technique des documents. Elle produit des rapports typés sur la structure des PDF, le contenu Office, les scans et les signatures numériques.

> **En développement · 0.1.0**
>
> La version se compile depuis les sources. Consultez les [notes de version et limites](VERSION.fr.md) pour connaître les plateformes vérifiées et les fonctions disponibles.

## Utiliser CyDocLab

| Point d’entrée | Usage |
| --- | --- |
| `CyDocLab::cydoclab` | Analyser les octets des documents et intégrer les résultats dans une application native. |
| `CyDocLab::ui` | Ajouter les panneaux de rapports à une application CyUI et Dear ImGui. |
| `CyDocLab.exe` | Analyser les documents dans un espace de travail géré par CyToolsCore. |

Le moteur inventorie les révisions, objets, polices et actions PDF. Des modules optionnels signalent les écarts OCR et visuels, inventorient les macros et liens externes Office, et valident les signatures PDF, horodatages et preuves eIDAS. CyToolsCore fournit une opération d’analyse commune à l’application de bureau, à la CLI et à MCP. L’application affiche le rapport typé et enregistre un résumé JSON.

Les indicateurs s’interprètent dans leur contexte. Examinez leur emplacement, leur couverture et les diagnostics avec le document d’origine.

---

## Installation

La compilation du cœur C++20 demande CMake 3.21+ et un paquet CMake qpdf 12+. La compilation et l’application ont été vérifiées sous Windows x64. Un lanceur Linux est fourni pour les compilations configurées sous Linux.

L’application de bureau utilise aussi le dépôt CyUI, SDL3 3.2+ et un environnement Python privé en version 3.11+ avec le wheel CyToolsCore 0.14.1 adapté à la plateforme. Le module OCR charge des données de langue installées séparément. Voir le [guide de l’application](app/README.md) et les [composants optionnels et exemples C++](docs/reference.fr.md).

### Récupérer les sources

```sh
git clone https://github.com/MrMybal/CyDocLAB.git
cd CyDocLAB
```

### Compiler le cœur

Une fois qpdf accessible à CMake :

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Pour compiler l’application, activez `CYDOCLAB_BUILD_APP=ON` et renseignez `CYDOCLAB_CYUI_SOURCE_DIR` avec le chemin du dépôt CyUI. Le résultat se trouve sous `standalone/` dans le répertoire de compilation. Pour intégrer les panneaux dans un autre hôte, voir le [guide d’intégration CyUI](ui/README.md).

### Lire le manuel

Ouvrez [Documentation/Documentation.html](Documentation/Documentation.html#/fr/overview) en local avec le dossier `Documentation/` complet. Le [guide de maintenance](.CyDocBuild/README.md) décrit la régénération.

---

## Licence

CyDocLab est distribué sous [licence Apache 2.0](LICENSE). Les dépendances conservent leurs propres conditions.

| Dépendance · sources | Licence ou notices | Usage |
| --- | --- | --- |
| [qpdf](https://github.com/qpdf/qpdf) | [Apache-2.0](https://github.com/qpdf/qpdf/blob/main/LICENSE.txt) | Analyse PDF du cœur |
| [PDFium](https://pdfium.googlesource.com/pdfium/) | [Licence de type BSD et notices incluses](https://pdfium.googlesource.com/pdfium/+/refs/heads/main/LICENSE). Les [scripts de compilation Windows](https://github.com/bblanchon/pdfium-binaries) sont sous MIT. | Rendu et extraction du texte PDF optionnels |
| [Tesseract](https://github.com/tesseract-ocr/tesseract), [Leptonica](https://github.com/DanBloomberg/leptonica) | [Apache-2.0](https://github.com/tesseract-ocr/tesseract/blob/main/LICENSE), [BSD-2-Clause](https://github.com/DanBloomberg/leptonica/blob/master/leptonica-license.txt) | OCR optionnel |
| CyImageLab | Notice MIT dans son paquet installé | Analyse visuelle optionnelle |
| [miniz](https://github.com/richgel999/miniz), [pugixml](https://github.com/zeux/pugixml) | [MIT](https://github.com/richgel999/miniz/blob/master/LICENSE), [MIT](https://github.com/zeux/pugixml/blob/master/LICENSE.md) | Lecture optionnelle du ZIP et de l’XML Office |
| [OpenSSL](https://github.com/openssl/openssl), [libxml2](https://gitlab.gnome.org/GNOME/libxml2) | [Apache-2.0](https://github.com/openssl/openssl/blob/master/LICENSE.txt), [MIT](https://gitlab.gnome.org/GNOME/libxml2/-/blob/master/Copyright) | Modules de signatures et listes de confiance |
| [libcurl](https://curl.se/libcurl/) | [Licence curl](https://curl.se/docs/copyright.html) | Synchronisation et récupération de preuves optionnelles |
| [CyUI](https://github.com/MrMybal/CyUI), [Dear ImGui](https://github.com/ocornut/imgui), [CyToolsCore](https://github.com/MrMybal/CyToolsCore), [SDL](https://github.com/libsdl-org/SDL) | MIT pour CyUI, ImGui et CyToolsCore. [zlib](https://github.com/libsdl-org/SDL/blob/main/LICENSE.txt) pour SDL. | Panneaux et runtime de l’application |
| [CyDoc](https://github.com/MrMybal/CyDoc) | [MIT](.CyDocBuild/vendor/CyDoc-LICENSE.txt) | Manuel hors ligne |

[Notes de version](VERSION.fr.md) · [README anglais](README.md) · [Référence technique](docs/reference.fr.md)

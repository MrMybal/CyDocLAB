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
      <p><sub>Version</sub><br><a href="VERSION.fr.md"><strong>0.1.3</strong></a><br><strong>EN DÉVELOPPEMENT</strong></p>
    </td>
  </tr>
</table>

<h1 align="center">CyDocLab</h1>

[Intégration optionnelle CyMCPSDK 0.8.0](docs/MCP.md#français) : découverte à la demande, catégories d’API, grep natif paginé, ressources documentaires et Code Mode embarqué. Activer `CYDOCLAB_WITH_MCP` ou `CYDOCLAB_BUILD_MCP_SERVER` ; les interfaces CyToolsCore existantes restent disponibles.

CyDocLab est une boîte à outils C++20 pour l’examen technique des documents. Elle produit des rapports typés sur la structure des PDF, le contenu Office, les scans et les signatures numériques.

> **En développement · 0.1.3**
>
> Consultez les [options d’installation](#installation) et les [notes de version et limites](VERSION.fr.md) pour connaître les plateformes prises en charge et les fonctions disponibles.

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

La compilation du cœur C++20 demande CMake 3.21+ et un paquet CMake qpdf 12+. Les cibles binaires sont Windows x64 et Linux x64 (base Ubuntu 24.04, glibc 2.39+). L’utilisation graphique sous Linux demande des bibliothèques de bureau X11 ou Wayland compatibles.

L’application de bureau utilise aussi le dépôt CyUI, SDL3 3.2+ et un environnement Python privé en version 3.11+ avec le wheel CyToolsCore 0.14.1 adapté à la plateforme. Le module OCR utilise des fichiers de langue locaux ou des modèles CyModelHub partagés et vérifiés. Voir le [guide de l’application](app/README.md) et les [composants optionnels et exemples C++](docs/reference.fr.md).

### Application empaquetée

La distribution utilise le mode GitHub (HTTPS et SHA-256), sans signature de release Ed25519. Les mises à jour en ligne nécessitent des assets GitHub accessibles sans authentification ; utilisez les installateurs hors ligne ou les portables si cet accès est restreint. Les anciennes installations Ed25519 demandent la [migration par réinstallation documentée](Documentation/Documentation.html#/fr/desktop/trust-migration).

Le setup Windows et le `.run` Linux proposent le dossier `CyDocLab` et permettent de choisir une autre destination accessible en écriture. Les installations existantes gardent leur emplacement ; le `.deb` suit son organisation système. Utilisez le setup pour une installation utilisateur, ou extrayez l’archive portable dans un dossier accessible en écriture :

| Plateforme | Installateur | Copie portable |
| --- | --- | --- |
| Windows x64 | [CyDocLab-0.1.3-win-x64-setup.exe](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-win-x64-setup.exe) | [CyDocLab-0.1.3-win-x64-portable.zip](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-win-x64-portable.zip) |
| Linux x64 | [CyDocLab-0.1.3-linux-x64-setup.run](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-linux-x64-setup.run) / [.deb](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-linux-x64.deb) | [CyDocLab-0.1.3-linux-x64-portable.zip](https://github.com/MrMybal/CyDocLAB/releases/download/v0.1.3/CyDocLab-0.1.3-linux-x64-portable.zip) |

Sous Linux, rendez le setup exécutable avant de le lancer. Démarrez une copie portable avec `CyDocLab.exe` sous Windows ou `./CyDocLab.sh` sous Linux. Python est embarqué. Conservez `_cyinstall/`, `CyInstallerUpdate` et le répertoire applicatif complet ensemble ; la copie portable stocke ses données sous `data/` et les préserve pendant les mises à jour. Les modèles OCR et le service CyModelHub optionnel restent séparés.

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

Ouvrez [Documentation/Documentation.html](Documentation/Documentation.html#/fr/overview) en local avec le dossier `Documentation/` complet. Le lecteur utilise CyDoc 0.2.0 ; CyDocLab reste en version 0.1.3. La lecture ne demande ni serveur ni Node.js.

| Votre tâche | Guide |
| --- | --- |
| Examiner votre premier PDF ou une page numérisée | [Investigation guidée](Documentation/Documentation.html#/fr/quickstart/first-review) |
| Comprendre les constats et la couverture | [Guide des analyses](Documentation/Documentation.html#/fr/analysis/review-map) |
| Contrôler les signatures et la confiance | [Guide des signatures](Documentation/Documentation.html#/fr/trust/signatures) |
| Résoudre une erreur ou un résultat absent | [Dépannage](Documentation/Documentation.html#/fr/troubleshooting) |
| Intégrer le moteur ou les panneaux | [Intégration C++](Documentation/Documentation.html#/fr/integration/core) |

L’entrée **Manuel** du bureau ouvre le même lecteur dans la langue choisie pour l’application. Le [guide de maintenance](.CyDocBuild/README.fr.md) décrit la génération locale et l’entretien.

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
| [Python 3.14.10](https://www.python.org/) | [Licence PSF et notices incluses](https://docs.python.org/3.14/license.html) | Runtime privé des distributions applicatives |
| [Client CyModelHub](https://github.com/MrMybal/CyModelHub) | [MIT](https://github.com/MrMybal/CyModelHub/blob/main/LICENSE-MIT) | Recherche optionnelle des modèles OCR partagés ; le service s’installe séparément |
| [Runtime Microsoft Visual C++](https://learn.microsoft.com/visualstudio/releases/2022/redistribution) | Conditions de redistribution Microsoft | Fichiers du runtime privé inclus dans les paquets Windows |
| [CyDoc](https://github.com/MrMybal/CyDoc) | [MIT](.CyDocBuild/vendor/CyDoc-LICENSE.txt) | Lecteur du manuel hors ligne · CyDoc 0.2.0 |

[Notes de version](VERSION.fr.md) · [README anglais](README.md) · [Référence technique](docs/reference.fr.md)

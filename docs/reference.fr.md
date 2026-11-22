# Référence technique CyDocLab

Bibliothèque C++20 d’analyse forensique de documents, intégrable dans une application native. Le cœur analyse les octets du document en lecture seule et renvoie des structures C++ exploitables par l’application hôte.

## API disponible

| En-tête | Fonctions |
| --- | --- |
| `cydoclab/document.hpp` | Chargement depuis un fichier ou la mémoire, identification par signature binaire et empreinte SHA-256. |
| `cydoclab/pdf.hpp` | Inventaire des objets PDF, des ressources de police par page, des déclarations de signature et des actions. Chronologie des révisions retrouvées et lecture de la syntaxe d’un objet dans une révision. |
| `cydoclab/pdf_view.hpp` | Module PDFium optionnel. Rendu BGRA et extraction du texte avec coordonnées PDF, police et mode de rendu, y compris le texte invisible. |
| `cydoclab/ocr.hpp` | Module OCR optionnel. Reconnaissance d’une image et comparaison spatiale du texte PDF avec le scan isolé et la page affichée. |
| `cydoclab/visual.hpp` | Module visuel optionnel. Régions d’encre similaires et ruptures locales du bruit ou de la grille de blocs sur les scans aplatis. |
| `cydoclab/office.hpp` | Module Office optionnel. Inventaire statique des projets VBA, des feuilles Excel 4.0, des objets incorporés et des références externes. |
| `cydoclab/pdf_signatures.hpp` | Module optionnel de validation des signatures PDF, des horodatages RFC 3161, de DocMDP et FieldMDP, et des preuves à long terme PAdES-LT/LTA. |
| `cydoclab/eidas.hpp` | Authentification des listes LOTL/TSL et qualification historique des certificats et des autorités d’horodatage. |
| `cydoclab/eidas_sync.hpp` | Rafraîchissement des listes, cache persistant et rotation des certificats de signature de la LOTL. |
| `cydoclab/eidas_archive.hpp` | Vérification hors ligne du XML original d’une TSL clôturée et de ses horodatages ASiC-E. |
| `cydoclab/model.hpp` | Description d’un modèle externe, vérification du fichier téléchargé par blocs et lecture en mémoire avec contrôle SHA-256. |
| `cydoclab/ui.hpp` | Panneaux CyUI réutilisables. La cible séparée `CyDocLab::ui` affiche les documents et les rapports produits par les modules disponibles. |

Les révisions sont ordonnées de la plus ancienne à la plus récente. `end_offset` permet de retrouver le préfixe de la révision dans les octets originaux. Les changements d’objets décrivent l’évolution des références croisées. Un emplacement différent peut donc être signalé même si le contenu a été réécrit à l’identique. `revision_history_complete` indique si la chaîne accessible dans le fichier a pu être suivie jusqu’à son premier état.

Les indicateurs PDF sont des observations statiques, avec référence d’objet et chemin dans le dictionnaire. Une action, une couche de texte invisible ou une révision peut avoir un usage légitime. L’inspecteur de structure relève le `ByteRange` déclaré. Le module `CyDocLab::signatures` vérifie ensuite la signature et les certificats.

## Compiler

La compilation requiert CMake 3.21 ou plus récent, un compilateur C++20 et le paquet CMake de qpdf 12 ou ultérieur. Sur Windows, lancer les commandes dans un terminal développeur Visual Studio adapté à l’architecture. Pour le paquet Windows précompilé de qpdf, utiliser une configuration Release compatible avec son runtime C++. [Versions de qpdf](https://github.com/qpdf/qpdf/releases)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/chemin/vers/qpdf
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /chemin/vers/installation
```

Pour compiler le module de rendu, ajouter `-DCYDOCLAB_WITH_PDFIUM=ON -DPDFium_DIR=/chemin/vers/pdfium`. Utiliser une distribution récente de PDFium avec un paquet CMake exposant la cible `pdfium` et l’API `FPDFPageObj_SetIsActive`, compilée sans V8 ni XFA. Le rendu et l’extraction sont statiques. Le module gère le cycle de vie de PDFium et sérialise ses propres appels. [Binaires PDFium sans V8](https://github.com/bblanchon/pdfium-binaries)

`-DCYDOCLAB_WITH_OCR=ON` active également PDFium. Ajouter au `CMAKE_PREFIX_PATH` les préfixes CMake de Tesseract 5, de Leptonica et d’utf8proc. Pour exécuter le test d’intégration, ajouter `-DCYDOCLAB_TEST_TESSDATA=/chemin/vers/tessdata` avec `eng.traineddata`. Le test français s’exécute également si `fra.traineddata` est disponible. Les données de langue sont téléchargées séparément. [Tesseract 5](https://github.com/tesseract-ocr/tesseract) · [utf8proc](https://github.com/JuliaStrings/utf8proc) · [Modèles tessdata_fast](https://github.com/tesseract-ocr/tessdata_fast)

`-DCYDOCLAB_WITH_VISUAL=ON` active PDFium et le module d’analyse visuelle. Ajouter le préfixe d’installation de CyImageLab 0.1.0 au `CMAKE_PREFIX_PATH`. Sa compilation de base suffit pour le décodage des images et le calcul du résidu de bruit. Les méthodes de ce module fonctionnent sans modèle IA.

`-DCYDOCLAB_WITH_OFFICE=ON` active l’inspection Office. Ajouter les préfixes CMake de miniz et de pugixml au `CMAKE_PREFIX_PATH`. Le module utilise le ZIP et l’XML en mémoire ainsi qu’un lecteur CFB pour les anciens formats et les projets VBA. [miniz](https://github.com/richgel999/miniz) · [pugixml](https://github.com/zeux/pugixml)

`-DCYDOCLAB_WITH_SIGNATURES=ON` active la validation PDF avec la bibliothèque Crypto d’OpenSSL 3. Indiquer `OPENSSL_ROOT_DIR` si CMake ne détecte pas l’installation. Sous Windows, avec une bibliothèque OpenSSL statique, ajouter `-DOPENSSL_USE_STATIC_LIBS=ON`. [OpenSSL](https://www.openssl-library.org/source/)

`-DCYDOCLAB_WITH_EIDAS=ON` active la validation des signatures et ajoute libxml2 2.14 ou ultérieur au module. La distribution de CyDocLab ne contient aucune copie des listes de confiance ni des certificats d’amorçage. [libxml2](https://gnome.pages.gitlab.gnome.org/libxml2/)

`-DCYDOCLAB_WITH_EIDAS_SYNC=ON` active aussi la synchronisation des listes et utilise libcurl 7.85 ou ultérieur. [libcurl](https://curl.se/libcurl/)

`-DCYDOCLAB_WITH_EIDAS_ARCHIVE=ON` active la vérification des archives ASiC-E et ajoute miniz aux dépendances du module eIDAS. [miniz](https://github.com/richgel999/miniz)

`-DCYDOCLAB_WITH_EIDAS_REVOCATION_FETCH=ON` active ASiC-E et la récupération HTTP des CRL et réponses OCSP avec libcurl. Le fournisseur d’archives et le cache local sont disponibles avec le module ASiC-E seul.

La compilation produit une bibliothèque statique par défaut. `-DBUILD_SHARED_LIBS=ON` produit des bibliothèques partagées. Rendre les dépendances dynamiques accessibles au lancement de l’application et accompagner les dépendances distribuées de leurs licences et notices.

## Intégrer dans une application

Utiliser `add_subdirectory` sur le projet source ou importer le paquet installé. Pour une installation statique, fournir également les préfixes des dépendances à CMake.

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE CyDocLab::cydoclab)
```

```cpp
#include <cydoclab/cydoclab.hpp>
#include <iostream>

int main() {
    const auto document = cydoclab::Document::open("document.pdf");
    const auto report = cydoclab::inspect_pdf(document);
    std::cout << report.sha256 << '\n' << report.revisions.size() << '\n';
}
```

Si le paquet a été compilé avec PDFium, lier également `CyDocLab::pdfium` et inclure `<cydoclab/pdf_view.hpp>`. Les numéros de page commencent à 1 et les indices de révision à 0. Les erreurs de lecture, de format, de mot de passe et de limites sont exposées par `cydoclab::Error`. Le traitement de documents non fiables dans un service peut être exécuté dans un processus isolé par l’application hôte.

## Comparer le texte d’un PDF au scan

Lier `CyDocLab::ocr` et inclure `<cydoclab/ocr.hpp>`. `recognize_text` accepte une vue sur des pixels gris, RGB ou BGRA. `compare_pdf_scan` accepte une page de PDF et isole ses objets image, y compris les images dans des objets Form. Le module applique l’OCR à cette image du scan et à la page complète, puis rapproche les mots reconnus des blocs natifs dans les mêmes coordonnées de rendu.

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS ocr)
target_link_libraries(my_app PRIVATE CyDocLab::ocr)
```

```cpp
#include <cydoclab/ocr.hpp>

const auto input = cydoclab::Document::open("scan.pdf");
cydoclab::PdfScanOptions options;
options.ocr.model_directory = "models/tessdata";
options.ocr.languages = "fra+eng";
const auto report = cydoclab::compare_pdf_scan(input, 1, options);
```

Le rapport contient l’empreinte du document, la résolution, les mots OCR et leur confiance. Chaque bloc expose sa zone en pixels, son texte natif, les textes OCR correspondants et la proportion de pixels modifiés. Le rapprochement normalise la casse, les espaces et les variantes Unicode tout en conservant les chiffres et la ponctuation. Une différence dans une couche invisible est identifiée séparément. Un ajout ou un remplacement visible requiert une variation des pixels et une lecture OCR de la page complète qui confirme le texte natif. Une zone de scan insuffisamment couverte ou mal reconnue peut rester indéterminée.

La méthode cible les PDF qui conservent une image de scan et des objets de texte distincts. Un PDF aplati reste exploitable par OCR, avec des blocs comparables seulement lorsque du texte natif est disponible. Les résultats servent à localiser les zones à examiner.

## Examiner un scan aplati

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS visual)
target_link_libraries(my_app PRIVATE CyDocLab::visual)
```

```cpp
#include <cydoclab/visual.hpp>

const auto reference = cydoclab::Document::open("reference.pdf");
const auto questioned = cydoclab::Document::open("piece.pdf");
const auto report = cydoclab::analyze_pdf_visual_scan(questioned, 1);
const auto pairs = cydoclab::compare_pdf_visual_scans(reference, 1, questioned, 1);
```

`analyze_visual_scan` accepte aussi un fichier image décodable par CyImageLab, par exemple JPEG ou PNG, ou une vue sur des pixels gris. `compare_visual_scans` cherche des régions dupliquées entre deux images. Chaque paire contient deux rectangles et une similarité de forme. La recherche sélectionne des régions d’encre connectées, normalise leur taille et corrige une légère rotation quand l’orientation dominante est exploitable. Les logos, tampons et autres éléments graphiques réutilisés peuvent produire les mêmes correspondances qu’une signature copiée. Une duplication dont la seconde occurrence se trouve dans une autre pièce se recherche avec une comparaison entre pièces.

Les mesures de pixels comparent chaque tuile aux tuiles voisines. Le résidu de bruit est mesuré sur les zones claires et peu texturées du papier. L’analyse de la grille mesure l’intensité et le décalage des discontinuités de période 8 pixels. Le rapport précise les mesures et leur référence locale. Un PDF composé d’une image opaque couvrant la page permet de mesurer sa grille native. Pour une page analysée à partir de son rendu, les mesures de grille sont désactivées, car le rendu peut déplacer ces discontinuités.

Les rectangles utilisent les dimensions du raster indiqué dans le rapport, avec une origine en haut à gauche et des coordonnées droite et basse exclusives. Les plafonds de régions et de résultats signalent une recherche partielle quand ils sont atteints. Une région de faible contraste, fragmentée ou fortement transformée peut échapper au rapprochement.

## Inspecter un document Office

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS office)
target_link_libraries(my_app PRIVATE CyDocLab::office)
```

```cpp
#include <cydoclab/office.hpp>

const auto input = cydoclab::Document::open("classeur.xlsm");
const auto report = cydoclab::inspect_office(input);
```

Dans les paquets Open XML Word, Excel et PowerPoint, le lecteur rapproche les types de contenus, les relations et les parties présentes. Il cherche le flux `VBA/dir` dans les projets VBA, repère les feuilles Excel 4.0 déclarées et restitue leur nom et leur visibilité si le classeur XML les expose. Pour les anciens fichiers CFB, le module relève les marqueurs VBA et OLE et examine les feuilles Excel 4.0 dans les classeurs BIFF5 et BIFF8. Les noms automatiques, comme `Auto_Open`, sont signalés dans les classeurs XML et BIFF8. [MS-CFB](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-cfb/bc33425a-fbb9-4f73-911f-2662c7a14060) · [MS-OFFMACRO](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-offmacro/b8bee527-ef5a-4734-bb8c-6eae4166b6c9) · [MS-XLS — noms définis](https://learn.microsoft.com/en-us/openspecs/office_file_formats/ms-xls/d148e898-4504-4841-a793-ee85f3ea9eef)

Le rapport indique la partie, l’identifiant de relation ou l’offset du flux source. Les signaux sur les références externes décrivent notamment les modèles liés, les objets OLE liés, les chemins réseau, les hôtes numériques et les extensions exécutables. Les destinations et les objets sont traités comme des données inertes. Les objets incorporés sont inventoriés au niveau du document qui les contient. [MS-OLEDS](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-oleds/e0dc105e-77f1-4072-a938-9aa516dc43e9)

Les couvertures des macros, objets et liens sont indiquées séparément. Dans les anciens classeurs BIFF, l’inventaire couvre les références de classeur et les hyperliens dont la destination est une chaîne, une URL ou un chemin de fichier ANSI. Le lecteur CFB relève aussi les marqueurs OLE liés. Dans un `.ppt`, l’inspection des macros se limite aux marqueurs des flux CFB. Dans un `.xlsb`, les parties de feuilles de macros sont identifiées et les noms binaires restent hors de la couverture. Le chiffrement et les limites de lecture peuvent aussi rendre une couverture partielle ou indisponible. La présence d’un projet, d’une feuille ou d’un signal demande une revue du contexte. [MS-XLS — hyperliens](https://learn.microsoft.com/en-us/openspecs/office_file_formats/ms-xls/f0b9de34-b147-4f96-a1a3-ac21f6fd48fa)

## Valider les signatures PDF

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS signatures)
target_link_libraries(my_app PRIVATE CyDocLab::signatures)
```

```cpp
#include <cydoclab/pdf_signatures.hpp>

const auto file = cydoclab::Document::open("contrat-signe.pdf");
cydoclab::PdfSignatureOptions options;
options.trusted_pem_files = {"autorites-de-confiance.pem"};
const auto report = cydoclab::validate_pdf_signatures(file, options);
```

La validation vérifie le lien entre `ByteRange` et le champ `Contents`, puis les signatures CMS détachées `adbe.pkcs7.detached` et `ETSI.CAdES.detached`. Pour CAdES, elle contrôle aussi l’attribut qui lie la signature au certificat du signataire. L’intégrité, la couverture, la validité dans le temps, la chaîne de confiance et la révocation ont chacune leur état. [PDF Association — signatures](https://pdf-issues.pdfa.org/32000-2-2020/clause12.html) · [OpenSSL — CMS_verify](https://docs.openssl.org/3.5/man3/CMS_verify/)

La chaîne est vérifiée à l’instant d’analyse, ou à l’instant fourni dans `validation_time`, à partir des certificats de confiance PEM ou des chemins OpenSSL explicitement activés. Les certificats intermédiaires PEM et les certificats du DSS peuvent compléter ceux du CMS. La révocation affichée dans `signers` utilise les CRL PEM locales. Le rapport historique `pades` utilise les preuves de révocation embarquées. [OpenSSL — X509_verify_cert](https://docs.openssl.org/3.5/man3/X509_verify_cert/)

Pour une signature liée à une révision récupérée, le rapport indique les révisions suivantes et les objets ajoutés, remplacés ou supprimés. Les octets ajoutés restent comptés même si aucune révision ultérieure ne peut être reconstruite. L’inventaire inclut les signatures retrouvées dans les anciennes révisions et indique si le dernier état les référence encore dans un champ.

`doc_mdp_status` et `doc_mdp_revisions` indiquent si les modifications respectent la permission certifiée dans le catalogue de la révision signée. Le niveau P=1 interdit les modifications du document. Le niveau P=2 permet de remplir les formulaires, d’ajouter une signature et d’instancier des modèles de page. Le niveau P=3 permet également les opérations sur les annotations. L’analyse couvre les structures de formulaire et d’annotation usuelles, les ajouts isolés de DSS et les ajouts isolés d’horodatages de document vérifiés. Un changement visible peut être autorisé par P=3, par exemple l’ajout d’un tampon. Les listes de champs indirectes et certains objets partagés peuvent rendre le verdict `indeterminate`. [PDF Association — DocMDP et permissions](https://pdf-issues.pdfa.org/32000-2-2020/clause12.html) · [pyHanko — analyse des révisions](https://docs.pyhanko.eu/en/latest/lib-guide/validation/diff-analysis.html)

Pour une page insérée avec `TemplateInstantiated`, CyDocLab recherche le modèle dans les arbres de noms `Templates` et `Pages` de la révision certifiée. Il compare le contenu, les ressources, les attributs de page et les annotations, y compris les widgets copiés dans un nouveau groupe de champs. `template_instances` donne le nom du modèle et les références des deux pages. L’insertion doit préserver l’ordre des pages existantes et la cohérence de l’arbre. Les superpositions sur une page existante et les montages complexes de widgets partagés restent hors de cette vérification. [ISO 32000-1, sections 12.7.6 et 12.8.2.2](https://opensource.adobe.com/dc-acrobat-sdk-docs/standards/pdfstandards/pdf/PDF32000_2008.pdf) · [Adobe Acrobat SDK — modèles](https://developer.adobe.com/acrobat-pdfl-sdk/guides/jsdevguide/js-dev-templates)

`field_mdp_policy`, `field_mdp_status` et `field_mdp_revisions` exposent la règle `All`, `Include` ou `Exclude` et ses effets. La règle est lue dans la transformation FieldMDP de la signature ou dans le dictionnaire `Lock` du champ de signature authentifié. Une liste peut viser un groupe et ses descendants par nom complet. Le rapport relève les modifications de valeur, de propriétés, de widgets et d’apparence ainsi que les ajouts, remplacements et suppressions. Une modification suivie d’une restauration reste visible. DocMDP et FieldMDP ont chacun leur verdict. Un remplissage autorisé par DocMDP peut violer le verrou FieldMDP d’une signature. Une règle ambiguë ou une structure XFA peut rendre la comparaison indéterminée. [ISO 32000-1, section 12.8.2.4](https://opensource.adobe.com/dc-acrobat-sdk-docs/standards/pdfstandards/pdf/PDF32000_2008.pdf) · [PDF Association — noms de champs](https://pdf-issues.pdfa.org/32000-2-2020/clause12.html)

`timestamps` rend compte des jetons de document `ETSI.RFC3161`, des jetons incorporés aux attributs CMS de signature et des jetons `VRI/TS`. L’empreinte du jeton doit correspondre aux octets du `ByteRange` ou à la valeur cryptographique du signataire CMS selon le type de jeton. La validation contrôle le CMS, le lien ESS avec le certificat de l’autorité d’horodatage et l’usage de clé réservé à l’horodatage. Le rapport expose la date UTC, l’identifiant de politique de l’autorité, le numéro de série et la chaîne de confiance de l’autorité à la date du jeton. Les contrôles locaux et historiques sont décrits par `certificate` et `historical_chain`. [RFC 3161](https://www.rfc-editor.org/rfc/rfc3161.html) · [RFC 5816](https://www.rfc-editor.org/rfc/rfc5816.html)

### Examiner les preuves PAdES-LT et PAdES-LTA

`dss_evidence` inventorie les certificats, CRL, réponses OCSP DER et jetons `VRI/TS` des révisions récupérées. Chaque entrée indique son empreinte SHA-256, sa référence d’objet, ses révisions et ses éventuelles associations VRI. Les tableaux globaux du DSS fournissent les preuves utilisées pour les verdicts LT et LTA. Les ancres de confiance viennent de la configuration de l’application. [ETSI EN 319 142-1, sections 5.4.2 et 6](https://www.etsi.org/deliver/etsi_en/319100_319199/31914201/01.03.01_60/en_31914201v010301p.pdf)

`pades.lt` vérifie une chaîne CAdES à une date étayée par un horodatage. `signer_chains` donne la date retenue et les indices des preuves pour chaque certificat hors ancre. Une CRL doit provenir du bon émetteur. Une réponse OCSP doit correspondre au certificat et à son émetteur, être signée par un répondant habilité et être applicable à la date évaluée. Le traitement est hors ligne. La durée maximale pour OCSP sans `nextUpdate` est configurable et vaut 24 heures par défaut. [RFC 5280](https://www.rfc-editor.org/rfc/rfc5280.html) · [RFC 6960](https://www.rfc-editor.org/rfc/rfc6960.html)

Une CRL delta est combinée à une CRL complète compatible selon leurs numéros, leur émetteur, leur clé, leur portée et leurs dates. `revocation_evidence` référence les deux listes utilisées. La vérification des CRL indirectes compare les points de distribution, contrôle la chaîne du signataire de la CRL jusqu’à la même ancre de confiance et suit l’émetteur effectif de chaque entrée via `certificateIssuer`. Un statut positif requiert la couverture de tous les motifs de révocation applicables. La révocation du signataire délégué d’une CRL est contrôlée avec des CRL directes, y compris les paires base-delta compatibles. [RFC 5280, sections 5.2.4, 5.3.3 et 6.3.3](https://www.rfc-editor.org/rfc/rfc5280.html)

Un jeton `VRI/TS` est associé à une signature par la clé VRI du `Contents` complet, remplissage compris. L’empreinte RFC 3161 doit correspondre à la valeur d’un seul signataire CMS. Son rapport indique `kind = vri_signature_value`, la référence DSS et le résultat du contrôle de confiance historique. Une entrée qui contient aussi `TU` ne fournit pas d’horodatage recevable. La preuve VRI/TS a son propre résultat. Le niveau LT de référence ETSI utilise un attribut d’horodatage de signature ou un horodatage de document. [ETSI EN 319 142-1, sections 5.4.2.3 et 6](https://www.etsi.org/deliver/etsi_en/319100_319199/31914201/01.03.01_60/en_31914201v010301p.pdf)

`pades.lta` recherche un horodatage de document qui couvre la signature et les preuves DSS retenues. Un horodatage ultérieur peut prolonger la confiance dans un ancien jeton s’il couvre ses preuves pendant la période où son autorité reste valide. Le dernier jeton utilisé doit pouvoir être vérifié à la date d’analyse avec les données embarquées disponibles. Le rapport indique les révisions scellées et si l’une d’elles couvre le fichier actuel. [ETSI EN 319 142-1, sections 5.4.3 et 6](https://www.etsi.org/deliver/etsi_en/319100_319199/31914201/01.03.01_60/en_31914201v010301p.pdf)

`verified` décrit les preuves vérifiées par cette API. Un verdict `indeterminate` signale des preuves insuffisantes. Les politiques de confiance ou d’obsolescence propres à une organisation demandent une validation complémentaire.

### Vérifier le statut qualifié eIDAS

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS eidas)
target_link_libraries(my_app PRIVATE CyDocLab::signatures)
```

```cpp
#include <cydoclab/pdf_signatures.hpp>

cydoclab::EidasTrustOptions lists;
lists.lotl_xml = "eu-lotl.xml";
lists.lotl_signer_sha256 = configured_lotl_signer_fingerprints;
lists.national_lists.push_back({"tl-fr_v6.xml", "https://messervices.cyber.gouv.fr/visas/tl-fr_v6.xml"});

cydoclab::PdfSignatureOptions options;
options.eidas_trust = std::make_shared<const cydoclab::EidasTrustStore>(
    cydoclab::EidasTrustStore::load(lists));
options.trusted_pem_files = {"trusted-anchors.pem"};
options.crl_pem_files = {"issuer-crls.pem"};
const auto report = cydoclab::validate_pdf_signatures(
    cydoclab::Document::open("contrat-signe.pdf"), options);
```

`configured_lotl_signer_fingerprints` contient les empreintes SHA-256 des certificats DER publiées au Journal officiel de l’Union européenne, sous forme de 64 caractères hexadécimaux. L’application fournit les fichiers XML locaux et renouvelle cette configuration lors d’une rotation. `pointers()` expose les URL nationales et les empreintes authentifiées par la LOTL. `load()` vérifie les signatures XML des listes v5 et v6, la correspondance entre chaque TSL et son pointeur, et l’intervalle de publication. Les numéros de séquence minimaux configurables permettent de refuser les versions antérieures à un état déjà observé. `lists_as_of` fixe la date de vérification des listes et vaut la date UTC actuelle par défaut. Tout le traitement est effectué hors ligne. [Journal officiel C/2026/1944](https://eur-lex.europa.eu/eli/C/2026/1944/oj) · [ETSI TS 119 612](https://www.etsi.org/deliver/etsi_ts/119600_119699/119612/02.04.01_60/ts_119612v020401p.pdf)

`assess_certificate()` accepte aussi un certificat DER et ses intermédiaires en dehors d’un PDF. L’API recherche le service applicable dans la liste nationale, établit son lien cryptographique avec le certificat et consulte le statut et le périmètre du service à la date demandée. Pour les certificats de signature, de cachet ou d’authentification de site, le début de validité du certificat sert de date de référence pour l’émission. Les critères de politique de certificat et d’usage de clé, les déclarations QC et les qualificateurs de type et de QSCD sont pris en compte. Une identité de service sans certificat exploitable, un historique ambigu à la date évaluée ou un critère applicable non pris en charge peut donner `indeterminate`. [ETSI TS 119 615](https://www.etsi.org/deliver/etsi_ts/119600_119699/119615/01.03.01_60/ts_119615v010301p.pdf)

Le verdict et ses preuves figurent dans `PdfSigningCertificate::eidas`. Le certificat de l’autorité d’horodatage est évalué à la date `genTime` du jeton RFC 3161 vérifié. Pour le signataire PDF, la bibliothèque retient la première preuve d’existence vérifiée, issue d’un horodatage de signature, d’un `VRI/TS` lié à sa valeur cryptographique ou d’un horodatage qui couvre sa révision. La confiance dans cette date s’appuie sur la chaîne et la révocation du jeton, vérifiées par les preuves PAdES ou par les certificats et CRL locaux. L’heure indiquée par le signataire ne suffit pas à établir une date. La qualification du certificat et les résultats d’intégrité, de confiance et de révocation restent accessibles séparément.

### Synchroniser la LOTL et les TSL

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS eidas_sync)
target_link_libraries(my_app PRIVATE CyDocLab::signatures)
```

```cpp
#include <cydoclab/eidas_sync.hpp>
#include <cydoclab/pdf_signatures.hpp>

cydoclab::EidasSyncOptions sync;
sync.cache_directory = application_data_directory / "eidas";
sync.official_journal_url = "https://eur-lex.europa.eu/eli/C/2026/1944/oj";
sync.lotl_signer_sha256 = configured_lotl_signer_fingerprints;
sync.territories = {"FR", "DE", "AT"};

auto snapshot = cydoclab::EidasTrustCache::synchronize(sync);
cydoclab::PdfSignatureOptions options;
options.eidas_trust = std::make_shared<const cydoclab::EidasTrustStore>(std::move(snapshot.trust));
```

`synchronize()` vérifie le cache au premier appel et le rafraîchit à la demande lorsqu’il arrive à échéance. L’intervalle par défaut est de 12 heures, limité par les dates de prochaine mise à jour signées. Une application peut réutiliser le magasin immuable pour plusieurs PDF et planifier le prochain appel avec `next_refresh`. Le mode `force` déclenche une tentative immédiate. Le mode `cache_only` vérifie le cache sans accès réseau. Une sélection explicite exige toutes les TSL demandées. Une sélection vide tente de charger toutes les TSL XML référencées et signale dans `national_failures` les territoires dont la mise à jour a échoué. Elle peut réutiliser une TSL encore valide et autorisée par la nouvelle LOTL.

La bibliothèque publie un ensemble cohérent de listes dans un fichier remplacé atomiquement, sous verrou interprocessus. Elle conserve les séquences acceptées par territoire, y compris après un changement d’URL ou une modification de la sélection. Une ancienne séquence, un contenu différent au même numéro ou la suppression d’un pivot déjà accepté pour la même publication est rejeté. En cas d’échec, `refresh_error` décrit la tentative et un cache encore valide peut être réutilisé. Le délai de nouvelle tentative vaut 15 minutes par défaut. Le répertoire du cache doit être persistant et réservé à l’application.

Les pivots sont vérifiés en ordre chronologique, à leur date de publication, depuis les empreintes de la publication du Journal officiel configurée. Les URL de pivots sont limitées au répertoire HTTPS de la LOTL et aux répertoires explicitement autorisés. Les TSL sont téléchargées depuis les URL signées de la LOTL authentifiée, y compris les pointeurs nationaux qui publient encore en HTTP. Le transport intégré vérifie TLS et accepte jusqu’à trois redirections HTTPS du même hôte pour une TSL nationale, avec ou sans préfixe `www.`. Un transport fourni par l’application peut aussi être injecté. `newer_official_journal_url` signale une nouvelle publication référencée. L’application doit configurer les empreintes officielles de cette publication si la Commission réinitialise la chaîne et retire la référence précédente. [Commission européenne — mécanisme des pivots](https://ec.europa.eu/tools/lotl/pivot-lotl-explanation.html)

### Vérifier une signature avec une TSL clôturée

Une TSL nationale authentifiée avec un élément `NextUpdate` vide est utilisable à titre historique. Dans `EidasListEvidence`, `historical_through` indique le dernier instant couvert, inclus, à partir de la date de publication signée. `next_update` vaut alors `std::chrono::sys_seconds::max()`. La bibliothèque applique aussi les dates de retrait ou d’expiration propres à chaque service. Une date d’analyse postérieure à la clôture peut donc servir à vérifier un document dont la preuve d’existence est antérieure à la clôture. [ETSI TS 119 612, section 5.3.15](https://www.etsi.org/deliver/etsi_ts/119600_119699/119612/02.04.01_60/ts_119612v020401p.pdf)

La dernière TSL britannique porte le code `UK`. Elle est accessible en sélectionnant `sync.territories = {"UK"}` ou en chargeant le XML publié par la Commission avec son pointeur LOTL. Sa couverture va jusqu’au 31 décembre 2020 à 22 h 59 min 59 s UTC. Le XML publié peut avoir été resigné bien après cette date. `archive_signing_time` expose l’heure protégée par XAdES et liée au certificat du sceau. Pour un certificat ou un PDF, utiliser la date historique comme référence de qualification et une date de vérification des listes postérieure au sceau. [Règles de la TSL finale britannique](https://uri.etsi.org/trstsvc/trustedlist/schemerules/uk/)

Quand l’historique contient un `X509SKI`, il peut être rattaché à un certificat authentifié du même service. La chaîne du signataire est ensuite vérifiée à la date demandée. Le cache peut accepter un nouveau sceau sur le même numéro de séquence lorsque le contenu XML canonique de l’archive est identique. Une archive reste admise dans le cache tant que la LOTL authentifiée en autorise la source.

### Vérifier le XML original d’une TSL dans une archive ASiC-E

```cmake
find_package(CyDocLab 0.1 CONFIG REQUIRED COMPONENTS eidas_archive)
target_link_libraries(my_app PRIVATE CyDocLab::signatures)
```

```cpp
#include <cydoclab/eidas_archive.hpp>
#include <cydoclab/pdf_signatures.hpp>

cydoclab::EidasArchiveOptions archive_options;
archive_options.expected_territory = "UK";
archive_options.historical_lotl_signer_sha256 = trusted_historical_lotl_fingerprints;
archive_options.timestamp_trust = independently_loaded_tsa_trusted_lists;

const auto archive = cydoclab::Document::open("Final_EU_TSL-UKsigned-timestamped-archival.sce");
const auto report = cydoclab::validate_eidas_archive(archive, archive_options);
if (report.historical_trust) {
    cydoclab::PdfSignatureOptions pdf_options;
    pdf_options.eidas_trust = std::make_shared<const cydoclab::EidasTrustStore>(*report.historical_trust);
    // Utiliser pdf_options avec validate_pdf_signatures().
}
```

`historical_lotl_signer_sha256` contient les empreintes des certificats autorisés pour les deux LOTL historiques. Les empreintes proviennent d’une source externe de confiance, par exemple le Journal officiel applicable à l’époque. Pour les autorités d’horodatage, fournir un magasin eIDAS authentifié indépendamment ou des ancres via `timestamp_trusted_pem_files`. Des intermédiaires et CRL peuvent accompagner les ancres PEM. [Publication historique au Journal officiel de l’UE](https://eur-lex.europa.eu/legal-content/EN/TXT/?uri=uriserv%3AOJ.C_.2019.276.01.0001.01.ENG)

Le validateur suit le profil de préservation à trois XML de la TSL finale britannique. Il vérifie les signatures XML des deux LOTL, l’encadrement de la date de clôture et l’autorisation du signataire national dans les deux listes. Il contrôle aussi les empreintes des manifestes, l’empreinte RFC 3161 de chaque manifeste et la couverture chronologique des jetons antérieurs. Les signatures CMS et leur lien ESS sont vérifiés à `genTime`. `original_xml` contient les octets exacts de la TSL nationale authentifiée. [Règles de la TSL finale britannique](https://uri.etsi.org/trstsvc/trustedlist/schemerules/uk/) · [ETSI EN 319 162-1](https://www.etsi.org/deliver/etsi_en/319100_319199/31916201/01.01.01_60/en_31916201v010101p.pdf)

`status` porte sur la provenance et l’intégrité de l’archive ainsi que sur la confiance dans les autorités d’horodatage. `revocation_status` indique la couverture de la révocation à la date des jetons à partir des CRL et réponses OCSP authentifiées. Une archive peut avoir un statut de provenance `verified` avec une révocation `indeterminate` si les éléments disponibles sont incomplets. Une erreur structurelle ou une empreinte de manifeste invalide déclenche une exception `Error`.

#### Récupérer des preuves de révocation historiques

```cpp
auto& recovery = archive_options.revocation_recovery;
recovery.cache_directory = "cache/asic-revocation";
recovery.historical_provider = [&repository](const cydoclab::EidasHistoricalRevocationQuery& query) {
    return repository.find_revocation_artifacts(query.certificate_sha256, query.issuer_sha256, query.generation_time);
};
```

L’application hôte peut relier `historical_provider` à son fonds d’archives ou à celui d’un prestataire. La fonction renvoie des `EidasRevocationArtifact` contenant des CRL ou des `OCSPResponse` complets en DER. La requête fournit aussi les certificats DER et les URL de révocation. La bibliothèque appelle le fournisseur pour les certificats dont le statut reste indéterminé après vérification des preuves disponibles et du cache.

Avec le composant CMake `eidas_revocation_fetch`, `allowed_network_origins` permet également d’interroger les points de distribution CRL et OCSP des certificats par HTTP(S). Fournir les origines autorisées avec leur schéma et leur port éventuel, par exemple `https://pki.example.org`. La liste est vide par défaut. Les requêtes ont des limites configurables de temps, de taille et de nombre, et les redirections sont désactivées. `max_requests` est partagé entre les jetons de l’archive.

Le cache associe les preuves utilisées au certificat, à son émetteur et à `genTime`. Chaque relecture vérifie à nouveau la signature, l’autorité émettrice, le périmètre et les dates de la preuve. `recovered_revocation_evidence` expose l’origine et l’empreinte SHA-256 des preuves utilisées pour chaque jeton. Une réponse actuelle qui ne couvre pas `genTime` laisse le statut indéterminé. La couverture historique dépend des éléments conservés par le prestataire ou les archives. [RFC 5280](https://www.rfc-editor.org/rfc/rfc5280.html) · [RFC 6960](https://www.rfc-editor.org/rfc/rfc6960.html)

## Intégrer les panneaux CyUI

Le module [`ui/`](../ui/README.md) fournit des panneaux C++20 à placer dans une fenêtre Dear ImGui de l’application hôte. Le cœur de CyDocLab se compile indépendamment de ce module. L’application choisit les traitements, fournit les rapports et possède le contexte ImGui ainsi que les textures d’aperçu.

## Application autonome

Le dossier [`app/`](../app/README.md) assemble le moteur C++20 et les panneaux CyUI dans une application SDL3. CyToolsCore 0.14.1 gère les jobs, les copies privées des entrées et l’export JSON. L’application et la CLI soumettent les analyses au même handler. La compilation du cœur et l’intégration des panneaux suivent leurs parcours habituels.

```powershell
cmake -S . -B build/desktop -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCYDOCLAB_BUILD_APP=ON -DCYDOCLAB_CYUI_SOURCE_DIR=/chemin/vers/CyUI `
  "-DCMAKE_PREFIX_PATH=CHEMIN_QPDF;CHEMIN_SDL3"
cmake --build build/desktop --target CyDocLab
```

Activer les options `CYDOCLAB_WITH_*` et déclarer leurs dépendances pour proposer davantage de modes. Le résultat est assemblé dans `build/desktop/standalone`. Installer CyToolsCore dans le runtime Python privé avant de lancer l’application. [Installation et utilisation](../app/README.md)

## Modèles externes

L’application hôte obtient une entrée `ModelAsset` d’un catalogue de confiance et télécharge le fichier à l’URL indiquée. Elle appelle `verify_model_file` pour vérifier le fichier par blocs avec une limite de taille adaptée. Pour transmettre directement les octets vérifiés au moteur d’inférence, elle peut appeler `read_verified_model`. Le catalogue associe à chaque modèle sa version, son empreinte et sa licence. Chaque modèle est un livrable distinct.

## Modules à développer

- Intégration de modèles d’analyse sous forme de modules optionnels.

## Licence

Apache License 2.0. Voir [LICENSE](../LICENSE).

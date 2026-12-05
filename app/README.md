# CyDocLab autonome

Le serveur natif [CyMCPSDK 0.8.0](../docs/MCP.md#français), `app/cydoclab_mcp_server` (avec `.exe` sous Windows), active Code Mode et l’index documentaire embarqué par défaut. Importer explicitement les fichiers avec `--input`. Les documents restent lus uniquement à la demande. `--no-code-mode` et `--no-documentation` fournissent les modes de repli ; `--documentation-root` sélectionne un autre manuel. Depuis les sources, compiler avec `CYDOCLAB_BUILD_MCP_SERVER=ON` et `CYMCP_BUILD_CODE_MODE=ON`. Cette interface complète la CLI CyToolsCore décrite ci-dessous.

Ouvrir `CyDocLab.exe` sous Windows ou `CyDocLab.sh` sous Linux, puis déposer un document dans la fenêtre ou utiliser **Ouvrir…** (`Ctrl+O`). L’application identifie le format, calcule le SHA-256 et lance les analyses adaptées, l’une après l’autre. Les analyses proposées dépendent des modules activés lors de la compilation. La **Vue d’ensemble** regroupe les constats par priorité ; chaque constat ouvre la vue détaillée de son analyse. Chaque résumé JSON est conservé dans le dossier privé de son job CyToolsCore sous `data/jobs`.

## Installation Windows avec CyInstaller

Exécuter le setup Windows x64 dans un dossier cible vide. Il installe l’application pour l’utilisateur courant, avec un raccourci dans le menu Démarrer et un Python embarqué. La CLI est accessible avec `runtime/python/python.exe -B app/tool.py describe`.

Les réglages, notes et rapports de la version installée résident dans `%LOCALAPPDATA%/CyberAlien/CyDocLab/data`. Pour reprendre les données d’une copie portable, fermer les deux applications, sauvegarder le dossier `data` portable, puis copier ses fichiers dans ce dossier utilisateur. Comparer les fichiers qui existent déjà avant tout remplacement. Les analyses et les réglages restent dans le dossier `data` d’origine lors des démarrages en mode portable. Les archives `*-portable.zip` incluent leur moteur `_cyinstall/` et `CyInstallerUpdate` : garder ces fichiers ensemble lors du déplacement de la copie. Les mises à jour portables préservent le dossier `data/` local.

Dans **Paramètres**, **Rechercher des mises à jour** ouvre CyInstaller. Lorsqu’une mise à jour est acceptée, CyDocLab enregistre les notes en cours et ferme normalement. CyInstaller remplace les fichiers, relance l’application et peut proposer de revenir à la version précédente après des échecs de démarrage répétés.

Le setup hors ligne est utilisable sans dépôt de distribution. Pour activer la recherche en ligne, publier les fichiers de release dans un dépôt GitHub accessible sans authentification et renseigner ce dépôt dans `.cyinstaller/cyinstaller.json` avant publication. Les fichiers redistribuables Visual C++ x64 sont inclus dans les paquets ; le setup ne demande pas d’installation globale supplémentaire de ce runtime.

## Installation Linux avec CyInstaller

Le setup hors ligne Linux x64 est un fichier `.run` exécutable. Le lancer depuis une session graphique pour ouvrir l’assistant, ou passer `--silent --dir /chemin/vers/un/dossier-vide` pour une installation utilisateur en console. Le bureau se lance avec `CyDocLab.sh`, et la CLI avec `runtime/python/bin/python -B app/tool.py describe`.

L’installation crée un raccourci dans le menu des applications. CyDocLab utilise le dossier de données indiqué par le reçu CyInstaller, par défaut `${XDG_DATA_HOME:-$HOME/.local/share}/CyberAlien/CyDocLab/data`. Le bouton de mise à jour et la confirmation de démarrage utilisent le moteur Linux installé dans `_cyinstall/`.

## Compilation et lancement portable

Pour une compilation portable, créer l’environnement Python privé sous `runtime/python` à son emplacement final avec Python 3.11 ou plus récent, puis installer le wheel CyToolsCore 0.14.1 de la plateforme. Le dépôt CyToolsCore fournit le wheel et les instructions de compilation du SDK, si besoin.

```powershell
python -m venv runtime/python
.\runtime\python\Scripts\python.exe -m pip install /chemin/vers/CyToolsCore/dist/cytools_core-0.14.1-py3-none-win_amd64.whl
```

Sous Linux, utiliser `runtime/python/bin/python` et le wheel Linux. Le lanceur démarre la fenêtre sans ouvrir de serveur. La CLI du même Tool est accessible via `runtime/python/Scripts/python.exe app/tool.py describe` ou son équivalent Linux.

Les entrées sont importées dans l’espace privé du job. Une annulation en cours d’analyse est prise en compte à la fin de l’appel natif. La libération des ressources suit l’arrêt effectif du traitement. Les constats sont des éléments à examiner avec leur couverture et leurs diagnostics.

Pour ASiC-E, fournir une empreinte LOTL historique obtenue indépendamment et, selon l’archive, les ancres PEM des autorités. Les contrôles réseau et les options de confiance avancées restent accessibles par les API de la bibliothèque.

### Données de langue OCR

Dans **Paramètres → Comparaison OCR**, saisir les langues Tesseract, par exemple `fra+eng`. Le mode par défaut utilise le dossier local qui contient les fichiers `.traineddata`. Pour utiliser les modèles partagés, activer **Utiliser CyModelHub pour l’OCR** puis **Charger le catalogue CyModelHub**. **Automatique par langue** recherche chaque fichier attendu. La sélection d’une entrée limite la recherche à ce paquet du catalogue.

Dans CyModelHub, les paquets Tesseract doivent être enregistrés avec le format `traineddata` et déclarer chaque fichier de langue à la racine du paquet, par exemple `fra.traineddata`. Les fichiers qui ont passé le contrôle de disponibilité de CyModelHub sont ouverts en lecture seule à leurs emplacements partagés. En mode automatique, les langues peuvent provenir de plusieurs dossiers. Pour une entrée absente, ambiguë ou non vérifiée, ouvrir CyModelHub pour la préparer ou choisir une autre entrée.

Le client retrouve le service de l’utilisateur et le démarre au besoin. Si le service se trouve dans un autre dossier, définir `CYMODELHUB_SERVICE` sur le chemin de son exécutable avant de lancer CyDocLab. [Setup officiel de CyModelHub](https://github.com/MrMybal/CyModelHub/releases/latest)

En CLI, utiliser `"mode": "ocr"`, `"modelSource": "cyModelHub"` et `"languages": "fra+eng"` dans les paramètres d’`analyze`. `modelHubId` permet de cibler un paquet précis. Le champ `tessdata` continue de sélectionner le dossier dans le mode par défaut.

## Compiler les trois couches

- CÅ“ur C++20 seul avec la configuration CMake par défaut.
- CÅ“ur et panneaux intégrables via [`CyDocLab::ui`](../ui/README.md).
- Application avec `CYDOCLAB_BUILD_APP=ON`, le chemin `CYDOCLAB_CYUI_SOURCE_DIR` vers les sources CyUI 1.3.0 ou ultérieures et un paquet CMake SDL3 3.2 ou supérieur. Sélectionner la cible `CyDocLab` sous Windows ou `cydoclab_desktop` sous Linux.

La révision CyUI de référence pour le build du bureau est `1e9ed1f5fb6981fb54644184766c44a3cb93691e` (1.3.0). Pour reproduire cette révision à partir d’un checkout partagé, exporter une archive avec `git archive --format=zip --output=cyui-1.3.0.zip 1e9ed1f5fb6981fb54644184766c44a3cb93691e` depuis ce checkout, l’extraire dans un dossier séparé et donner ce dossier à CMake. [Dépôt officiel de CyUI](https://github.com/MrMybal/CyUI)

Le bureau avec OCR lie le client C++20 de CyModelHub et requiert CMake 3.24 ou plus récent. `CYDOCLAB_CYMODELHUB_SOURCE_DIR` permet d’indiquer une copie locale des sources. CMake recherche aussi le dépôt CyModelHub deux dossiers au-dessus de CyDocLab. En l’absence de ces sources locales, il récupère le commit `bda477b76f563fef6b02213fe630a87530399c9f` (client 0.1.2). Cette révision peut également être exportée depuis le dépôt local pour un build reproductible. Le service, le relais MCP et l’interface CyModelHub s’installent séparément. [Dépôt officiel de CyModelHub](https://github.com/MrMybal/CyModelHub)

Le répertoire `standalone/` du résultat de compilation contient le lanceur et `app/`. Les modèles OCR du moteur sont installés séparément. La page **Paramètres** permet de choisir l’anglais ou le français, le thème et la taille du texte, ainsi que les options d’analyse par défaut (dossier Tesseract, langues OCR, ancres PEM, empreinte LOTL).

Le manuel hors ligne accompagne la compilation lorsqu’il est présent sous `Documentation/` dans les sources. L’entrée **Manuel** du bureau ouvre `Documentation/Documentation.html` dans la langue de l’application, avec un chemin local encodé. Conserver tout le dossier `Documentation/`, y compris `DocData/` et le guide IA séparé `DocAI.md`. Le lecteur est CyDoc 0.2.0 ; la version de CyDocLab reste 0.1.3.

Depuis le dépôt : [prise en main](../Documentation/Documentation.html#/fr/quickstart/first-review), [options OCR](../Documentation/Documentation.html#/fr/desktop/options), [dépannage](../Documentation/Documentation.html#/fr/troubleshooting). Dans une distribution, ouvrir le fichier HTML local puis suivre ces mêmes rubriques. La génération est décrite dans le [workspace documentaire](../.CyDocBuild/README.fr.md).

## Générer une release CyInstaller localement

Compiler le bureau Windows x64 et réunir une version de confiance de `cyinstall.exe` et `cyinstall-ui.exe`, l’archive Python embarquable Windows x64 et les wheels compatibles avec cette version de Python. Le dossier de wheels doit contenir les dépendances transitives de CyToolsCore. Le manifeste utilise explicitement signing.mode = github. Aucun fichier de clé ni paramètre --key ne sont utilisés. Conserver l’identifiant permanent et les chemins de données.

```powershell
python app/package_windows.py --bundle build/standalone-dev/standalone `
  --engine C:/sources/CyInstaller/build/bin/Release/cyinstall.exe `
  --engine-source C:/sources/CyInstaller `
  --python-embed C:/packages/python-3.14.10-embed-amd64.zip `
  --crt-dir C:/packages/vc143-crt-x64 `
  --core-wheel C:/sources/CyToolsCore/dist/cytools_core-0.14.1-py3-none-win_amd64.whl `
  --wheelhouse C:/packages/wheels `
  --version 0.1.3 --output build/releases/cyinstaller-0.1.3
```

Fournir aussi `--crt-dir` avec le dossier redistribuable `Microsoft.VC143.CRT` x64 de Visual Studio. Ces DLL accompagnent la copie portable, qui ne dépend pas de l’installation globale du runtime C++.

Le script vérifie le manifeste, assemble l’application avec un Python relogeable et produit le setup, le payload et les métadonnées de release en mode GitHub (HTTPS et SHA-256). Pour une nouvelle version, ajouter son entrée à `CHANGELOG.md` et fournir `--previous` avec le fichier `update.json` précédent. L’option `--websetup` est destinée aux releases dont les fichiers seront accessibles sur le dépôt de distribution.

Sous Linux x64, utiliser `app/package_linux.py` avec le dossier `standalone/` compilé, un runtime Python relogeable déjà extrait, le wheel Linux de CyToolsCore et ses dépendances préchargées. Le script utilise `patchelf` pour rechercher les bibliothèques partagées embarquées dans `app/lib/`. L’option `--libraries` indique un dossier contenant ces bibliothèques sous leurs noms ELF de chargement.

```sh
python app/package_linux.py --bundle build/standalone \
  --engine /chemin/vers/cyinstall --engine-source /chemin/vers/CyInstaller \
  --python-root /chemin/vers/python --core-wheel /chemin/vers/cytools_core-linux.whl \
  --wheelhouse /chemin/vers/wheels --libraries /chemin/vers/libs-linux \
```

Les deux scripts utilisent le même manifeste Windows/Linux en mode GitHub et conservent l’identifiant. Les raccourcis et prérequis sont choisis selon la plateforme. Ils produisent le setup, le payload, les archives portables et les métadonnées en mode GitHub.

Le format Linux .deb est activé avec le .run, sans dépôt APT éditeur. Ses données restent dans le dossier XDG utilisateur. Pour une ancienne installation Ed25519, suivre la migration par installation neuve du [manuel](../Documentation/Documentation.html#/fr/desktop/trust-migration) ; ne pas réutiliser le reçu ou le cache de l’ancien moteur. Les mises à jour en ligne exigent des assets accessibles sans authentification ; un dépôt privé nécessite une distribution hors ligne.

Pour les releases suivantes en mode GitHub, fournir --previous avec une release GitHub du même identifiant. Ne pas utiliser une ancienne release Ed25519 comme chaîne de transition vers le mode GitHub ; la migration par installation neuve reste nécessaire.

Le script Linux prépare les fichiers intermédiaires dans un dossier temporaire Linux natif avant de copier les assets dans --output. Garder TMPDIR sur le système de fichiers Linux pour que dpkg-deb puisse fixer les permissions du dossier DEBIAN, même si le checkout ou --output se trouve sous /mnt/c ou /mnt/d.

### Régénérer uniquement le paquetage

Le manifeste conserve `app.name: CyDocLab`, `{programs}/CyDocLab` comme dossier utilisateur par défaut et `install.allow_custom_dir: true`. Les setups Windows et Linux `.run` acceptent une destination choisie ; le `.deb` conserve son organisation système. Ne changez pas le parent ni les données utilisateur pour contourner un dossier occupé.

Pour une correction du seul paquetage, repartez du payload complet `CyDocLab-VERSION-PLATEFORME.zip` déjà validé, avec ses binaires et son runtime. Vérifiez son SHA-256, extrayez-le dans un dossier temporaire, actualisez les ressources/documentations nécessaires, puis appelez `cyinstall release` avec ce dossier comme `--app-dir`, le manifeste et le moteur de la plateforme. Le dossier ne doit pas contenir `_cyinstall/` ; une archive portable complète ne convient pas comme payload d'entrée. Réutilisez la version applicative et le mode de confiance existants. Sous Linux, utilisez un dossier de travail natif WSL pour générer le `.deb`.

Les scripts de paquetage utilisent le manifeste partagé ; ils n'ajoutent aucun suffixe au produit ni à sa destination. Changer le défaut ne déplace aucune installation existante. Un changement d'emplacement installé passe par une sauvegarde, une désinstallation conservant les données, puis une installation dans une destination vide ; ne modifiez pas manuellement le reçu ou le registre.

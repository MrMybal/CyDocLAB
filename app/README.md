# CyDocLab autonome

Ouvrir `CyDocLab.exe` sous Windows ou `CyDocLab.sh` sous Linux, puis déposer un document dans la fenêtre ou utiliser **Ouvrir…** (`Ctrl+O`). L’application identifie le format, calcule le SHA-256 et lance les analyses adaptées, l’une après l’autre. Les analyses proposées dépendent des modules activés lors de la compilation. La **Vue d’ensemble** regroupe les constats par priorité ; chaque constat ouvre la vue détaillée de son analyse. Chaque résumé JSON est conservé dans le dossier privé de son job CyToolsCore sous `data/jobs`.

## Installation Windows avec CyInstaller

Exécuter le setup Windows x64 dans un dossier cible vide. Il installe l’application pour l’utilisateur courant, avec un raccourci dans le menu Démarrer et un Python embarqué. La CLI est accessible avec `runtime/python/python.exe -B app/tool.py describe`.

Les réglages, notes et rapports de la version installée résident dans `%LOCALAPPDATA%/CyberAlien/CyDocLab/data`. Pour reprendre les données d’une copie portable, fermer les deux applications, sauvegarder le dossier `data` portable, puis copier ses fichiers dans ce dossier utilisateur. Comparer les fichiers qui existent déjà avant tout remplacement. Les analyses et les réglages restent dans le dossier `data` d’origine lors des démarrages en mode portable.

Dans **Paramètres**, **Rechercher des mises à jour** ouvre CyInstaller. Lorsqu’une mise à jour est acceptée, CyDocLab enregistre les notes en cours et ferme normalement. CyInstaller remplace les fichiers, relance l’application et peut proposer de revenir à la version précédente après des échecs de démarrage répétés.

Le setup hors ligne est utilisable sans dépôt de distribution. Pour activer la recherche en ligne, publier les fichiers de release dans un dépôt GitHub accessible sans authentification et renseigner ce dépôt dans `.cyinstaller/cyinstaller.json` avant publication. CyInstaller propose un contrôle des prérequis Visual C++ x64 pendant l’installation.

## Compilation et lancement portable

Pour une compilation portable, créer l’environnement Python privé sous `runtime/python` à son emplacement final avec Python 3.11 ou plus récent, puis installer le wheel CyToolsCore 0.14.1 de la plateforme. Le dépôt CyToolsCore fournit le wheel et les instructions de compilation du SDK, si besoin.

```powershell
python -m venv runtime/python
.\runtime\python\Scripts\python.exe -m pip install /chemin/vers/CyToolsCore/dist/cytools_core-0.14.1-py3-none-win_amd64.whl
```

Sous Linux, utiliser `runtime/python/bin/python` et le wheel Linux. Le lanceur démarre la fenêtre sans ouvrir de serveur. La CLI du même Tool est accessible via `runtime/python/Scripts/python.exe app/tool.py describe` ou son équivalent Linux.

Les entrées sont importées dans l’espace privé du job. Une annulation en cours d’analyse est prise en compte à la fin de l’appel natif. La libération des ressources suit l’arrêt effectif du traitement. Les constats sont des éléments à examiner avec leur couverture et leurs diagnostics.

Pour la comparaison OCR, fournir le répertoire local contenant les fichiers `.traineddata` et les langues, par exemple `fra+eng`. Pour ASiC-E, fournir une empreinte LOTL historique obtenue indépendamment et, selon l’archive, les ancres PEM des autorités. Les contrôles réseau, modèles et options de confiance avancées restent accessibles par les API de la bibliothèque.

## Compiler les trois couches

- Cœur C++20 seul avec la configuration CMake par défaut.
- Cœur et panneaux intégrables via [`CyDocLab::ui`](../ui/README.md).
- Application avec `CYDOCLAB_BUILD_APP=ON`, le chemin `CYDOCLAB_CYUI_SOURCE_DIR` et un paquet CMake SDL3 3.2 ou supérieur. Sélectionner la cible `CyDocLab` sous Windows ou `cydoclab_desktop` sous Linux.

Le répertoire `standalone/` du résultat de compilation contient le lanceur et `app/`. Les modèles OCR du moteur sont installés séparément. La page **Paramètres** permet de choisir l’anglais ou le français, le thème et la taille du texte, ainsi que les options d’analyse par défaut (dossier Tesseract, langues OCR, ancres PEM, empreinte LOTL).

Le manuel hors ligne accompagne la compilation lorsqu’il est présent sous `Documentation/` dans les sources. Ouvrir `Documentation/Documentation.html` depuis le dossier `standalone/` et conserver le dossier `DocData/` à côté.

## Générer une release CyInstaller localement

Compiler le bureau Windows x64 et réunir une version de confiance de `cyinstall.exe` et `cyinstall-ui.exe`, l’archive Python embarquable Windows x64 et les wheels compatibles avec cette version de Python. Le dossier de wheels doit contenir les dépendances transitives de CyToolsCore. Le manifeste contient la clé publique de l’éditeur. Conserver la clé privée correspondante hors du dépôt et utiliser le même identifiant d’application et la même clé pour les releases suivantes.

```powershell
python app/package_windows.py --bundle build/standalone-dev/standalone `
  --engine D:/_Project/CyInstaller/build/bin/Release/cyinstall.exe `
  --engine-source D:/_Project/CyInstaller `
  --python-embed D:/paquets/python-3.14.9-embed-amd64.zip `
  --core-wheel D:/_Project/CyToolsCore/dist/cytools_core-0.14.1-py3-none-win_amd64.whl `
  --wheelhouse D:/paquets/wheels `
  --key "$env:LOCALAPPDATA/CyDocLab-Signing/publisher.key" `
  --version 0.1.0 --output build/releases/cyinstaller-0.1.0
```

Le script vérifie le manifeste, assemble l’application avec un Python relogeable et produit le setup, le payload et les métadonnées de release signées par CyInstaller. Pour une nouvelle version, ajouter son entrée à `CHANGELOG.md` et fournir `--previous` avec le fichier `update.json` précédent. L’option `--websetup` est destinée aux releases dont les fichiers seront accessibles sur le dépôt de distribution.

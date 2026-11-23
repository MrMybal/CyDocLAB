# CyDocLab autonome

Ouvrir `CyDocLab.exe` sous Windows ou `CyDocLab.sh` sous Linux, puis déposer un document dans la fenêtre ou utiliser **Ouvrir…** (`Ctrl+O`). L’application identifie le format, calcule le SHA-256 et lance les analyses adaptées, l’une après l’autre. Les analyses proposées dépendent des modules activés lors de la compilation. La **Vue d’ensemble** regroupe les constats par priorité ; chaque constat ouvre la vue détaillée de son analyse. Chaque résumé JSON est conservé dans le dossier privé de son job CyToolsCore sous `data/jobs`.

La distribution utilise un environnement Python privé sous `runtime/python`. Le configurer à son emplacement final avec Python 3.11 ou plus récent et installer le wheel CyToolsCore 0.14.1 de la plateforme. Le dépôt CyToolsCore fournit le wheel et les instructions de compilation du SDK, si besoin.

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

Le répertoire `standalone/` du résultat de compilation contient le lanceur et `app/`. L’environnement Python utilise le Python système sur lequel il a été créé. Les modèles OCR du moteur sont installés séparément. La page **Paramètres** permet de choisir l’anglais ou le français, le thème et la taille du texte, ainsi que les options d’analyse par défaut (dossier Tesseract, langues OCR, ancres PEM, empreinte LOTL). L’application garde ces préférences, les documents récents et le journal sous `data/`.

Le manuel hors ligne accompagne la compilation lorsqu’il est présent sous `Documentation/` dans les sources. Ouvrir `Documentation/Documentation.html` depuis le dossier `standalone/` et conserver le dossier `DocData/` à côté.

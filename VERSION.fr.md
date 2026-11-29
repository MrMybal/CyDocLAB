# CyDocLab 0.1.2

[English](VERSION.md) · [README français](README.fr.md)

Le projet reste en développement. Cette version actualise le bureau, les paquets de distribution et le manuel bilingue.

## Changements

- Lanceur de bureau Linux x64, runtime natif et paquetage CyInstaller.
- Copies portables Windows et Linux avec données locales et moteur de mise à jour embarqué.
- Résolution des fichiers de langue OCR depuis des paquets CyModelHub vérifiés ou un dossier local.
- Lecteur CyDoc 0.2.0 avec investigations guidées, dépannage par symptôme et schémas accessibles.
- Liens d’aide localisés qui encodent correctement le chemin d’installation.

## Plateformes et limites

Les cibles binaires sont Windows x64 et Linux x64, avec Ubuntu 24.04 comme base Linux. Les autres distributions Linux nécessitent des bibliothèques de bureau compatibles et glibc 2.39 ou ultérieure. macOS et les autres architectures ne sont pas fournis.

Les modèles de langue OCR et le service CyModelHub optionnel s’installent séparément. Les réglages de confiance et les preuves historiques déterminent le périmètre de validation des signatures et archives. Sauvegardez les données locales avant de changer de type de distribution.

## Distribution

Le setup Windows, les .run/.deb Linux et les portables complets utilisent le moteur CyInstaller actualisé. Le mode GitHub emploie HTTPS et SHA-256 sans clé de signature de release. Les mises à jour en ligne nécessitent des assets accessibles sans authentification ; les installateurs hors ligne et les portables restent disponibles. Les installations Ed25519 nécessitent la migration par installation neuve décrite dans le manuel.

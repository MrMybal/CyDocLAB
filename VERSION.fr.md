# CyDocLab 0.1.3

[English](VERSION.md) · [README français](README.fr.md)

Le projet reste en développement. Cette mise à jour ajoute le serveur natif CyMCPSDK 0.8.0 aux distributions Windows et Linux.

## Changements

- Code Mode et l’index documentaire embarqué sont activés par défaut dans le serveur natif. Les documents sont lus uniquement à la demande.
- Découvrez les catégories d’API, chargez les schémas individuellement et filtrez les résultats conservés avec le grep natif paginé et son contexte.
- Chaînez les API enregistrées dans l’interpréteur JavaScript embarqué, en conservant politiques, annulations et propriétaires des ressources privées.
- Utilisez `--no-code-mode` et `--no-documentation` pour les modes de repli explicites. Voir la [configuration et les exemples](docs/MCP.md#français).
- Les traces CyInsightLib 0.1.1 partagées appartiennent à l’application, portent des noms statiques et excluent paramètres, scripts, liens et résultats.
- Cette mise à jour est compilée, testée, scannée et publiée localement sans GitHub Actions.

## Capacités conservées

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

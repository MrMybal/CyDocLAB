---
id: trust
title: Signatures PDF et confiance historique
description: Distinguer intégrité cryptographique, confiance, périmètre signé et révocation.
section: Analyser
parent: analysis
order: 4
sourceRevision: 2
previous: analysis#pdf
next: troubleshooting
kind: guide
---

## Signatures PDF {#signatures}

Lisez chaque signature comme un ensemble de contrôles distincts. La réussite du contrôle cryptographique ne résout pas automatiquement les autres questions.

| Contrôle | Question à résoudre | Éléments à examiner |
| --- | --- | --- |
| Intégrité cryptographique | Les octets signés correspondent-ils à la signature ? | Résultat d’intégrité et diagnostics. |
| Confiance dans le certificat | Le signataire rejoint-il une confiance configurée indépendamment ? | Chaîne du signataire, ancres de confiance et résultat d’évaluation. |
| Périmètre signé | Quels octets ou quelle révision ont été signés ? | Plage d’octets et couverture du fichier complet ou d’une révision antérieure. |
| Changements ultérieurs | Qu’est-ce qui a changé après la signature, et était-ce permis ? | Changements après signature, permissions DocMDP et champs verrouillés FieldMDP. |
| Preuves temporelles et de révocation | Les preuves permettent-elles une validation à la date pertinente ? | Horodatages RFC 3161, CRL, réponses OCSP et leur couverture. |

Le module de signatures évalue les horodatages RFC 3161 et les preuves PAdES-LT/LTA du DSS, dont les CRL et réponses OCSP embarquées lorsqu’elles s’appliquent. Fournissez des ancres de confiance indépendantes si nécessaire. Des preuves de confiance ou de révocation manquantes peuvent laisser une partie du rapport indéterminée.

### Examiner un PDF signé {#signature-review}

1. Ouvrez **Signatures PDF** et sélectionnez la signature à examiner.
2. Lisez son intégrité et son périmètre signé, puis examinez les changements après cette révision.
3. Consultez séparément la chaîne du signataire, les horodatages et les preuves à long terme disponibles.
4. Notez les preuves manquantes et les contrôles non résolus dans le dossier avant d’exporter le rapport.

Utilisez la [structure PDF](doc:analysis#pdf) pour retrouver les révisions et objets associés à un changement signalé. Pour un résultat indéterminé, suivez le [dépannage de la confiance](doc:troubleshooting#trust).

## ASiC-E et eIDAS {#archives}

Le validateur de listes archivées authentifie le XML original de la TSL nationale à partir des LOTL historiques et vérifie les horodatages de l’archive dans l’ordre. Utilisez une empreinte du signataire de la LOTL historique obtenue indépendamment.

La confiance dans les horodatages nécessite des ancres configurées indépendamment ou des listes nationales authentifiées via l’API de la bibliothèque. Le bureau expose l’empreinte LOTL historique et les ancres PEM ; l’API propose les options avancées de confiance et de réseau.

Pour la révocation dans les archives, la bibliothèque peut utiliser un fournisseur historique et un cache local, ainsi qu’interroger des points de distribution si cette option est activée. Chaque preuve est réauthentifiée et évaluée à la date de génération du jeton. Les points de distribution actuels peuvent renvoyer des preuves qui ne couvrent pas un horodatage ancien.

Lisez séparément la provenance et la couverture de la révocation. Une archive authentifiée ne démontre pas que toutes les questions de révocation historique ont reçu une réponse.

---
id: trust
title: Signatures PDF et confiance historique
description: Distinguer intégrité, confiance, changements permis et révocation.
section: Analyser
order: 3
sourceRevision: 1
---

## Signatures PDF {#signatures}

Consultez séparément l’intégrité cryptographique, la confiance dans les certificats, le périmètre signé et les modifications après signature. Une signature peut couvrir une révision antérieure. DocMDP et FieldMDP aident à qualifier les changements après signature et les modifications de champs verrouillés. Le module évalue les horodatages RFC 3161 et les preuves PAdES-LT/LTA du DSS, dont les CRL et réponses OCSP embarquées lorsqu’elles s’appliquent.

Fournissez des ancres de confiance indépendantes si nécessaire. Des éléments de confiance ou de révocation manquants peuvent laisser une partie du rapport indéterminée.

## ASiC-E et eIDAS {#archives}

Le validateur de listes archivées authentifie le XML original de la TSL nationale à partir des LOTL historiques et vérifie les horodatages de l’archive dans l’ordre. Utilisez une empreinte du signataire de la LOTL historique obtenue indépendamment. La confiance dans les autorités d’horodatage repose sur des ancres configurées indépendamment ou sur des listes nationales authentifiées via l’API de la bibliothèque.

Pour la révocation dans les archives, la bibliothèque peut utiliser un fournisseur historique et un cache local, ainsi qu’interroger des points de distribution si cette option est activée. Chaque preuve est réauthentifiée et évaluée à la date de génération du jeton. Les points de distribution actuels peuvent renvoyer des preuves qui ne couvrent pas un horodatage ancien. Le rapport présente séparément la provenance et la couverture de la révocation.

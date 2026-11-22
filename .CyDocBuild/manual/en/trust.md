---
id: trust
title: PDF signatures and historical trust
description: Distinguish signature integrity, trust, permitted changes and revocation.
section: Analyze
order: 3
revision: 1
---

## PDF signatures {#signatures}

Read cryptographic integrity, certificate trust, signed coverage and post-signing changes separately. A signature can cover a previous revision. DocMDP and FieldMDP help classify changes after the signature and changes to locked fields. The signatures module evaluates RFC 3161 timestamps and PAdES-LT/LTA evidence from the DSS, including embedded CRLs and OCSP responses when applicable.

Provide independent trust anchors when needed. Missing trust or revocation evidence can leave part of the report indeterminate.

## ASiC-E and eIDAS {#archives}

The archived-list validator authenticates the original national TSL XML against historical LOTLs and verifies the archive timestamps in sequence. Use a historical LOTL signer fingerprint obtained independently. Timestamp trust requires independently configured anchors or authenticated national lists through the library API.

For archive revocation, the library can use a historical provider and a local cache, and can optionally query enabled certificate endpoints. Each proof is authenticated again and evaluated at the timestamp's generation time. Current endpoints may return evidence that does not cover an older timestamp. The report shows provenance and revocation coverage separately.

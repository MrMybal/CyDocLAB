---
id: trust
title: PDF signatures and historical trust
description: Separate cryptographic integrity, trust, signed scope and revocation.
section: Analyze
parent: analysis
order: 4
revision: 2
previous: analysis#pdf
next: troubleshooting
kind: guide
---

## PDF signatures {#signatures}

Read each signature as a set of separate checks. A successful cryptographic check does not resolve the other questions automatically.

| Check | Question to answer | What to inspect |
| --- | --- | --- |
| Cryptographic integrity | Do the signed bytes match the signature? | Integrity result and diagnostics. |
| Certificate trust | Is the signer connected to independently configured trust? | Signer chain, trust anchors and evaluation result. |
| Signed coverage | Which bytes or revision were signed? | Byte range and whether the signature covers the whole file or an earlier revision. |
| Later changes | What changed after signing, and was it permitted? | Post-signing changes, DocMDP permissions and FieldMDP locked fields. |
| Time and revocation evidence | Does the evidence support validation at the relevant time? | RFC 3161 timestamps, CRLs, OCSP responses and their coverage. |

The signatures module evaluates RFC 3161 timestamps and PAdES-LT/LTA evidence from the DSS, including embedded CRLs and OCSP responses when applicable. Supply independent trust anchors where needed. Missing trust or revocation evidence can leave part of the report indeterminate.

### Review a signed PDF {#signature-review}

1. Open **PDF signatures** and select the signature to examine.
2. Read its integrity and signed coverage, then inspect any changes after that revision.
3. Review the signer chain, timestamps and available long-term evidence separately.
4. Record missing evidence and unresolved checks in the case notes before exporting the report.

Use [PDF structure](doc:analysis#pdf) to locate revisions and objects behind a reported change. For an indeterminate result, follow [trust troubleshooting](doc:troubleshooting#trust).

## ASiC-E and eIDAS {#archives}

The archived-list validator authenticates the original national TSL XML against historical LOTLs and verifies the archive timestamps in sequence. Use a historical LOTL signer fingerprint obtained independently.

Timestamp trust requires independently configured anchors or authenticated national lists through the library API. The desktop exposes the historical LOTL fingerprint and PEM anchors; the library API provides advanced trust and network options.

For archive revocation, the library can use a historical provider and local cache, and can optionally query enabled certificate endpoints. Each proof is authenticated again and evaluated at the timestamp's generation time. Current endpoints may return evidence that does not cover an older timestamp.

Read provenance and revocation coverage separately. An authenticated archive does not establish that every historical revocation question has been answered.

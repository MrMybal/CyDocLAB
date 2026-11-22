#pragma once

#include <chrono>
#include <optional>

#include <openssl/ocsp.h>

#include <cydoclab/pdf_signatures.hpp>

namespace cydoclab::detail {

std::optional<std::chrono::sys_seconds> pades_asn1_time(const ASN1_TIME* value);

struct PadesTimeWindow {
    std::chrono::sys_seconds reference;
    std::chrono::sys_seconds available_by;
};

struct PadesRevocationResult {
    PdfCertificateRevocation status = PdfCertificateRevocation::indeterminate;
    bool relevant = false;
    std::string diagnostic;
    std::vector<std::size_t> evidence;
};

struct PadesCrlArtifact {
    std::size_t index;
    X509_CRL* crl;
};

struct PadesRevocationTrust {
    STACK_OF(X509)* certificates;
    X509* anchor;
};

bool pades_secure_signature(int signature_nid, X509* signer);
bool pades_valid_at(X509* certificate, std::chrono::sys_seconds when);
PadesRevocationResult check_dss_crls(std::span<const PadesCrlArtifact> crls, X509* certificate, X509* issuer,
    PadesRevocationTrust trust, PadesTimeWindow window);
PadesRevocationResult check_dss_ocsp(OCSP_BASICRESP* response, X509* certificate, X509* issuer,
    PadesRevocationTrust trust, std::span<const PadesCrlArtifact> responder_crls, PadesTimeWindow window,
    std::chrono::seconds max_age_without_next_update);

} // namespace cydoclab::detail

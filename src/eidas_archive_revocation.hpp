#pragma once

#include "pdf_pades_revocation.hpp"

#include <cydoclab/eidas_archive.hpp>

namespace cydoclab::detail::eidas {

class ArchiveRevocationRecovery {
public:
    explicit ArchiveRevocationRecovery(const EidasArchiveRevocationOptions& options);

    PdfCertificateRevocation check(X509* certificate, X509* issuer, PadesRevocationTrust trust, PadesTimeWindow window,
        std::span<const PadesCrlArtifact> crls, std::span<OCSP_BASICRESP* const> responses, EidasArchiveTimestamp& stamp);

private:
    const EidasArchiveRevocationOptions& options_;
    std::size_t requests_left_;
};

} // namespace cydoclab::detail::eidas

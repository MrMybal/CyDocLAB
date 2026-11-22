#pragma once

#include <memory>

#include <openssl/x509.h>

#include <cydoclab/pdf_signatures.hpp>

namespace cydoclab::detail {

struct PadesSubject {
    std::shared_ptr<X509> leaf;
    std::vector<std::shared_ptr<X509>> cms_certificates;
};

struct PadesSignatureMaterial {
    std::vector<PadesSubject> signers;
    std::vector<PadesSubject> timestamps;
};

inline bool timestamp_covers_signature(const PdfSignatureValidation& seal, const PdfSignatureValidation& older) {
    return seal.signed_revision && older.signed_revision && *seal.signed_revision > *older.signed_revision &&
        seal.signed_byte_end && older.signed_byte_end && *seal.signed_byte_end > *older.signed_byte_end &&
        seal.byte_range.size() == 4 && seal.byte_range[1] >= *older.signed_byte_end &&
        (seal.coverage == PdfSignatureCoverage::signed_revision || seal.coverage == PdfSignatureCoverage::whole_file);
}

class PdfPadesBackend {
public:
    PdfPadesBackend(PdfSignatureReport& report, std::span<const std::vector<std::uint8_t>> der);
    ~PdfPadesBackend();
    STACK_OF(X509)* certificates() const;
    void assess(PdfSignatureReport& report, const PdfSignatureOptions& options, X509_STORE* trust,
                std::span<const PadesSignatureMaterial> materials) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cydoclab::detail

#pragma once

#include <memory>
#include <openssl/cms.h>
#include <openssl/x509.h>

#include <cydoclab/pdf_signatures.hpp>

namespace cydoclab::detail {

struct PadesSignatureMaterial;
struct PadesSubject;

struct DssTimestampInputs {
    std::span<const PdfDssEvidence> records;
    std::span<const std::vector<std::uint8_t>> material;
};

class PdfSignatureCrypto {
public:
    PdfSignatureCrypto(const PdfSignatureOptions& options, std::chrono::sys_seconds validation_time,
                       STACK_OF(X509)* dss_certificates = nullptr, DssTimestampInputs vri = {});
    ~PdfSignatureCrypto();

    void verify(std::span<const std::uint8_t> der, std::span<const std::uint8_t> before,
                std::span<const std::uint8_t> after, PdfSignatureValidation& result,
                PadesSignatureMaterial* material = nullptr) const;
    X509_STORE* trust_store() const;
    STACK_OF(X509)* supplemental_certificates() const;
    std::vector<X509_CRL*> configured_crls() const;
    void verify_rfc3161(CMS_ContentInfo* token, std::span<const std::uint8_t> content,
                        PdfTimestampValidation& result, PadesSubject* material) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cydoclab::detail

#include "pdf_eidas.hpp"

#include <algorithm>
#include <set>

namespace cydoclab::detail {
namespace {

using Time = std::chrono::sys_seconds;
using Source = EidasReferenceTimeSource;
using Kind = EidasCertificateKind;
using Status = EidasQualificationStatus;

std::vector<std::uint8_t> encode(X509* certificate) {
    const auto size = i2d_X509(certificate, nullptr);
    if (size <= 0) throw Error(ErrorCode::malformed, "Unable to serialize an eIDAS certificate");
    std::vector<std::uint8_t> result(static_cast<std::size_t>(size));
    auto* output = result.data();
    if (i2d_X509(certificate, &output) != size) throw Error(ErrorCode::malformed, "Unable to serialize an eIDAS certificate");
    return result;
}

EidasQualification unresolved(Kind purpose, std::string diagnostic) {
    EidasQualification result;
    result.status = Status::indeterminate;
    result.kind = purpose;
    result.diagnostics.push_back(std::move(diagnostic));
    return result;
}

EidasQualification assess(const EidasTrustStore& trust, const PadesSubject& subject,
                           STACK_OF(X509)* supplemental, Time time, Source source, Kind purpose) {
    EidasQualification result;
    try {
        std::vector<std::vector<std::uint8_t>> intermediates;
        const auto less = [](X509* left, X509* right) { return X509_cmp(left, right) < 0; };
        std::set<X509*, decltype(less)> seen(less);
        seen.insert(subject.leaf.get());
        const auto add = [&](X509* cert) {
            if (seen.insert(cert).second) intermediates.push_back(encode(cert));
        };
        for (const auto& cert : subject.cms_certificates) add(cert.get());
        for (int i = 0; i < sk_X509_num(supplemental); ++i) add(sk_X509_value(supplemental, i));
        result = trust.assess_certificate(encode(subject.leaf.get()), intermediates, time, purpose);
    } catch (const Error& error) {
        result = unresolved(purpose, error.what());
    }
    result.reference_time = time;
    result.time_source = source;
    return result;
}

bool verified(const PdfSignatureValidation& signature) {
    return signature.integrity == PdfSignatureIntegrity::verified &&
        (signature.coverage == PdfSignatureCoverage::whole_file || signature.coverage == PdfSignatureCoverage::signed_revision);
}

bool proves_time(const PdfTimestampValidation& timestamp) {
    if (timestamp.integrity != PdfSignatureIntegrity::verified || !timestamp.generation_time ||
        !timestamp.certificate || timestamp.certificate->legacy_digest ||
        timestamp.certificate->revocation == PdfCertificateRevocation::revoked) return false;
    return timestamp.historical_time_trusted ||
        (timestamp.certificate->trust == PdfCertificateTrust::trusted &&
         timestamp.certificate->revocation == PdfCertificateRevocation::good &&
         (!timestamp.historical_chain || timestamp.historical_chain->status != PdfPadesEvidenceStatus::invalid));
}

struct Proof {
    Time time;
    Source source;
};

void prefer_earlier(std::optional<Proof>& proof, Time time, Source source) {
    if (!proof || time < proof->time) proof = Proof{time, source};
}

} // namespace

void assess_pdf_eidas(PdfSignatureReport& report, const EidasTrustStore& trust,
                      std::span<const PadesSignatureMaterial> materials, STACK_OF(X509)* supplemental) {
    report.eidas_lotl = trust.lotl();
    report.eidas_national_lists.assign(trust.lists().begin(), trust.lists().end());
    report.eidas_lists_as_of = trust.lists_as_of();
    std::vector<std::pair<std::size_t, Time>> document_proofs;
    for (std::size_t i = 0; i < report.signatures.size(); ++i) {
        auto& signature = report.signatures[i];
        const auto& material = materials[i];
        for (std::size_t t = 0; t < signature.timestamps.size(); ++t) {
            auto& timestamp = signature.timestamps[t];
            if (!timestamp.certificate) continue;
            if (verified(signature) && timestamp.integrity == PdfSignatureIntegrity::verified &&
                timestamp.generation_time && !timestamp.certificate->legacy_digest &&
                t < material.timestamps.size() && material.timestamps[t].leaf) {
                timestamp.certificate->eidas = assess(trust, material.timestamps[t], supplemental,
                    *timestamp.generation_time, Source::timestamp_generation, Kind::timestamp);
                if (timestamp.kind == PdfTimestampKind::document && proves_time(timestamp)) {
                    document_proofs.emplace_back(i, *timestamp.generation_time);
                }
            } else {
                timestamp.certificate->eidas = unresolved(Kind::timestamp, "The RFC 3161 token is not bound to a verified PDF revision");
            }
        }
    }
    for (std::size_t i = 0; i < report.signatures.size(); ++i) {
        auto& signature = report.signatures[i];
        if (signature.signers.empty()) continue;
        std::vector<std::optional<Proof>> proofs(signature.signers.size());
        if (verified(signature)) {
            for (const auto& timestamp : signature.timestamps) {
                if (timestamp.kind == PdfTimestampKind::document || !proves_time(timestamp) ||
                    !timestamp.signer_index || *timestamp.signer_index >= proofs.size()) continue;
                const auto source = timestamp.kind == PdfTimestampKind::signature_value ? Source::signature_timestamp : Source::vri_timestamp;
                prefer_earlier(proofs[*timestamp.signer_index], *timestamp.generation_time, source);
            }
            for (const auto& [seal, time] : document_proofs) {
                if (!timestamp_covers_signature(report.signatures[seal], signature)) continue;
                for (auto& proof : proofs) prefer_earlier(proof, time, Source::document_timestamp);
            }
        }
        const auto& material = materials[i];
        for (std::size_t s = 0; s < signature.signers.size(); ++s) {
            auto& signer = signature.signers[s];
            const auto& proof = proofs[s];
            if (!verified(signature) || signer.legacy_digest || s >= material.signers.size() || !material.signers[s].leaf) {
                signer.eidas = unresolved(Kind::unknown, "A verified PDF signature and its signing certificate are required");
            } else if (!proof) {
                signer.eidas = unresolved(Kind::unknown, "No trusted RFC 3161 proof of existence is available for the signature");
            } else {
                signer.eidas = assess(trust, material.signers[s], supplemental, proof->time, proof->source, Kind::unknown);
            }
        }
    }
}

} // namespace cydoclab::detail

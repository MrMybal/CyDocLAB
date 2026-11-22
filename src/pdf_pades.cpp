#include "pdf_pades.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <limits>
#include <map>
#include <utility>

#include <openssl/cms.h>
#include <openssl/err.h>
#include <openssl/x509v3.h>

#include "pdf_pades_revocation.hpp"

namespace cydoclab::detail {
namespace {

using Clock = std::chrono::sys_seconds;
using Status = PdfPadesEvidenceStatus;

template <auto Free, class Value>
auto own(Value* pointer) {
    return std::unique_ptr<Value, decltype(Free)>(pointer, Free);
}

void free_chain(STACK_OF(X509)* stack) {
    sk_X509_pop_free(stack, X509_free);
}

void free_view(STACK_OF(X509)* stack) {
    sk_X509_free(stack);
}

template <class Value, auto Decode, auto Free>
auto parse_der(std::span<const std::uint8_t> bytes) {
    auto result = own<Free>(static_cast<Value*>(nullptr));
    if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<long>::max())) return result;
    ERR_clear_error();
    const auto* cursor = bytes.data();
    result.reset(Decode(nullptr, &cursor, static_cast<long>(bytes.size())));
    if (cursor != bytes.data() + bytes.size()) result.reset();
    ERR_clear_error();
    return result;
}

struct NativeRecord {
    std::unique_ptr<X509, decltype(&X509_free)> cert{nullptr, X509_free};
    std::unique_ptr<X509_CRL, decltype(&X509_CRL_free)> crl{nullptr, X509_CRL_free};
    std::unique_ptr<OCSP_BASICRESP, decltype(&OCSP_BASICRESP_free)> ocsp{nullptr, OCSP_BASICRESP_free};
};

NativeRecord decode(PdfDssEvidence& evidence, std::span<const std::uint8_t> bytes) {
    NativeRecord result;
    if (evidence.status != PdfDssEvidenceStatus::decoded) return result;
    switch (evidence.kind) {
    case PdfDssEvidenceKind::certificate:
        result.cert = parse_der<X509, d2i_X509, X509_free>(bytes);
        break;
    case PdfDssEvidenceKind::crl:
        result.crl = parse_der<X509_CRL, d2i_X509_CRL, X509_CRL_free>(bytes);
        break;
    case PdfDssEvidenceKind::ocsp:
        if (const auto response = parse_der<OCSP_RESPONSE, d2i_OCSP_RESPONSE, OCSP_RESPONSE_free>(bytes)) {
            if (OCSP_response_status(response.get()) == OCSP_RESPONSE_STATUS_SUCCESSFUL) {
                result.ocsp.reset(OCSP_response_get1_basic(response.get()));
            } else {
                evidence.status = PdfDssEvidenceStatus::unsupported;
                evidence.diagnostic = "The embedded OCSP response does not have a successful response status";
                return result;
            }
        } else {
            result.ocsp = parse_der<OCSP_BASICRESP, d2i_OCSP_BASICRESP, OCSP_BASICRESP_free>(bytes);
        }
        break;
    case PdfDssEvidenceKind::vri_timestamp:
        if (!parse_der<CMS_ContentInfo, d2i_CMS_ContentInfo, CMS_ContentInfo_free>(bytes)) {
            evidence.status = PdfDssEvidenceStatus::malformed;
            evidence.diagnostic = "The VRI/TS stream does not contain one complete DER CMS object";
        }
        return result;
    }
    if (!result.cert && !result.crl && !result.ocsp) {
        evidence.status = PdfDssEvidenceStatus::malformed;
        evidence.diagnostic = "The DSS stream does not contain one complete DER object of the declared type";
    }
    return result;
}

std::string fingerprint(X509* cert) {
    std::array<std::uint8_t, EVP_MAX_MD_SIZE> bytes{};
    unsigned int size = 0;
    if (X509_digest(cert, EVP_sha256(), bytes.data(), &size) != 1) return {};
    constexpr std::string_view alphabet = "0123456789abcdef";
    std::string result;
    result.reserve(size * 2);
    for (unsigned int index = 0; index < size; ++index) {
        result.push_back(alphabet[bytes[index] >> 4]);
        result.push_back(alphabet[bytes[index] & 15]);
    }
    return result;
}

std::string subject_name(X509* cert) {
    const auto bio = own<BIO_free>(BIO_new(BIO_s_mem()));
    if (!bio || X509_NAME_print_ex(bio.get(), X509_get_subject_name(cert), 0, XN_FLAG_RFC2253) < 0) return {};
    char* text = nullptr;
    const auto length = BIO_get_mem_data(bio.get(), &text);
    return length > 0 ? std::string(text, static_cast<std::size_t>(length)) : std::string{};
}

struct Scope {
    Clock available_by;
    std::optional<std::size_t> sealed_revision;
};

bool in_scope(const PdfDssEvidence& evidence, const Scope& scope) {
    return evidence.status == PdfDssEvidenceStatus::decoded && evidence.present_in_dss_array &&
        (!scope.sealed_revision || std::ranges::find(evidence.dss_array_revisions, *scope.sealed_revision) !=
            evidence.dss_array_revisions.end());
}

bool can_renew(const PdfPadesChainEvidence& evidence, Clock later) {
    return evidence.status == Status::verified && evidence.valid_until && later < *evidence.valid_until;
}

struct DocumentSeal {
    std::size_t signature;
    std::size_t revision;
    Clock time;
};

bool usable_timestamp(const PdfTimestampValidation& timestamp) {
    return timestamp.integrity == PdfSignatureIntegrity::verified && timestamp.generation_time &&
        timestamp.certificate && !timestamp.certificate->legacy_digest;
}

} // namespace

struct PdfPadesBackend::Impl {
    std::vector<NativeRecord> records;
    std::unique_ptr<STACK_OF(X509), decltype(&free_view)> certificates{sk_X509_new_null(), free_view};

    Impl(PdfSignatureReport& report, std::span<const std::vector<std::uint8_t>> der) {
        if (!certificates) throw Error(ErrorCode::io, "Could not allocate the DSS certificate inventory");
        records.reserve(der.size());
        for (std::size_t index = 0; index < der.size(); ++index) {
            auto record = decode(report.dss_evidence[index], der[index]);
            if (record.cert && !sk_X509_push(certificates.get(), record.cert.get())) {
                throw Error(ErrorCode::io, "Could not add a certificate to the DSS inventory");
            }
            records.push_back(std::move(record));
        }
    }

    PdfPadesChainEvidence check_chain(const PdfSignatureReport& report, const PdfSignatureOptions& options,
        X509_STORE* trust, const PadesSubject& subject, Clock reference, Scope scope, int purpose) const {
        PdfPadesChainEvidence result;
        result.reference_time = reference;
        if (!trust || !subject.leaf || reference > scope.available_by ||
            !std::in_range<std::time_t>(reference.time_since_epoch().count())) {
            result.diagnostics.emplace_back("The historical certificate path or local trust source is unavailable");
            return result;
        }
        if (purpose == X509_PURPOSE_ANY && (X509_get_extension_flags(subject.leaf.get()) & EXFLAG_KUSAGE) != 0 &&
            (X509_get_key_usage(subject.leaf.get()) & (KU_DIGITAL_SIGNATURE | KU_NON_REPUDIATION)) == 0) {
            result.status = Status::invalid;
            result.diagnostics.emplace_back("The certificate key usage excludes signing");
            return result;
        }
        const auto candidates = own<free_view>(sk_X509_new_null());
        const auto ctx = own<X509_STORE_CTX_free>(X509_STORE_CTX_new());
        if (!candidates || !ctx) throw Error(ErrorCode::io, "Could not allocate the historical certificate path");
        const auto push = [&](X509* cert) {
            if (!sk_X509_push(candidates.get(), cert)) throw Error(ErrorCode::io, "Could not build the historical certificate pool");
        };
        for (const auto& cert : subject.cms_certificates) push(cert.get());
        std::vector<std::size_t> eligible;
        std::vector<PadesCrlArtifact> crls;
        for (std::size_t index = 0; index < records.size(); ++index) {
            if (!in_scope(report.dss_evidence[index], scope)) continue;
            eligible.push_back(index);
            if (records[index].cert) push(records[index].cert.get());
            if (records[index].crl) crls.push_back({index, records[index].crl.get()});
        }
        if (X509_STORE_CTX_init(ctx.get(), trust, subject.leaf.get(), candidates.get()) != 1 ||
            X509_STORE_CTX_set_purpose(ctx.get(), purpose) != 1) {
            result.diagnostics.emplace_back("Could not initialize historical certificate trust validation");
            return result;
        }
        X509_STORE_CTX_set_time(ctx.get(), 0, static_cast<std::time_t>(reference.time_since_epoch().count()));
        auto* params = X509_STORE_CTX_get0_param(ctx.get());
        X509_VERIFY_PARAM_set_auth_level(params, 2);
        X509_VERIFY_PARAM_set_depth(params, 16);
        if (X509_verify_cert(ctx.get()) != 1) {
            result.diagnostics.emplace_back(X509_verify_cert_error_string(X509_STORE_CTX_get_error(ctx.get())));
            return result;
        }
        const auto chain = own<free_chain>(X509_STORE_CTX_get1_chain(ctx.get()));
        const auto size = sk_X509_num(chain.get());
        if (size < 1) return result;
        for (int index = 0; index < size; ++index) {
            auto* certificate = sk_X509_value(chain.get(), index);
            if (!sk_X509_push(candidates.get(), certificate)) throw Error(ErrorCode::io, "Could not prepare the revocation issuers");
        }
        result.status = Status::verified;
        const PadesRevocationTrust revocation_trust{candidates.get(), sk_X509_value(chain.get(), size - 1)};
        for (int index = 0; index < size; ++index) {
            auto* certificate = sk_X509_value(chain.get(), index);
            PdfPadesCertificateEvidence entry;
            entry.subject = subject_name(certificate);
            entry.sha256 = fingerprint(certificate);
            entry.trust_anchor = index == size - 1;
            if (entry.trust_anchor) {
                result.chain.push_back(std::move(entry));
                continue;
            }
            if (const auto until = pades_asn1_time(X509_get0_notAfter(certificate)); until &&
                (!result.valid_until || *until < *result.valid_until)) result.valid_until = until;
            for (const auto artifact : eligible) {
                if (records[artifact].cert && X509_cmp(certificate, records[artifact].cert.get()) == 0) {
                    entry.embedded_certificate = artifact;
                    break;
                }
            }
            const bool present_in_cms = std::ranges::any_of(subject.cms_certificates, [&](const auto& item) {
                return X509_cmp(certificate, item.get()) == 0;
            });
            if (!present_in_cms && !entry.embedded_certificate && result.status != Status::invalid) {
                result.status = Status::indeterminate;
                result.diagnostics.emplace_back("A non-anchor certificate is absent from the applicable CMS and DSS data");
            }
            auto* issuer = sk_X509_value(chain.get(), index + 1);
            const PadesTimeWindow window{reference, scope.available_by};
            const auto merge = [&](PadesRevocationResult observation) {
                if (observation.status == PdfCertificateRevocation::revoked &&
                    entry.revocation != PdfCertificateRevocation::revoked) entry.revocation_evidence.clear();
                if (observation.status == PdfCertificateRevocation::revoked ||
                    (observation.status == PdfCertificateRevocation::good && entry.revocation != PdfCertificateRevocation::revoked)) {
                    entry.revocation = observation.status;
                    for (const auto id : observation.evidence) {
                        if (std::ranges::find(entry.revocation_evidence, id) == entry.revocation_evidence.end()) {
                            entry.revocation_evidence.push_back(id);
                        }
                    }
                } else if (observation.relevant && entry.diagnostic.empty()) {
                    entry.diagnostic = std::move(observation.diagnostic);
                }
            };
            entry.revocation = PdfCertificateRevocation::indeterminate;
            merge(check_dss_crls(crls, certificate, issuer, revocation_trust, window));
            for (const auto artifact : eligible) {
                const auto& record = records[artifact];
                if (!record.ocsp) continue;
                ERR_clear_error();
                auto observation = check_dss_ocsp(record.ocsp.get(), certificate, issuer, revocation_trust, crls,
                    window, options.ocsp_max_age_without_next_update);
                observation.evidence.push_back(artifact);
                merge(std::move(observation));
            }
            if (entry.revocation == PdfCertificateRevocation::revoked) {
                result.status = Status::invalid;
                entry.diagnostic = "Authenticated DSS evidence reports revocation at the reference time";
            } else if (entry.revocation == PdfCertificateRevocation::indeterminate && result.status != Status::invalid) {
                result.status = Status::indeterminate;
                if (entry.diagnostic.empty()) entry.diagnostic = "No applicable authenticated DSS revocation evidence";
            } else if (entry.revocation == PdfCertificateRevocation::good) {
                entry.diagnostic.clear();
            }
            result.chain.push_back(std::move(entry));
        }
        if (size == 1) {
            result.status = Status::indeterminate;
            result.diagnostics.emplace_back("A PDF signing certificate directly configured as a trust anchor has no revocation path");
        }
        return result;
    }
};

PdfPadesBackend::PdfPadesBackend(PdfSignatureReport& report, std::span<const std::vector<std::uint8_t>> der)
    : impl_(std::make_unique<Impl>(report, der)) {}

PdfPadesBackend::~PdfPadesBackend() = default;

STACK_OF(X509)* PdfPadesBackend::certificates() const {
    return impl_->certificates.get();
}

void PdfPadesBackend::assess(PdfSignatureReport& report, const PdfSignatureOptions& options, X509_STORE* trust,
                             std::span<const PadesSignatureMaterial> materials) const {
    const Scope available{report.validation_time, {}};
    using PathKey = std::tuple<const PadesSubject*, Clock, Clock, std::optional<std::size_t>, int>;
    std::map<PathKey, PdfPadesChainEvidence> cache;
    const auto check = [&](const PadesSubject& subject, Clock time, Scope scope, int purpose) {
        const PathKey key{&subject, time, scope.available_by, scope.sealed_revision, purpose};
        if (const auto existing = cache.find(key); existing != cache.end()) return existing->second;
        if (cache.size() >= options.max_pades_path_checks) {
            PdfPadesChainEvidence refused;
            refused.reference_time = time;
            refused.diagnostics.emplace_back("PAdES validation exceeded the configured certificate path check limit");
            return refused;
        }
        auto assessed = impl_->check_chain(report, options, trust, subject, time, scope, purpose);
        cache.emplace(key, assessed);
        return assessed;
    };
    const auto sealed = [](const DocumentSeal& seal) { return Scope{seal.time, seal.revision}; };
    const auto renews = [&](const PadesSubject& subject, Clock time, const DocumentSeal& seal) {
        if (seal.time < time) return false;
        const auto scope = sealed(seal);
        return can_renew(check(subject, time, scope, X509_PURPOSE_TIMESTAMP_SIGN), seal.time) &&
            check(subject, seal.time, scope, X509_PURPOSE_TIMESTAMP_SIGN).status == Status::verified;
    };
    std::vector<DocumentSeal> candidates;
    for (std::size_t index = 0; index < report.signatures.size(); ++index) {
        const auto& signature = report.signatures[index];
        if (signature.subfilter == "/ETSI.RFC3161" && signature.integrity == PdfSignatureIntegrity::verified &&
            signature.signed_revision && !signature.timestamps.empty() && !materials[index].timestamps.empty() &&
            signature.timestamps.front().kind == PdfTimestampKind::document &&
            usable_timestamp(signature.timestamps.front())) {
            candidates.push_back({index, *signature.signed_revision, *signature.timestamps.front().generation_time});
        }
    }
    std::ranges::sort(candidates, std::greater{}, &DocumentSeal::revision);
    std::vector<DocumentSeal> seals;
    const auto timestamp_proven = [&](const PadesSubject& subject, Clock time, std::size_t signature_index,
                                      const PdfTimestampValidation& timestamp) {
        const auto& historical = *timestamp.historical_chain;
        if (historical.status == Status::invalid) return false;
        const auto& signature = report.signatures[signature_index];
        for (const auto& seal : seals) {
            if (!timestamp_covers_signature(report.signatures[seal.signature], signature)) continue;
            if (timestamp.dss_evidence) {
                const auto& locations = report.dss_evidence[*timestamp.dss_evidence].timestamp_locations;
                if (std::ranges::none_of(locations, [&](const auto& location) {
                    return signature.vri_key && location.key == *signature.vri_key &&
                        !location.has_tu && location.revision == seal.revision;
                })) continue;
            }
            if (renews(subject, time, seal)) return true;
        }
        return historical.status == Status::verified &&
            check(subject, report.validation_time, available, X509_PURPOSE_TIMESTAMP_SIGN).status == Status::verified;
    };
    for (const auto& candidate : candidates) {
        auto& timestamp = report.signatures[candidate.signature].timestamps.front();
        const auto& subject = materials[candidate.signature].timestamps.front();
        timestamp.historical_chain = check(subject, candidate.time, available, X509_PURPOSE_TIMESTAMP_SIGN);
        timestamp.historical_time_trusted = timestamp_proven(subject, candidate.time, candidate.signature, timestamp);
        if (timestamp.historical_time_trusted) seals.push_back(candidate);
    }

    for (std::size_t index = 0; index < report.signatures.size(); ++index) {
        auto& signature = report.signatures[index];
        const auto& material = materials[index];
        for (std::size_t ts = 0; ts < signature.timestamps.size() && ts < material.timestamps.size(); ++ts) {
            auto& timestamp = signature.timestamps[ts];
            if (timestamp.kind == PdfTimestampKind::document || !usable_timestamp(timestamp) || !timestamp.signer_index) continue;
            const auto time = *timestamp.generation_time;
            const auto& subject = material.timestamps[ts];
            timestamp.historical_chain = check(subject, time, available, X509_PURPOSE_TIMESTAMP_SIGN);
            timestamp.historical_time_trusted = timestamp_proven(subject, time, index, timestamp);
        }
        if (signature.subfilter != "/ETSI.CAdES.detached") continue;
        auto& result = signature.pades;
        result.lt = result.lta = Status::indeterminate;
        if (signature.integrity == PdfSignatureIntegrity::invalid) {
            result.lt = result.lta = Status::invalid;
            continue;
        }
        if (signature.integrity != PdfSignatureIntegrity::verified || !signature.signed_revision ||
            material.signers.empty() || material.signers.size() != signature.signers.size()) {
            result.diagnostics.emplace_back("A byte-bound CAdES signature is required for PAdES long-term validation");
            continue;
        }
        struct ReferenceTime {
            Clock time;
            std::optional<std::size_t> signature_timestamp;
        };
        std::vector<std::vector<ReferenceTime>> proofs(material.signers.size());
        for (const auto& seal : seals) {
            if (timestamp_covers_signature(report.signatures[seal.signature], signature)) {
                for (auto& signer_proofs : proofs) signer_proofs.push_back({seal.time, {}});
            }
        }
        for (std::size_t ts = 0; ts < signature.timestamps.size() && ts < material.timestamps.size(); ++ts) {
            const auto& timestamp = signature.timestamps[ts];
            // ETSI baseline LT/LTA derives its reference time from a signature attribute or a document timestamp.
            if (timestamp.kind == PdfTimestampKind::signature_value && timestamp.historical_time_trusted &&
                timestamp.signer_index && *timestamp.signer_index < proofs.size()) {
                proofs[*timestamp.signer_index].push_back({*timestamp.generation_time, ts});
            }
        }
        bool all_verified = true;
        bool invalid_path = false;
        for (std::size_t signer = 0; signer < proofs.size(); ++signer) {
            auto& times = proofs[signer];
            std::ranges::sort(times, {}, &ReferenceTime::time);
            PdfPadesChainEvidence best;
            if (times.empty() || signature.signers[signer].legacy_digest) {
                best.diagnostics.emplace_back("No trusted time proof is available for this signer with a supported digest");
            } else {
                for (const auto& proof : times) {
                    auto candidate = check(material.signers[signer], proof.time, available, X509_PURPOSE_ANY);
                    if (candidate.status == Status::verified) {
                        best = std::move(candidate);
                        break;
                    }
                    if (best.status != Status::invalid) best = std::move(candidate);
                }
            }
            all_verified &= best.status == Status::verified;
            invalid_path |= best.status == Status::invalid;
            result.signer_chains.push_back(std::move(best));
        }
        if (invalid_path) result.lt = result.lta = Status::invalid;
        if (!all_verified) continue;
        if (!report.dss_inventory_complete) {
            result.diagnostics.emplace_back("The incomplete DSS inventory prevents a verified long-term verdict");
            continue;
        }
        result.lt = Status::verified;
        for (const auto& seal : seals) {
            if (!timestamp_covers_signature(report.signatures[seal.signature], signature)) continue;
            bool complete = true;
            for (std::size_t signer = 0; signer < proofs.size() && complete; ++signer) {
                complete = std::ranges::any_of(proofs[signer], [&](const ReferenceTime& proof) {
                    if (proof.time > seal.time) return false;
                    if (proof.signature_timestamp &&
                        !renews(material.timestamps[*proof.signature_timestamp], proof.time, seal)) return false;
                    return check(material.signers[signer], proof.time, sealed(seal), X509_PURPOSE_ANY).status == Status::verified;
                });
            }
            if (complete) {
                result.archive_timestamp_revisions.push_back(seal.revision);
                result.archive_covers_current_file |= report.signatures[seal.signature].coverage == PdfSignatureCoverage::whole_file;
            }
        }
        std::ranges::sort(result.archive_timestamp_revisions);
        if (!result.archive_timestamp_revisions.empty()) result.lta = Status::verified;
        else result.diagnostics.emplace_back("No trusted document timestamp seals sufficient DSS evidence");
    }
}

} // namespace cydoclab::detail

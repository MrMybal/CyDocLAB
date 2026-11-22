#include "eidas_archive_detail.hpp"
#include "eidas_archive_revocation.hpp"
#include "pdf_pades.hpp"
#include "pdf_signature_crypto.hpp"

#include <algorithm>
#include <array>
#include <ctime>

namespace cydoclab::detail::eidas {
namespace {

using Bytes = std::span<const std::uint8_t>;
using Status = EidasArchiveStatus;
using Revocation = EidasArchiveRevocation;

template <auto Free, class T>
auto own(T* value) { return std::unique_ptr<T, decltype(Free)>(value, Free); }

void free_certs(STACK_OF(X509)* chain) { sk_X509_pop_free(chain, X509_free); }
void free_crls(STACK_OF(X509_CRL)* crls) { sk_X509_CRL_pop_free(crls, X509_CRL_free); }
void free_view(STACK_OF(X509)* certs) { sk_X509_free(certs); }

struct DerField {
    int tag;
    int cls;
    Bytes encoded;
    Bytes content;
};

std::optional<DerField> take(Bytes& bytes) {
    if (bytes.empty() || !std::in_range<long>(bytes.size())) return {};
    const auto* start = bytes.data();
    const auto* cursor = start;
    long length = 0;
    int tag = 0, cls = 0;
    const auto flags = ASN1_get_object(&cursor, &length, &tag, &cls, static_cast<long>(bytes.size()));
    if ((flags & 0x81) != 0 || length < 0) return {};
    const auto header = static_cast<std::size_t>(cursor - start);
    const auto size = static_cast<std::size_t>(length);
    if (header > bytes.size() || size > bytes.size() - header) return {};
    const auto field = DerField{tag, cls, bytes.first(header + size), bytes.subspan(header, size)};
    bytes = bytes.subspan(header + size);
    return field;
}

using Ocsp = std::unique_ptr<OCSP_BASICRESP, decltype(&OCSP_BASICRESP_free)>;

// OpenSSL exposes CMS CRLs directly. It has no getter for the otherRevocationInfo choices in SignedData.
void collect_ocsp(Bytes token, std::vector<Ocsp>& responses) {
    constexpr std::array<std::uint8_t, 8> ocsp_oid{0x2b, 0x06, 0x01, 0x05, 0x05, 0x07, 0x10, 0x02};
    const auto outer = take(token);
    if (!outer) return;
    auto content = outer->content;
    if (!take(content)) return; // ContentInfo contentType.
    const auto explicit_content = take(content);
    if (!explicit_content) return;
    auto wrapper = explicit_content->content;
    const auto sequence = take(wrapper);
    if (!sequence) return;
    auto signed_data = sequence->content;
    for (unsigned i = 0; i < 3; ++i) {
        if (!take(signed_data)) return; // Version, digest algorithms and TSTInfo.
    }
    auto field = take(signed_data);
    if (field && field->cls == V_ASN1_CONTEXT_SPECIFIC && field->tag == 0) field = take(signed_data);
    if (!field || field->cls != V_ASN1_CONTEXT_SPECIFIC || field->tag != 1) return;
    auto revocation = field->content;
    while (const auto item = take(revocation)) {
        if (item->cls != V_ASN1_CONTEXT_SPECIFIC || item->tag != 1) continue;
        auto formats = item->content;
        const auto oid = take(formats);
        const auto entry = take(formats);
        if (!oid || oid->cls != V_ASN1_UNIVERSAL || oid->tag != V_ASN1_OBJECT ||
            !std::ranges::equal(oid->content, ocsp_oid) || !entry || !formats.empty()) continue;
        if (responses.size() >= 128) throw Error(ErrorCode::limit, "Too many OCSP responses in the ASiC-E timestamp chain");
        const auto* cursor = entry->encoded.data();
        const auto response = own<OCSP_RESPONSE_free>(d2i_OCSP_RESPONSE(nullptr, &cursor, static_cast<long>(entry->encoded.size())));
        if (!response || cursor != entry->encoded.data() + entry->encoded.size() ||
            OCSP_response_status(response.get()) != OCSP_RESPONSE_STATUS_SUCCESSFUL) continue;
        if (auto basic = own<OCSP_BASICRESP_free>(OCSP_response_get1_basic(response.get()))) responses.push_back(std::move(basic));
    }
}

std::vector<std::uint8_t> encode(X509* cert) {
    const int size = i2d_X509(cert, nullptr);
    if (size <= 0) throw Error(ErrorCode::malformed, "Could not encode an ASiC-E TSA certificate");
    std::vector<std::uint8_t> der(static_cast<std::size_t>(size));
    auto* output = der.data();
    if (i2d_X509(cert, &output) != size) throw Error(ErrorCode::malformed, "Could not encode an ASiC-E TSA certificate");
    return der;
}

auto path_at(X509_STORE* store, X509* leaf, STACK_OF(X509)* candidates, Time time) {
    auto chain = own<free_certs>(static_cast<STACK_OF(X509)*>(nullptr));
    const auto context = own<X509_STORE_CTX_free>(X509_STORE_CTX_new());
    const auto seconds = time.time_since_epoch().count();
    if (!store || !context || !std::in_range<std::time_t>(seconds) ||
        X509_STORE_CTX_init(context.get(), store, leaf, candidates) != 1 ||
        X509_STORE_CTX_set_purpose(context.get(), X509_PURPOSE_TIMESTAMP_SIGN) != 1) return chain;
    auto* params = X509_STORE_CTX_get0_param(context.get());
    X509_VERIFY_PARAM_set_auth_level(params, 2);
    X509_VERIFY_PARAM_set_depth(params, 16);
    X509_VERIFY_PARAM_set_time(params, static_cast<std::time_t>(seconds));
    if (X509_verify_cert(context.get()) == 1) chain.reset(X509_STORE_CTX_get1_chain(context.get()));
    return chain;
}

auto qualification_store(const TrustData* data, const EidasQualification& qualification) {
    auto store = own<X509_STORE_free>(static_cast<X509_STORE*>(nullptr));
    if (!data || qualification.status != EidasQualificationStatus::qualified) return store;
    store.reset(X509_STORE_new());
    if (!store || X509_STORE_set_flags(store.get(), X509_V_FLAG_PARTIAL_CHAIN) != 1) {
        throw Error(ErrorCode::io, "Could not initialize the qualified TSA trust store");
    }
    std::set<std::string> wanted;
    for (const auto& item : qualification.services) wanted.insert(item.service_certificate_sha256);
    for (const auto& service : data->services) {
        for (const auto& snapshot : service.history) {
            for (const auto& cert : snapshot.identities) {
                if (wanted.erase(fingerprint(cert.get())) && X509_STORE_add_cert(store.get(), cert.get()) != 1) {
                    throw Error(ErrorCode::io, "Could not add the listed TSA anchor");
                }
            }
        }
        if (wanted.empty()) break;
    }
    return store;
}

Revocation archive_revocation(STACK_OF(X509)* chain, STACK_OF(X509)* candidates, std::span<const PadesCrlArtifact> crls,
                             std::span<OCSP_BASICRESP* const> responses, Time generation, Time observed,
                             ArchiveRevocationRecovery& recovery, EidasArchiveTimestamp& stamp) {
    const auto count = sk_X509_num(chain);
    if (count < 2) return Revocation::indeterminate;
    const PadesRevocationTrust trust{candidates, sk_X509_value(chain, count - 1)};
    const PadesTimeWindow window{generation, observed};
    bool all_good = true;
    for (int i = 0; i + 1 < count; ++i) {
        auto* certificate = sk_X509_value(chain, i);
        auto* issuer = sk_X509_value(chain, i + 1);
        const auto status = recovery.check(certificate, issuer, trust, window, crls, responses, stamp);
        if (status == PdfCertificateRevocation::revoked) return Revocation::revoked;
        all_good &= status == PdfCertificateRevocation::good;
    }
    return all_good ? Revocation::good : Revocation::indeterminate;
}

bool earlier(const EidasArchiveTimestamp& before, const EidasArchiveTimestamp& after) {
    if (before.generation_time != after.generation_time) return before.generation_time < after.generation_time;
    const auto fraction = [](std::string_view time) {
        if (time.size() <= 16) return std::string_view{};
        time = time.substr(15, time.size() - 16);
        const auto last = time.find_last_not_of('0');
        return last == time.npos ? std::string_view{} : time.substr(0, last + 1);
    };
    return fraction(before.generalized_time) < fraction(after.generalized_time);
}

} // namespace

void check_archive_timestamps(EidasArchiveReport& report, const ArchiveEntries& entries,
                              const EidasArchiveOptions& options, Time as_of, const TrustData* timestamp_lists) {
    ArchiveRevocationRecovery recovery(options.revocation_recovery);
    PdfSignatureOptions config;
    config.trusted_pem_files = options.timestamp_trusted_pem_files;
    config.intermediate_pem_files = options.timestamp_intermediate_pem_files;
    config.crl_pem_files = options.timestamp_crl_pem_files;
    PdfSignatureCrypto crypto(config, as_of);
    struct Stamp {
        PadesSubject subject;
        PdfTimestampValidation validation;
    };
    std::vector<Stamp> material(report.timestamps.size());
    std::vector<std::unique_ptr<STACK_OF(X509_CRL), decltype(&free_crls)>> crl_storage;
    std::vector<PadesCrlArtifact> crls;
    std::vector<Ocsp> responses;
    auto candidates = own<free_view>(sk_X509_new_null());
    if (!candidates) throw Error(ErrorCode::io, "Could not initialize the timestamp certificate inventory");
    const auto add = [&](X509* cert) {
        if (!sk_X509_push(candidates.get(), cert)) throw Error(ErrorCode::io, "Could not retain a timestamp certificate");
    };
    const auto record_crl = [&](X509_CRL* crl) {
        if (crls.size() >= 128) throw Error(ErrorCode::limit, "Too many CRLs in the ASiC-E timestamp chain");
        crls.push_back({crls.size(), crl});
    };
    for (auto* crl : crypto.configured_crls()) record_crl(crl);
    auto* supplemental = crypto.supplemental_certificates();
    for (int i = 0; i < sk_X509_num(supplemental); ++i) add(sk_X509_value(supplemental, i));
    for (std::size_t i = 0; i < report.timestamps.size(); ++i) {
        auto& stamp = report.timestamps[i];
        auto& native = material[i];
        const auto& der = entries.at(stamp.token);
        const auto* cursor = der.data();
        auto token = own<CMS_ContentInfo_free>(der.empty() || !std::in_range<long>(der.size()) ? nullptr :
            d2i_CMS_ContentInfo(nullptr, &cursor, static_cast<long>(der.size())));
        if (!token || cursor != der.data() + der.size()) {
            stamp.integrity = Status::invalid;
            stamp.diagnostics.emplace_back("ASiC timestamp entry is not a complete RFC 3161 CMS token");
            continue;
        }
        crypto.verify_rfc3161(token.get(), entries.at(stamp.manifest), native.validation, &native.subject);
        const auto& checked = native.validation;
        stamp.diagnostics = checked.diagnostics;
        stamp.generation_time = checked.generation_time;
        stamp.generalized_time = checked.generalized_time;
        if (checked.certificate) stamp.signer_sha256 = checked.certificate->sha256;
        if (checked.integrity != PdfSignatureIntegrity::verified || !native.subject.leaf || !checked.certificate ||
            checked.certificate->legacy_digest || EVP_PKEY_get_security_bits(X509_get0_pubkey(native.subject.leaf.get())) < 112) {
            stamp.integrity = checked.integrity == PdfSignatureIntegrity::invalid ? Status::invalid : Status::indeterminate;
            continue;
        }
        stamp.integrity = Status::verified;
        if (native.subject.cms_certificates.size() > 64) throw Error(ErrorCode::limit, "Too many certificates in an ASiC-E timestamp");
        for (const auto& cert : native.subject.cms_certificates) add(cert.get());
        auto lists = own<free_crls>(CMS_get1_crls(token.get()));
        for (int j = 0; j < sk_X509_CRL_num(lists.get()); ++j) {
            record_crl(sk_X509_CRL_value(lists.get(), j));
        }
        if (lists) crl_storage.push_back(std::move(lists));
        collect_ocsp(der, responses);
    }
    std::vector<OCSP_BASICRESP*> ocsp_views;
    for (const auto& response : responses) ocsp_views.push_back(response.get());

    report.status = Status::verified;
    report.revocation_status = Status::verified;
    const auto first_possible = std::max(report.following_lotl.issued,
        report.original_tsl.archive_signing_time.value_or(report.original_tsl.issued));
    for (std::size_t i = 0; i < report.timestamps.size(); ++i) {
        auto& stamp = report.timestamps[i];
        const auto& native = material[i];
        if (stamp.integrity == Status::verified && (i == 0 ? *stamp.generation_time < first_possible :
            (report.timestamps[i - 1].generation_time && !earlier(report.timestamps[i - 1], stamp)))) {
            stamp.integrity = Status::invalid;
            stamp.diagnostics.emplace_back("ASiC timestamp chronology contradicts a protected list or an earlier timestamp");
        }
        if (stamp.integrity == Status::verified) {
            auto* leaf = native.subject.leaf.get();
            const auto generation = *stamp.generation_time;
            if (timestamp_lists) {
                std::vector<std::vector<std::uint8_t>> chain_der;
                for (const auto& cert : native.subject.cms_certificates) {
                    if (X509_cmp(cert.get(), leaf) != 0) chain_der.push_back(encode(cert.get()));
                }
                stamp.qualification = qualify(*timestamp_lists, encode(leaf), chain_der, generation, EidasCertificateKind::timestamp);
                stamp.qualification.time_source = EidasReferenceTimeSource::timestamp_generation;
            }
            auto store = qualification_store(timestamp_lists, stamp.qualification);
            auto path = path_at(store ? store.get() : crypto.trust_store(), leaf, candidates.get(), generation);
            if (!path && store) path = path_at(crypto.trust_store(), leaf, candidates.get(), generation);
            stamp.authority = path ? Status::verified : Status::indeterminate;
            if (native.validation.certificate->revocation == PdfCertificateRevocation::revoked) {
                stamp.revocation = Revocation::revoked;
            } else {
                stamp.revocation = path ? archive_revocation(path.get(), candidates.get(), crls, ocsp_views, generation, as_of,
                    recovery, stamp) : Revocation::indeterminate;
            }
            if (!path) stamp.diagnostics.emplace_back("No independent trust path for the timestamp authority at genTime");
            if (stamp.revocation == Revocation::indeterminate) stamp.diagnostics.emplace_back("Revocation evidence is incomplete at genTime");
        }
        if (stamp.revocation == Revocation::revoked || stamp.integrity == Status::invalid) report.status = Status::invalid;
        else if (report.status != Status::invalid && (stamp.integrity != Status::verified || stamp.authority != Status::verified)) {
            report.status = Status::indeterminate;
        }
        if (stamp.revocation == Revocation::revoked) report.revocation_status = Status::invalid;
        else if (report.revocation_status != Status::invalid && stamp.revocation != Revocation::good) {
            report.revocation_status = Status::indeterminate;
        }
    }
}

} // namespace cydoclab::detail::eidas

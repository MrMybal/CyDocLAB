#include "pdf_pades_revocation.hpp"

#include <ctime>
#include <memory>
#include <utility>

#include <openssl/x509v3.h>

namespace cydoclab::detail {
namespace {

template <auto Free, class Value>
auto own(Value* pointer) {
    return std::unique_ptr<Value, decltype(Free)>(pointer, Free);
}

bool has_purpose(X509* certificate, unsigned int purpose) {
    return (X509_get_extension_flags(certificate) & EXFLAG_KUSAGE) == 0 ||
        (X509_get_key_usage(certificate) & purpose) != 0;
}

} // namespace

bool pades_secure_signature(int signature_nid, X509* signer) {
    auto* key = X509_get0_pubkey(signer);
    if (!key || EVP_PKEY_get_security_bits(key) < 112) return false;
    if (signature_nid == NID_ED25519 || signature_nid == NID_ED448) return true;
    int digest = NID_undef;
    if (OBJ_find_sigid_algs(signature_nid, &digest, nullptr) != 1) return false;
    const auto* md = EVP_get_digestbynid(digest);
    return md && EVP_MD_get_size(md) >= 28;
}

bool pades_valid_at(X509* certificate, std::chrono::sys_seconds when) {
    const auto before = pades_asn1_time(X509_get0_notBefore(certificate));
    const auto after = pades_asn1_time(X509_get0_notAfter(certificate));
    return before && after && *before <= when && when < *after;
}

namespace {

bool no_check_extension(X509* responder) {
    const auto index = X509_get_ext_by_NID(responder, NID_id_pkix_OCSP_noCheck, -1);
    if (index < 0 || X509_get_ext_by_NID(responder, NID_id_pkix_OCSP_noCheck, index) >= 0) return false;
    auto* extension = X509_get_ext(responder, index);
    const auto* value = X509_EXTENSION_get_data(extension);
    const auto* bytes = ASN1_STRING_get0_data(value);
    return ASN1_STRING_length(value) == 2 && bytes[0] == V_ASN1_NULL && bytes[1] == 0;
}

bool responder_authorized(OCSP_BASICRESP* response, X509* responder, X509* issuer, STACK_OF(X509)* candidates,
                          std::chrono::sys_seconds produced_at) {
    const auto seconds = produced_at.time_since_epoch().count();
    if (!std::in_range<std::time_t>(seconds) || !pades_valid_at(issuer, produced_at) ||
        !pades_valid_at(responder, produced_at) || !has_purpose(responder, KU_DIGITAL_SIGNATURE)) return false;
    const bool direct = X509_cmp(responder, issuer) == 0;
    if (!direct && (X509_check_issued(issuer, responder) != X509_V_OK ||
        (X509_get_extended_key_usage(responder) & XKU_OCSP_SIGN) == 0 ||
        (X509_get_extension_flags(responder) & EXFLAG_XKUSAGE) == 0)) return false;
    const auto store = own<X509_STORE_free>(X509_STORE_new());
    if (!store || X509_STORE_add_cert(store.get(), issuer) != 1 ||
        X509_STORE_set_flags(store.get(), X509_V_FLAG_PARTIAL_CHAIN) != 1) return false;
    auto* params = X509_STORE_get0_param(store.get());
    X509_VERIFY_PARAM_set_time(params, static_cast<std::time_t>(seconds));
    X509_VERIFY_PARAM_set_auth_level(params, 2);
    return OCSP_basic_verify(response, candidates, store.get(), OCSP_NOEXPLICIT) == 1;
}

} // namespace

std::optional<std::chrono::sys_seconds> pades_asn1_time(const ASN1_TIME* value) {
    std::tm parsed{};
    if (!value || ASN1_TIME_to_tm(value, &parsed) != 1) return {};
    namespace chrono = std::chrono;
    const auto date = chrono::year(parsed.tm_year + 1900) / static_cast<unsigned>(parsed.tm_mon + 1) /
        static_cast<unsigned>(parsed.tm_mday);
    if (!date.ok()) return {};
    return chrono::sys_days(date) + chrono::hours(parsed.tm_hour) + chrono::minutes(parsed.tm_min) + chrono::seconds(parsed.tm_sec);
}

PadesRevocationResult check_dss_ocsp(OCSP_BASICRESP* response, X509* certificate, X509* issuer,
    PadesRevocationTrust trust, std::span<const PadesCrlArtifact> responder_crls, PadesTimeWindow window,
    std::chrono::seconds max_age_without_next_update) {
    PadesRevocationResult result;
    OCSP_SINGLERESP* match = nullptr;
    for (int index = 0; index < OCSP_resp_count(response); ++index) {
        auto* single = OCSP_resp_get0(response, index);
        const auto* id = OCSP_SINGLERESP_get0_id(single);
        ASN1_OBJECT* algorithm = nullptr;
        if (!id || OCSP_id_get0_info(nullptr, &algorithm, nullptr, nullptr, const_cast<OCSP_CERTID*>(id)) != 1) continue;
        const auto nid = OBJ_obj2nid(algorithm);
        const auto* digest = EVP_get_digestbynid(nid);
        if (!digest || (nid != NID_sha1 && EVP_MD_get_size(digest) < 28)) continue;
        const auto target = own<OCSP_CERTID_free>(OCSP_cert_to_id(digest, certificate, issuer));
        if (!target || OCSP_id_cmp(target.get(), id) != 0) continue;
        result.relevant = true;
        if (match) {
            result.diagnostic = "The OCSP response contains duplicate entries for this certificate";
            return result;
        }
        match = single;
    }
    if (!match) return result;
    if (OCSP_BASICRESP_get_ext_by_critical(response, 1, -1) >= 0 || OCSP_SINGLERESP_get_ext_by_critical(match, 1, -1) >= 0) {
        result.diagnostic = "The OCSP response contains an unsupported critical extension";
        return result;
    }
    X509* responder = nullptr;
    const auto produced = pades_asn1_time(OCSP_resp_get0_produced_at(response));
    const auto* signature_algorithm = OCSP_resp_get0_tbs_sigalg(response);
    const ASN1_OBJECT* signature_oid = nullptr;
    if (signature_algorithm) X509_ALGOR_get0(&signature_oid, nullptr, nullptr, signature_algorithm);
    if (!produced || *produced > window.available_by || OCSP_resp_get0_signer(response, &responder, trust.certificates) != 1 ||
        !responder || !signature_oid || !pades_secure_signature(OBJ_obj2nid(signature_oid), responder) ||
        !responder_authorized(response, responder, issuer, trust.certificates, *produced)) {
        result.diagnostic = "The OCSP signature, responder authorization or production time is invalid";
        return result;
    }
    if (X509_cmp(responder, issuer) != 0 && !no_check_extension(responder)) {
        auto check = check_dss_crls(responder_crls, responder, issuer, trust, {*produced, window.available_by});
        if (check.status != PdfCertificateRevocation::good) {
            result.diagnostic = check.status == PdfCertificateRevocation::revoked ? "The delegated OCSP responder was revoked" :
                "Revocation evidence is missing for the delegated OCSP responder";
            return result;
        }
        result.evidence = std::move(check.evidence);
    }
    ASN1_GENERALIZEDTIME* first_value = nullptr;
    ASN1_GENERALIZEDTIME* last_value = nullptr;
    ASN1_GENERALIZEDTIME* revoked_value = nullptr;
    const auto status = OCSP_single_get0_status(match, nullptr, &revoked_value, &first_value, &last_value);
    const auto first = pades_asn1_time(first_value);
    const auto last = pades_asn1_time(last_value);
    if (!first || *first > *produced || (last_value && (!last || *last <= *first))) {
        result.diagnostic = "The OCSP response contains an invalid status interval";
        return result;
    }
    if (status == V_OCSP_CERTSTATUS_REVOKED) {
        const auto revoked = pades_asn1_time(revoked_value);
        if (revoked && *revoked <= *first && *revoked <= window.reference) {
            result.status = PdfCertificateRevocation::revoked;
            return result;
        }
    }
    if (status == V_OCSP_CERTSTATUS_GOOD && *first <= window.reference &&
        (last ? window.reference < *last : window.reference - *first <= max_age_without_next_update)) {
        result.status = PdfCertificateRevocation::good;
    } else {
        result.diagnostic = "The OCSP response does not establish good status at the reference time";
    }
    return result;
}

} // namespace cydoclab::detail

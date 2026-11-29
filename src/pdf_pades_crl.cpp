#include "pdf_pades_revocation.hpp"

#include <algorithm>
#include <ctime>
#include <iterator>
#include <memory>
#include <ranges>
#include <utility>

#include <openssl/err.h>
#include <openssl/x509v3.h>

namespace cydoclab::detail {
namespace {

using Time = std::chrono::sys_seconds;
using Revocation = PdfCertificateRevocation;
constexpr unsigned int all_reasons = 0x1fe; // ReasonFlags positions 1 through 8.

template <auto Free, class Value>
auto own(Value* pointer) {
    return std::unique_ptr<Value, decltype(Free)>(pointer, Free);
}

void free_chain(STACK_OF(X509)* chain) {
    sk_X509_pop_free(chain, X509_free);
}

void append_evidence(std::vector<std::size_t>& evidence, std::span<const std::size_t> source) {
    for (const auto index : source) {
        if (std::ranges::find(evidence, index) == evidence.end()) evidence.push_back(index);
    }
}

bool has_directory_name(const GENERAL_NAMES* names, const X509_NAME* name) {
    for (int index = 0; index < sk_GENERAL_NAME_num(names); ++index) {
        const auto* item = sk_GENERAL_NAME_value(names, index);
        if (item->type == GEN_DIRNAME && X509_NAME_cmp(item->d.dirn, name) == 0) return true;
    }
    return false;
}

const X509_NAME* single_directory_name(const GENERAL_NAMES* names) {
    const X509_NAME* result = nullptr;
    for (int index = 0; index < sk_GENERAL_NAME_num(names); ++index) {
        const auto* item = sk_GENERAL_NAME_value(names, index);
        if (item->type != GEN_DIRNAME) continue;
        if (result && X509_NAME_cmp(result, item->d.dirn) != 0) return nullptr;
        result = item->d.dirn;
    }
    return result;
}

bool names_overlap(const GENERAL_NAMES* first, const GENERAL_NAMES* second) {
    for (int left = 0; left < sk_GENERAL_NAME_num(first); ++left) {
        for (int right = 0; right < sk_GENERAL_NAME_num(second); ++right) {
            if (GENERAL_NAME_cmp(sk_GENERAL_NAME_value(first, left), sk_GENERAL_NAME_value(second, right)) == 0) return true;
        }
    }
    return false;
}

bool distribution_names_match(DIST_POINT_NAME* idp, DIST_POINT_NAME* dp, const GENERAL_NAMES* dp_issuer,
                              const X509_NAME* crl_issuer, const X509_NAME* certificate_issuer) {
    if (!idp) return true;
    const auto relative = [](DIST_POINT_NAME* point, const X509_NAME* base) {
        auto name = own<DIST_POINT_NAME_free>(point && point->type == 1
            ? static_cast<DIST_POINT_NAME*>(ASN1_item_dup(ASN1_ITEM_rptr(DIST_POINT_NAME), point)) : nullptr);
        if (name && (!base || DIST_POINT_set_dpname(name.get(), base) != 1)) name.reset();
        return name;
    };
    if (idp->type == 0) {
        if (!dp || dp->type == 0) return names_overlap(idp->name.fullname, dp ? dp->name.fullname : dp_issuer);
        const auto name = relative(dp, dp_issuer ? single_directory_name(dp_issuer) : certificate_issuer);
        return name && name->dpname && has_directory_name(idp->name.fullname, name->dpname);
    }
    const auto idp_name = relative(idp, crl_issuer);
    if (!idp_name || !idp_name->dpname) return false;
    if (!dp || dp->type == 0) return has_directory_name(dp ? dp->name.fullname : dp_issuer, idp_name->dpname);
    const auto dp_name = relative(dp, dp_issuer ? single_directory_name(dp_issuer) : certificate_issuer);
    return dp_name && dp_name->dpname && X509_NAME_cmp(idp_name->dpname, dp_name->dpname) == 0;
}

unsigned int reason_mask(const ASN1_BIT_STRING* bits) {
    if (!bits) return all_reasons;
    unsigned int mask = 0;
    for (int bit = 1; bit <= 8; ++bit) {
        if (ASN1_BIT_STRING_get_bit(bits, bit)) mask |= 1u << bit;
    }
    return mask;
}

unsigned int applicability(const CRL_DIST_POINTS* points, const ISSUING_DIST_POINT* idp, X509* certificate,
                           const X509_NAME* crl_issuer) {
    const auto* issuer = X509_get_issuer_name(certificate);
    const bool direct = X509_NAME_cmp(crl_issuer, issuer) == 0;
    const bool ca = X509_check_ca(certificate) > 0;
    if (idp && (idp->onlyattr || (idp->onlyCA && !ca) || (idp->onlyuser && ca))) return 0;
    const auto scope = idp ? reason_mask(idp->onlysomereasons) : all_reasons;
    if (!points) return direct && (!idp || !idp->distpoint) ? scope : 0;
    unsigned int result = 0;
    for (int index = 0; index < sk_DIST_POINT_num(points); ++index) {
        const auto* point = sk_DIST_POINT_value(points, index);
        const bool matching_issuer = point->CRLissuer
            ? idp && idp->indirectCRL && has_directory_name(point->CRLissuer, crl_issuer) : direct;
        if (matching_issuer && (!idp || distribution_names_match(idp->distpoint, point->distpoint,
            point->CRLissuer, crl_issuer, issuer))) {
            result |= scope & reason_mask(point->reasons);
        }
    }
    return result;
}

struct Entry {
    int reason = CRL_REASON_UNSPECIFIED;
    Time effective;
};

bool allowed_entry_extensions(X509_REVOKED* entry) {
    for (int index = 0; index < X509_REVOKED_get_ext_count(entry); ++index) {
        auto* extension = X509_REVOKED_get_ext(entry, index);
        const auto nid = OBJ_obj2nid(X509_EXTENSION_get_object(extension));
        if (X509_EXTENSION_get_critical(extension) && nid != NID_certificate_issuer) return false;
    }
    return true;
}

bool find_entry(X509_CRL* crl, X509* certificate, bool indirect, bool delta,
                Time issued, unsigned int reasons, std::optional<Entry>& result) {
    const auto* wanted_issuer = X509_get_issuer_name(certificate);
    const auto* serial = X509_get0_serialNumber(certificate);
    auto issuer = own<GENERAL_NAMES_free>(static_cast<GENERAL_NAMES*>(nullptr));
    auto* entries = X509_CRL_get_REVOKED(crl);
    // Preserve encoded order. certificateIssuer is inherited by subsequent entries.
    for (int index = 0; index < sk_X509_REVOKED_num(entries); ++index) {
        auto* entry = sk_X509_REVOKED_value(entries, index);
        if (!allowed_entry_extensions(entry)) return false;
        int critical = -1;
        auto named = own<GENERAL_NAMES_free>(static_cast<GENERAL_NAMES*>(
            X509_REVOKED_get_ext_d2i(entry, NID_certificate_issuer, &critical, nullptr)));
        if (critical != -1) {
            if (!named || !indirect || critical != 1 || !single_directory_name(named.get())) return false;
            issuer = std::move(named);
        }
        const bool matching_issuer = issuer ? has_directory_name(issuer.get(), wanted_issuer) :
            X509_NAME_cmp(X509_CRL_get_issuer(crl), wanted_issuer) == 0;
        if (!matching_issuer || ASN1_INTEGER_cmp(serial, X509_REVOKED_get0_serialNumber(entry)) != 0) continue;
        if (result) return false;
        const auto date = pades_asn1_time(X509_REVOKED_get0_revocationDate(entry));
        if (!date || *date > issued) return false;
        const auto reason = own<ASN1_ENUMERATED_free>(static_cast<ASN1_ENUMERATED*>(
            X509_REVOKED_get_ext_d2i(entry, NID_crl_reason, &critical, nullptr)));
        if (!reason && critical != -1) return false;
        const auto code = reason ? ASN1_ENUMERATED_get(reason.get()) : CRL_REASON_UNSPECIFIED;
        if (code < 0 || code == 7 || code > CRL_REASON_AA_COMPROMISE ||
            (code == CRL_REASON_REMOVE_FROM_CRL && !delta)) return false;
        const auto bit = code == CRL_REASON_REMOVE_FROM_CRL ? CRL_REASON_CERTIFICATE_HOLD :
            (code >= CRL_REASON_PRIVILEGE_WITHDRAWN ? code - 2 : code);
        if (bit != 0 && (reasons & (1u << bit)) == 0) continue;
        const auto invalidity = own<ASN1_GENERALIZEDTIME_free>(static_cast<ASN1_GENERALIZEDTIME*>(
            X509_REVOKED_get_ext_d2i(entry, NID_invalidity_date, &critical, nullptr)));
        const auto invalid_since = pades_asn1_time(invalidity.get());
        if ((!invalidity && critical != -1) || (invalidity && !invalid_since)) return false;
        result = Entry{static_cast<int>(code),
            code != CRL_REASON_REMOVE_FROM_CRL && invalid_since ? std::min(*date, *invalid_since) : *date};
    }
    return true;
}

const ASN1_OCTET_STRING* extension_value(X509_CRL* crl, int nid) {
    const auto index = X509_CRL_get_ext_by_NID(crl, nid, -1);
    return index < 0 ? nullptr : X509_EXTENSION_get_data(X509_CRL_get_ext(crl, index));
}

bool same_extension(X509_CRL* first, X509_CRL* second, int nid) {
    const auto* a = extension_value(first, nid);
    const auto* b = extension_value(second, nid);
    return a && b ? ASN1_STRING_cmp(a, b) == 0 : a == b;
}

bool crl_extensions_supported(X509_CRL* crl) {
    for (int index = 0; index < X509_CRL_get_ext_count(crl); ++index) {
        auto* extension = X509_CRL_get_ext(crl, index);
        const auto nid = OBJ_obj2nid(X509_EXTENSION_get_object(extension));
        if (X509_EXTENSION_get_critical(extension) && nid != NID_authority_key_identifier &&
            nid != NID_crl_number && nid != NID_delta_crl && nid != NID_issuing_distribution_point) return false;
    }
    return true;
}

bool valid_number(const ASN1_INTEGER* number) {
    return number && ASN1_STRING_type(number) == V_ASN1_INTEGER &&
        ASN1_STRING_length(number) > 0 && ASN1_STRING_length(number) <= 20;
}

struct CheckedCrl {
    PadesCrlArtifact artifact;
    X509* signer = nullptr;
    Time issued;
    Time next;
    unsigned int reasons = 0;
    std::unique_ptr<ASN1_INTEGER, decltype(&ASN1_INTEGER_free)> number{nullptr, ASN1_INTEGER_free};
    std::unique_ptr<ASN1_INTEGER, decltype(&ASN1_INTEGER_free)> base_number{nullptr, ASN1_INTEGER_free};
    std::optional<Entry> entry;
    std::vector<std::size_t> signer_evidence;
};

bool scope_matches(const CheckedCrl& first, const CheckedCrl& second) {
    return X509_NAME_cmp(X509_CRL_get_issuer(first.artifact.crl), X509_CRL_get_issuer(second.artifact.crl)) == 0 &&
        EVP_PKEY_eq(X509_get0_pubkey(first.signer), X509_get0_pubkey(second.signer)) == 1 &&
        same_extension(first.artifact.crl, second.artifact.crl, NID_issuing_distribution_point);
}

bool compatible_base(const CheckedCrl& base, const CheckedCrl& delta) {
    return !base.base_number && base.number && base.issued <= delta.issued &&
        same_extension(base.artifact.crl, delta.artifact.crl, NID_authority_key_identifier) &&
        ASN1_INTEGER_cmp(base.number.get(), delta.base_number.get()) >= 0 &&
        ASN1_INTEGER_cmp(base.number.get(), delta.number.get()) < 0;
}

bool more_recent(const CheckedCrl& first, const CheckedCrl& second) {
    if (first.issued != second.issued) return first.issued > second.issued;
    if (first.number && second.number) {
        const auto order = ASN1_INTEGER_cmp(first.number.get(), second.number.get());
        if (order != 0) return order > 0;
    } else if (static_cast<bool>(first.number) != static_cast<bool>(second.number)) {
        return static_cast<bool>(first.number);
    }
    return static_cast<bool>(first.base_number) && !second.base_number;
}

PadesRevocationResult evaluate(std::span<const PadesCrlArtifact> crls, X509* target, X509* issuer,
    PadesRevocationTrust trust, PadesTimeWindow window, bool allow_delegated_signer,
    std::optional<std::size_t> excluded = {});

auto crl_signer_path(X509* signer, PadesRevocationTrust trust, Time when) {
    auto result = own<free_chain>(static_cast<STACK_OF(X509)*>(nullptr));
    const auto seconds = when.time_since_epoch().count();
    if (!trust.anchor || !std::in_range<std::time_t>(seconds)) return result;
    const auto store = own<X509_STORE_free>(X509_STORE_new());
    const auto context = own<X509_STORE_CTX_free>(X509_STORE_CTX_new());
    if (!store || !context || X509_STORE_add_cert(store.get(), trust.anchor) != 1 ||
        X509_STORE_set_flags(store.get(), X509_V_FLAG_PARTIAL_CHAIN) != 1 ||
        X509_STORE_CTX_init(context.get(), store.get(), signer, trust.certificates) != 1 ||
        X509_STORE_CTX_set_purpose(context.get(), X509_PURPOSE_CRL_SIGN) != 1) return result;
    X509_STORE_CTX_set_time(context.get(), 0, static_cast<std::time_t>(seconds));
    auto* params = X509_STORE_CTX_get0_param(context.get());
    X509_VERIFY_PARAM_set_auth_level(params, 2);
    X509_VERIFY_PARAM_set_depth(params, 16);
    if (X509_verify_cert(context.get()) == 1) result.reset(X509_STORE_CTX_get1_chain(context.get()));
    return result;
}

bool authorize_signer(CheckedCrl& result, X509* signer, X509* issuer, const AUTHORITY_KEYID* authority,
                      PadesRevocationTrust trust, std::span<const PadesCrlArtifact> crls, PadesTimeWindow window) {
    auto* crl = result.artifact.crl;
    if (X509_NAME_cmp(X509_CRL_get_issuer(crl), X509_get_subject_name(signer)) != 0 ||
        !pades_valid_at(signer, result.issued) ||
        ((X509_get_extension_flags(signer) & EXFLAG_KUSAGE) != 0 && (X509_get_key_usage(signer) & KU_CRL_SIGN) == 0) ||
        (authority && X509_check_akid(signer, authority) != X509_V_OK) ||
        !pades_secure_signature(X509_CRL_get_signature_nid(crl), signer) ||
        X509_CRL_verify(crl, X509_get0_pubkey(signer)) != 1) return false;
    const auto path = crl_signer_path(signer, trust, result.issued);
    if (!path) return false;
    std::vector<std::size_t> evidence;
    if (X509_cmp(signer, issuer) != 0) {
        for (int index = 0; index + 1 < sk_X509_num(path.get()); ++index) {
            auto* leaf = sk_X509_value(path.get(), index);
            auto* ca = sk_X509_value(path.get(), index + 1);
            const auto status = evaluate(crls, leaf, ca, trust, {result.issued, window.available_by}, false, result.artifact.index);
            if (status.status != Revocation::good) return false;
            append_evidence(evidence, status.evidence);
        }
    }
    result.signer = signer;
    result.signer_evidence = std::move(evidence);
    return true;
}

std::optional<CheckedCrl> check(PadesCrlArtifact artifact, X509* target, X509* issuer, const CRL_DIST_POINTS* points,
    PadesRevocationTrust trust, std::span<const PadesCrlArtifact> crls, PadesTimeWindow window,
    bool allow_delegated_signer, std::string& diagnostic) {
    auto* crl = artifact.crl;
    int critical = -1;
    const auto idp = own<ISSUING_DIST_POINT_free>(static_cast<ISSUING_DIST_POINT*>(
        X509_CRL_get_ext_d2i(crl, NID_issuing_distribution_point, &critical, nullptr)));
    if ((!idp && critical != -1) || (idp && critical != 1)) return {};
    const auto reasons = applicability(points, idp.get(), target, X509_CRL_get_issuer(crl));
    if (reasons == 0) return {};
    diagnostic = "A scoped DSS CRL could not be authenticated or has invalid metadata";
    if (!crl_extensions_supported(crl)) return {};
    const auto first = pades_asn1_time(X509_CRL_get0_lastUpdate(crl));
    const auto last = pades_asn1_time(X509_CRL_get0_nextUpdate(crl));
    if (!first || !last || *first >= *last || *first > window.available_by) return {};
    CheckedCrl result{artifact, nullptr, *first, *last, reasons};
    result.number.reset(static_cast<ASN1_INTEGER*>(X509_CRL_get_ext_d2i(crl, NID_crl_number, &critical, nullptr)));
    if (critical != -1 && !valid_number(result.number.get())) return {};
    result.base_number.reset(static_cast<ASN1_INTEGER*>(X509_CRL_get_ext_d2i(crl, NID_delta_crl, &critical, nullptr)));
    if (critical != -1 && (critical != 1 || !valid_number(result.base_number.get()) || !result.number ||
        ASN1_INTEGER_cmp(result.base_number.get(), result.number.get()) >= 0)) return {};
    const auto authority = own<AUTHORITY_KEYID_free>(static_cast<AUTHORITY_KEYID*>(
        X509_CRL_get_ext_d2i(crl, NID_authority_key_identifier, &critical, nullptr)));
    if (!authority && critical != -1) return {};
    if (!find_entry(crl, target, idp && idp->indirectCRL, static_cast<bool>(result.base_number),
        *first, reasons, result.entry)) return {};
    if (!authorize_signer(result, issuer, issuer, authority.get(), trust, crls, window) && allow_delegated_signer) {
        for (int index = 0; index < sk_X509_num(trust.certificates); ++index) {
            auto* candidate = sk_X509_value(trust.certificates, index);
            if (X509_cmp(candidate, issuer) != 0 &&
                authorize_signer(result, candidate, issuer, authority.get(), trust, crls, window)) break;
        }
    }
    if (!result.signer) return {};
    return result;
}

void use_crl(PadesRevocationResult& result, const CheckedCrl& crl) {
    append_evidence(result.evidence, std::span(&crl.artifact.index, 1));
    append_evidence(result.evidence, crl.signer_evidence);
}

bool permanent_revocation(const std::optional<Entry>& entry, Time reference) {
    return entry && entry->effective <= reference && entry->reason != CRL_REASON_REMOVE_FROM_CRL &&
        entry->reason != CRL_REASON_CERTIFICATE_HOLD;
}

bool revoked_by(const CheckedCrl& crl, const CheckedCrl* base, Time reference) {
    auto entry = crl.entry;
    if (entry && entry->effective > reference) entry.reset();
    if (!entry && base && base->entry && base->entry->effective <= reference) entry = base->entry;
    return entry && entry->reason != CRL_REASON_REMOVE_FROM_CRL;
}

bool same_publication(const CheckedCrl& first, const CheckedCrl& second) {
    return first.issued == second.issued &&
        (first.number && second.number ? ASN1_INTEGER_cmp(first.number.get(), second.number.get()) == 0 :
            !first.number && !second.number);
}

PadesRevocationResult evaluate(std::span<const PadesCrlArtifact> crls, X509* target, X509* issuer,
    PadesRevocationTrust trust, PadesTimeWindow window, bool allow_delegated_signer, std::optional<std::size_t> excluded) {
    PadesRevocationResult result;
    if (crls.empty() || !trust.anchor) return result;
    int critical = -1;
    const auto points = own<CRL_DIST_POINTS_free>(static_cast<CRL_DIST_POINTS*>(
        X509_get_ext_d2i(target, NID_crl_distribution_points, &critical, nullptr)));
    if (!points && critical != -1) {
        result.relevant = true;
        result.diagnostic = "The certificate CRL distribution points are malformed";
        return result;
    }
    std::vector<std::vector<CheckedCrl>> groups;
    for (const auto artifact : crls) {
        if (excluded == artifact.index) continue;
        ERR_clear_error();
        std::string diagnostic;
        auto candidate = check(artifact, target, issuer, points.get(), trust, crls, window, allow_delegated_signer, diagnostic);
        if (candidate || !diagnostic.empty()) {
            result.relevant = true;
            if (!candidate && result.diagnostic.empty()) result.diagnostic = std::move(diagnostic);
        }
        if (!candidate) continue;
        auto group = std::ranges::find_if(groups, [&](const auto& items) {
            return scope_matches(items.front(), *candidate);
        });
        if (group == groups.end()) groups.emplace_back().push_back(std::move(*candidate));
        else group->push_back(std::move(*candidate));
    }
    unsigned int covered = 0;
    for (auto& group : groups) {
        std::ranges::sort(group, more_recent);
        const auto base_for = [&](const CheckedCrl& delta) -> const CheckedCrl* {
            const auto base = std::ranges::find_if(group, [&](const auto& candidate) { return compatible_base(candidate, delta); });
            return base == group.end() ? nullptr : &*base;
        };
        for (const auto& crl : group) {
            if (!permanent_revocation(crl.entry, window.reference)) continue;
            const auto* base = crl.base_number ? base_for(crl) : nullptr;
            if (crl.base_number && !base) continue;
            result.status = Revocation::revoked;
            use_crl(result, crl);
            if (base) use_crl(result, *base);
            return result;
        }
        const auto active = std::ranges::find_if(group, [&](const auto& crl) {
            return crl.issued <= window.reference && window.reference < crl.next;
        });
        if (active == group.end()) continue;
        const auto* base = active->base_number ? base_for(*active) : nullptr;
        if (active->base_number && !base) {
            result.diagnostic = "The applicable delta CRL has no authenticated compatible complete CRL";
            continue;
        }
        const bool revoked = revoked_by(*active, base, window.reference);
        const auto conflict = std::ranges::any_of(std::ranges::subrange(std::next(active), group.end()), [&](const auto& other) {
            if (!same_publication(*active, other) || window.reference >= other.next) return false;
            const auto* other_base = other.base_number ? base_for(other) : nullptr;
            return (!other.base_number || other_base) && revoked_by(other, other_base, window.reference) != revoked;
        });
        if (conflict) {
            result.diagnostic = "Authenticated CRLs disagree for the same scope and publication";
            continue;
        }
        if (revoked) {
            result.status = Revocation::revoked;
            use_crl(result, *active);
            if (base) use_crl(result, *base);
            return result;
        }
        covered |= active->reasons;
        use_crl(result, *active);
        if (base) use_crl(result, *base);
    }
    if (covered == all_reasons) {
        result.status = Revocation::good;
        result.diagnostic.clear();
    } else if (result.relevant && result.diagnostic.empty()) {
        result.diagnostic = "The applicable CRLs do not cover all revocation reasons at the reference time";
    }
    return result;
}

} // namespace

PadesRevocationResult check_dss_crls(std::span<const PadesCrlArtifact> crls, X509* certificate, X509* issuer,
    PadesRevocationTrust trust, PadesTimeWindow window) {
    return evaluate(crls, certificate, issuer, trust, window, true);
}

} // namespace cydoclab::detail

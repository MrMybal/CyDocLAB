#include "eidas_detail.hpp"

#include <algorithm>
#include <array>
#include <ctime>

#include <openssl/x509v3.h>

namespace cydoclab::detail::eidas {
namespace {

using Status = EidasQualificationStatus;
using Purpose = EidasCertificateKind;
using Qscd = EidasQscdStatus;
using namespace std::chrono;
constexpr sys_seconds eidas_start = sys_days{2016y/June/30} + hours{22};
constexpr std::string_view ca_qc = "http://uri.etsi.org/TrstSvc/Svctype/CA/QC";
constexpr std::string_view tsa_qtst = "http://uri.etsi.org/TrstSvc/Svctype/TSA/QTST";
constexpr std::string_view granted = "http://uri.etsi.org/TrstSvc/TrustedList/Svcstatus/granted";
constexpr std::string_view withdrawn = "http://uri.etsi.org/TrstSvc/TrustedList/Svcstatus/withdrawn";
constexpr std::string_view expired = "http://uri.etsi.org/TrstSvc/TrustedList/Svcstatus/expired";

bool service_ended(std::string_view status) { return status == withdrawn || status == expired; }

std::string oid(const ASN1_OBJECT* object) {
    std::array<char, 128> buffer{};
    const int size = object ? OBJ_obj2txt(buffer.data(), static_cast<int>(buffer.size()), object, 1) : 0;
    return size > 0 && size < static_cast<int>(buffer.size()) ? std::string(buffer.data(), size) : std::string{};
}

void free_sequence(ASN1_SEQUENCE_ANY* sequence) { sk_ASN1_TYPE_pop_free(sequence, ASN1_TYPE_free); }
using Sequence = std::unique_ptr<ASN1_SEQUENCE_ANY, decltype(&free_sequence)>;

Sequence decode_sequence(const ASN1_STRING* value) {
    if (!value || ASN1_STRING_length(value) <= 0) return {nullptr, free_sequence};
    const auto* start = ASN1_STRING_get0_data(value);
    const auto* cursor = start;
    const auto size = ASN1_STRING_length(value);
    Sequence result(d2i_ASN1_SEQUENCE_ANY(nullptr, &cursor, size), free_sequence);
    if (cursor != start + size) result.reset();
    return result;
}

struct QcStatements {
    bool compliance = false;
    bool qscd = false;
    bool malformed = false;
    bool explicit_type = false;
    std::set<Purpose> types;
};

QcStatements qc_statements(X509* certificate) {
    QcStatements result;
    const int index = X509_get_ext_by_NID(certificate, NID_qcStatements, -1);
    if (index < 0) return result;
    const auto statements = decode_sequence(X509_EXTENSION_get_data(X509_get_ext(certificate, index)));
    if (!statements || X509_get_ext_by_NID(certificate, NID_qcStatements, index) >= 0) {
        result.malformed = true;
        return result;
    }
    std::set<std::string> seen;
    for (int i = 0; i < sk_ASN1_TYPE_num(statements.get()); ++i) {
        const auto* item = sk_ASN1_TYPE_value(statements.get(), i);
        const auto statement = item->type == V_ASN1_SEQUENCE ? decode_sequence(item->value.sequence) : Sequence(nullptr, free_sequence);
        if (!statement || sk_ASN1_TYPE_num(statement.get()) < 1 || sk_ASN1_TYPE_num(statement.get()) > 2) {
            result.malformed = true;
            continue;
        }
        const auto* id = sk_ASN1_TYPE_value(statement.get(), 0);
        const auto type = id->type == V_ASN1_OBJECT ? oid(id->value.object) : std::string{};
        const auto* info = sk_ASN1_TYPE_num(statement.get()) == 2 ? sk_ASN1_TYPE_value(statement.get(), 1) : nullptr;
        if (type.empty() || !seen.insert(type).second) result.malformed = true;
        if (type == "0.4.0.1862.1.1" || type == "0.4.0.1862.1.4") {
            if (info) result.malformed = true;
            else if (type.back() == '1') result.compliance = true;
            else result.qscd = true;
        } else if (type == "0.4.0.1862.1.6") {
            result.explicit_type = true;
            const auto types = info && info->type == V_ASN1_SEQUENCE
                ? decode_sequence(info->value.sequence) : Sequence(nullptr, free_sequence);
            if (!types || sk_ASN1_TYPE_num(types.get()) == 0) {
                result.malformed = true;
                continue;
            }
            for (int j = 0; j < sk_ASN1_TYPE_num(types.get()); ++j) {
                const auto* value = sk_ASN1_TYPE_value(types.get(), j);
                const auto type_oid = value->type == V_ASN1_OBJECT ? oid(value->value.object) : std::string{};
                if (type_oid == "0.4.0.1862.1.6.1") result.types.insert(Purpose::electronic_signature);
                else if (type_oid == "0.4.0.1862.1.6.2") result.types.insert(Purpose::electronic_seal);
                else if (type_oid == "0.4.0.1862.1.6.3") result.types.insert(Purpose::website_authentication);
                else result.malformed = true;
            }
        }
    }
    return result;
}

enum class Match { no, yes, unknown };

Match matches(const Criteria& criteria, X509* certificate) {
    using Kind = Criteria::Kind;
    if (criteria.kind == Kind::unsupported) return Match::unknown;
    if (criteria.kind == Kind::key_usage) {
        int critical = -1;
        const std::unique_ptr<ASN1_BIT_STRING, decltype(&ASN1_BIT_STRING_free)> usage(
            static_cast<ASN1_BIT_STRING*>(X509_get_ext_d2i(certificate, NID_key_usage, &critical, nullptr)), ASN1_BIT_STRING_free);
        if (!usage) return critical == -1 ? Match::no : Match::unknown;
        for (const auto& [bit, enabled] : criteria.bits) {
            if ((ASN1_BIT_STRING_get_bit(usage.get(), bit) == 1) != enabled) return Match::no;
        }
        return Match::yes;
    }
    if (criteria.kind == Kind::policies || criteria.kind == Kind::extended_key_usage || criteria.kind == Kind::subject_attributes) {
        int critical = -1;
        std::set<std::string> identifiers;
        if (criteria.kind == Kind::policies) {
            const std::unique_ptr<CERTIFICATEPOLICIES, decltype(&CERTIFICATEPOLICIES_free)> policies(
                static_cast<CERTIFICATEPOLICIES*>(X509_get_ext_d2i(certificate, NID_certificate_policies, &critical, nullptr)),
                CERTIFICATEPOLICIES_free);
            if (!policies) return critical == -1 ? Match::no : Match::unknown;
            for (int i = 0; i < sk_POLICYINFO_num(policies.get()); ++i) {
                identifiers.insert(oid(sk_POLICYINFO_value(policies.get(), i)->policyid));
            }
        } else if (criteria.kind == Kind::extended_key_usage) {
            const std::unique_ptr<EXTENDED_KEY_USAGE, decltype(&EXTENDED_KEY_USAGE_free)> usage(
                static_cast<EXTENDED_KEY_USAGE*>(X509_get_ext_d2i(certificate, NID_ext_key_usage, &critical, nullptr)),
                EXTENDED_KEY_USAGE_free);
            if (!usage) return critical == -1 ? Match::no : Match::unknown;
            for (int i = 0; i < sk_ASN1_OBJECT_num(usage.get()); ++i) identifiers.insert(oid(sk_ASN1_OBJECT_value(usage.get(), i)));
        } else {
            auto* subject = X509_get_subject_name(certificate);
            for (int i = 0; i < X509_NAME_entry_count(subject); ++i) {
                identifiers.insert(oid(X509_NAME_ENTRY_get_object(X509_NAME_get_entry(subject, i))));
            }
        }
        for (const auto& required : criteria.identifiers) {
            if (!identifiers.contains(required)) return Match::no;
        }
        return Match::yes;
    }
    bool unknown = false;
    for (const auto& condition : criteria.children) {
        const auto result = matches(condition, certificate);
        if (criteria.kind == Kind::all && result == Match::no) return Match::no;
        if (criteria.kind == Kind::any && result == Match::yes) return Match::yes;
        if (criteria.kind == Kind::none && result == Match::yes) return Match::no;
        unknown |= result == Match::unknown;
    }
    if (unknown) return Match::unknown;
    return criteria.kind == Kind::any ? Match::no : Match::yes;
}

std::string country(X509_NAME* name) {
    const auto index = X509_NAME_get_index_by_NID(name, NID_countryName, -1);
    if (index == -1 || X509_NAME_get_index_by_NID(name, NID_countryName, index) != -1) return {};
    const auto* value = X509_NAME_ENTRY_get_data(X509_NAME_get_entry(name, index));
    if (ASN1_STRING_length(value) != 2) return {};
    std::string result(reinterpret_cast<const char*>(ASN1_STRING_get0_data(value)), 2);
    for (auto& c : result) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - ('a' - 'A'));
        if (c < 'A' || c > 'Z') return {};
    }
    if (result == "GR") return "EL";
    if (result == "GB") return "UK";
    return result;
}

bool matches_provider(X509* certificate, const Service& service) {
    auto* name = X509_get_subject_name(certificate);
    const auto index = X509_NAME_get_index_by_NID(name, NID_organizationName, -1);
    if (index == -1 || X509_NAME_get_index_by_NID(name, NID_organizationName, index) != -1) return false;
    unsigned char* unicode = nullptr;
    const auto size = ASN1_STRING_to_UTF8(&unicode, X509_NAME_ENTRY_get_data(X509_NAME_get_entry(name, index)));
    const std::string organization = size > 0
        ? std::string(reinterpret_cast<const char*>(unicode), static_cast<std::size_t>(size)) : std::string{};
    OPENSSL_free(unicode);
    return !organization.empty() && std::ranges::find(service.provider_names, organization) != service.provider_names.end();
}

std::span<const ServiceSnapshot> at(const Service& service, Time instant) {
    const auto found = std::ranges::find_if(service.history, [instant](const auto& item) { return item.since <= instant; });
    if (found == service.history.end()) return {};
    const auto end = std::find_if(found + 1, service.history.end(), [found](const auto& item) { return item.since != found->since; });
    return {found, end};
}

bool issuer_candidate(X509* cert, X509* anchor) {
    return X509_NAME_cmp(X509_get_issuer_name(cert), X509_get_subject_name(anchor)) == 0;
}

void free_view(STACK_OF(X509)* certs) { sk_X509_free(certs); }

class Paths {
public:
    Paths(X509* certificate, std::span<const Certificate> chain, std::size_t limit)
        : leaf_(certificate), remaining_(limit) {
        if (!chain_) throw Error(ErrorCode::limit, "Unable to allocate an eIDAS certificate path");
        for (const auto& cert : chain) {
            if (sk_X509_push(chain_.get(), cert.get()) <= 0) throw Error(ErrorCode::limit, "Unable to build an eIDAS certificate path");
        }
    }

    X509* match(const ServiceSnapshot& snapshot, Time time, bool timestamp) {
        for (const auto& candidate : snapshot.identities) {
            auto* anchor = candidate.get();
            if (X509_cmp(leaf_, anchor) == 0) {
                if (timestamp && fingerprint(leaf_) == fingerprint(anchor)) return anchor;
                continue;
            }
            if (X509_check_ca(anchor) <= 0) continue;
            if (!issuer_candidate(leaf_, anchor)) {
                bool possible = false;
                for (int i = 0; i < sk_X509_num(chain_.get()); ++i) possible |= issuer_candidate(sk_X509_value(chain_.get(), i), anchor);
                if (!possible) continue;
            }
            if (remaining_ == 0) {
                exhausted_ = true;
                break;
            }
            --remaining_;
            if (verify(anchor, time, snapshot.root_ca, timestamp)) return anchor;
        }
        return nullptr;
    }

    bool exhausted() const { return exhausted_; }

private:
    bool verify(X509* anchor, Time time, bool root_ca, bool timestamp) const {
        const auto seconds = time.time_since_epoch().count();
        if (!std::in_range<std::time_t>(seconds)) return false;
        std::unique_ptr<X509_STORE, decltype(&X509_STORE_free)> store(X509_STORE_new(), X509_STORE_free);
        std::unique_ptr<X509_STORE_CTX, decltype(&X509_STORE_CTX_free)> context(X509_STORE_CTX_new(), X509_STORE_CTX_free);
        if (!store || !context || X509_STORE_add_cert(store.get(), anchor) != 1 ||
            X509_STORE_CTX_init(context.get(), store.get(), leaf_, chain_.get()) != 1) return false;
        auto* parameters = X509_STORE_CTX_get0_param(context.get());
        if (X509_VERIFY_PARAM_set_flags(parameters, X509_V_FLAG_PARTIAL_CHAIN) != 1) return false;
        if (timestamp && X509_STORE_CTX_set_purpose(context.get(), X509_PURPOSE_TIMESTAMP_SIGN) != 1) return false;
        X509_VERIFY_PARAM_set_depth(parameters, 16);
        X509_VERIFY_PARAM_set_auth_level(parameters, 2);
        X509_VERIFY_PARAM_set_time(parameters, static_cast<std::time_t>(seconds));
        if (X509_verify_cert(context.get()) != 1) return false;
        const auto* verified = X509_STORE_CTX_get0_chain(context.get());
        const int count = sk_X509_num(verified);
        if (count <= 1 || (count != 2 && !root_ca && !timestamp)) return false;
        auto* verified_anchor = sk_X509_value(verified, count - 1);
        return verified_anchor == anchor || fingerprint(verified_anchor) == fingerprint(anchor);
    }

    X509* leaf_;
    std::unique_ptr<STACK_OF(X509), decltype(&free_view)> chain_{sk_X509_new_null(), free_view};
    std::size_t remaining_;
    bool exhausted_ = false;
};

struct Assessment {
    Status status = Status::indeterminate;
    Purpose kind = Purpose::unknown;
    Qscd qscd = Qscd::unknown;
    std::vector<std::string> qualifiers;
    std::string diagnostic;
    bool in_scope = true;
};

std::string_view scope_for(Purpose kind) {
    switch (kind) {
    case Purpose::electronic_signature: return "ForeSignatures";
    case Purpose::electronic_seal: return "ForeSeals";
    case Purpose::website_authentication: return "ForWebSiteAuthentication";
    default: return {};
    }
}

Assessment ca_assessment(const ServiceSnapshot& snapshot, X509* leaf, const QcStatements& qc, Purpose purpose) {
    Assessment result;
    if (snapshot.unsupported_extension || qc.malformed) {
        result.diagnostic = "The service has unsupported extensions or the certificate has malformed QC statements";
        return result;
    }
    std::set<std::string, std::less<>> flags;
    for (const auto& rule : snapshot.rules) {
        const auto applies = matches(rule.criteria, leaf);
        if (applies == Match::no) continue;
        if (applies == Match::unknown) {
            result.diagnostic = "A trusted-list qualification rule has criteria that could not be evaluated";
            return result;
        }
        for (const auto& qualifier : rule.qualifiers) {
            if (!qualifier.starts_with(service_extension)) {
                result.diagnostic = "The trusted list applies an unrecognized qualification qualifier";
                return result;
            }
            const auto value = std::string_view(qualifier).substr(service_extension.size());
            constexpr std::array<std::string_view, 13> supported{
                "QCStatement", "NotQualified", "QCForESig", "QCForESeal", "QCForWSA",
                "QCWithQSCD", "QCNoQSCD", "QCQSCDStatusAsInCert", "QCWithSSCD", "QCNoSSCD",
                "QCSSCDStatusAsInCert", "QCQSCDManagedOnBehalf", "QCQSCDNotManagedOnBehalf"
            };
            if (std::ranges::find(supported, value) == supported.end()) {
                result.diagnostic = "The trusted list applies an unrecognized qualification qualifier";
                return result;
            }
            if (flags.emplace(value).second) result.qualifiers.push_back(qualifier);
        }
    }
    if (flags.contains("NotQualified")) {
        if (flags.contains("QCStatement")) result.diagnostic = "Conflicting trusted-list qualification qualifiers";
        else result.status = Status::not_qualified;
        return result;
    }
    std::set<Purpose> types;
    if (flags.contains("QCForESig")) types.insert(Purpose::electronic_signature);
    if (flags.contains("QCForESeal")) types.insert(Purpose::electronic_seal);
    if (flags.contains("QCForWSA")) types.insert(Purpose::website_authentication);
    if (types.empty()) types = qc.types;
    if (types.empty() && qc.compliance && !qc.explicit_type) types.insert(Purpose::electronic_signature);
    if (types.size() == 1) result.kind = *types.begin();
    const auto requested_scope = scope_for(purpose == Purpose::unknown ? result.kind : purpose);
    if ((purpose != Purpose::unknown && result.kind != Purpose::unknown && purpose != result.kind) ||
        (!requested_scope.empty() && !snapshot.scopes.empty() && !snapshot.scopes.contains(requested_scope))) {
        result.in_scope = false;
        result.diagnostic = "The certificate purpose is outside the requested or declared qualified service scope";
        return result;
    }
    if (snapshot.scopes.empty()) {
        result.diagnostic = "The trusted list does not give a usable qualified scope for this issuer";
        return result;
    }
    if (!qc.compliance && !flags.contains("QCStatement")) {
        result.status = Status::not_qualified;
        result.diagnostic = "Neither the certificate nor its applicable trusted-list rules assert QC compliance";
        return result;
    }
    if (types.size() != 1) {
        result.diagnostic = "No unambiguous qualified certificate purpose could be established";
        return result;
    }
    const bool with_device = flags.contains("QCWithQSCD") || flags.contains("QCWithSSCD") || flags.contains("QCQSCDManagedOnBehalf");
    const bool without_device = flags.contains("QCNoQSCD") || flags.contains("QCNoSSCD");
    if (with_device != without_device) result.qscd = with_device ? Qscd::indicated : Qscd::excluded;
    if (!with_device && !without_device && qc.qscd) result.qscd = Qscd::indicated;
    result.status = Status::qualified;
    return result;
}

EidasServiceEvidence evidence(const EidasListEvidence& list, const Service& service,
                              const ServiceSnapshot& snapshot, X509* identity, Time instant, std::vector<std::string> qualifiers) {
    return {list.territory, list.location, list.sequence, list.sha256, service.provider, snapshot.name,
            snapshot.type, snapshot.status, snapshot.since, instant, fingerprint(identity), std::move(qualifiers)};
}

} // namespace

EidasQualification qualify(const TrustData& data, std::span<const std::uint8_t> der,
                           std::span<const std::vector<std::uint8_t>> intermediates, Time reference, Purpose purpose) {
    EidasQualification result;
    result.status = Status::indeterminate;
    result.kind = purpose;
    result.reference_time = reference;
    result.time_source = EidasReferenceTimeSource::caller_supplied;
    if (reference > data.as_of) {
        result.diagnostics.emplace_back("The requested time is later than the trusted-list snapshot evaluation time");
        return result;
    }
    if (reference < eidas_start) {
        result.status = Status::not_qualified;
        result.diagnostics.emplace_back("The requested date precedes the EU eIDAS trusted-list qualification regime");
        return result;
    }
    if (intermediates.size() > data.max_path_candidates) {
        result.diagnostics.emplace_back("The eIDAS certificate path input limit was exceeded");
        return result;
    }
    const auto leaf = certificate_der(der);
    const auto from = x509_time(X509_get0_notBefore(leaf.get()));
    const auto until = x509_time(X509_get0_notAfter(leaf.get()));
    if (!from || !until || reference < *from || reference > *until) {
        result.diagnostics.emplace_back("The certificate validity interval does not cover the requested time");
        return result;
    }
    const bool valid_timestamp_usage = X509_check_purpose(leaf.get(), X509_PURPOSE_TIMESTAMP_SIGN, 0) == 1;
    if (purpose == Purpose::unknown && valid_timestamp_usage) result.kind = purpose = Purpose::timestamp;
    const bool timestamp = purpose == Purpose::timestamp;
    if (timestamp && !valid_timestamp_usage) {
        result.diagnostics.emplace_back("The certificate has no valid RFC 3161 timestamping key purpose");
        return result;
    }
    if (!timestamp) result.certificate_issuance_reference = from;
    auto* jurisdiction = timestamp ? X509_get_subject_name(leaf.get()) : X509_get_issuer_name(leaf.get());
    const auto cc = country(jurisdiction);
    const bool infer_from_closed_lists = cc.empty() && X509_NAME_get_index_by_NID(jurisdiction, NID_countryName, -1) == -1 &&
        std::ranges::any_of(data.lists, [](const auto& list) { return list.historical_through.has_value(); });
    const auto national_list = std::ranges::find(data.lists, cc, &EidasListEvidence::territory);
    if (!infer_from_closed_lists && national_list == data.lists.end()) {
        result.diagnostics.emplace_back("No authenticated national list is loaded for the relevant certificate country");
        return result;
    }
    if (national_list != data.lists.end() && national_list->historical_through && reference > *national_list->historical_through) {
        result.status = Status::not_qualified;
        result.diagnostics.emplace_back("The requested time is after the authenticated national list's historical coverage");
        return result;
    }
    std::vector<Certificate> chain;
    for (const auto& item : intermediates) chain.push_back(certificate_der(item));
    Paths paths(leaf.get(), chain, data.max_path_candidates);
    const auto qc = timestamp ? QcStatements{} : qc_statements(leaf.get());
    std::optional<Assessment> common;
    std::string matched_provider;
    std::string_view matched_territory;
    bool conflicting = false;
    for (const auto& service : data.services) {
        const auto& list = data.lists[service.list];
        if (list.territory != cc && (!infer_from_closed_lists || !list.historical_through || reference > *list.historical_through)) continue;
        const auto applicable = at(service, reference);
        const ServiceSnapshot* snapshot = nullptr;
        X509* identity = nullptr;
        for (const auto& state : applicable) {
            if (state.type != (timestamp ? tsa_qtst : ca_qc)) continue;
            identity = paths.match(state, reference, timestamp);
            if (!identity) continue;
            snapshot = &state;
            break;
        }
        if (!identity) continue;
        Assessment assessment;
        if (applicable.size() > 1 || service.unordered_history) {
            assessment.diagnostic = "The matched service has ambiguous trusted-list history at the requested time";
        } else if (service_ended(snapshot->status)) {
            if (!timestamp) assessment = ca_assessment(*snapshot, leaf.get(), qc, purpose);
            assessment.status = Status::not_qualified;
            assessment.diagnostic.clear();
        } else if (snapshot->status != granted) {
            assessment.diagnostic = "The service history does not establish an eIDAS granted status at the requested time";
        } else if (timestamp) {
            assessment.kind = Purpose::timestamp;
            if (!snapshot->unsupported_extension && matches_provider(leaf.get(), service)) assessment.status = Status::qualified;
            else assessment.diagnostic = "The timestamp service has unsupported extensions or its provider name does not match";
        } else {
            assessment = ca_assessment(*snapshot, leaf.get(), qc, purpose);
            if (assessment.status == Status::qualified) {
                const auto issuance_records = at(service, *from);
                const auto* issuance = issuance_records.size() == 1 ? &issuance_records.front() : nullptr;
                auto* issuance_identity = issuance && issuance->type == ca_qc ? paths.match(*issuance, *from, false) : nullptr;
                if (issuance_identity && issuance != snapshot) {
                    auto historical = ca_assessment(*issuance, leaf.get(), qc, purpose);
                    if (service_ended(issuance->status) || (issuance->status == granted && historical.status == Status::not_qualified)) {
                        assessment.status = Status::not_qualified;
                        assessment.diagnostic = "The service or certificate was excluded from qualification at the issuance reference time";
                    } else if (issuance->status != granted || historical.status != Status::qualified || historical.kind != assessment.kind) {
                        assessment.status = Status::indeterminate;
                        assessment.diagnostic = "The service history cannot establish the same certificate qualification at issuance";
                    }
                    result.services.push_back(evidence(list, service, *issuance, issuance_identity, *from, std::move(historical.qualifiers)));
                } else if (!issuance_identity) {
                    assessment.status = Status::indeterminate;
                    assessment.diagnostic = "The service history or its certificate path does not cover the issuance reference time";
                }
            }
        }
        result.services.push_back(evidence(list, service, *snapshot, identity, reference, std::move(assessment.qualifiers)));
        if (!assessment.diagnostic.empty()) result.diagnostics.push_back(assessment.diagnostic);
        if (!assessment.in_scope) continue;
        if (common && (matched_territory != list.territory || common->status != assessment.status ||
                       (common->status == Status::qualified && (common->kind != assessment.kind || matched_provider != service.provider)))) {
            conflicting = true;
        }
        if (!common) {
            matched_provider = service.provider;
            matched_territory = list.territory;
            common = std::move(assessment);
        } else if (common->qscd != assessment.qscd) {
            common->qscd = Qscd::unknown;
        }
    }
    if (paths.exhausted()) result.diagnostics.emplace_back("The configured eIDAS certificate path verification limit was reached");
    else if (conflicting) result.diagnostics.emplace_back("Matched trusted-list services give inconsistent eIDAS results");
    else if (!common) result.diagnostics.emplace_back("No service identity with applicable history could be authenticated in the national list");
    else {
        result.status = common->status;
        if (common->kind != Purpose::unknown) result.kind = common->kind;
        if (result.status == Status::qualified) result.qscd = common->qscd;
    }
    return result;
}

} // namespace cydoclab::detail::eidas

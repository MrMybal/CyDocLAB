#include "eidas_detail.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>

#include <openssl/x509v3.h>

namespace cydoclab::detail::eidas {
namespace {

constexpr std::string_view xades_ns{"http://uri.etsi.org/01903/v1.3.2#"};

std::string field(const xmlNode* parent, std::string_view name) {
    return text(child(parent, tsl_ns, name, true));
}

std::uint64_t number(std::string_view value) {
    std::uint64_t result = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (error != std::errc{} || end != value.data() + value.size() || result == 0) {
        throw Error(ErrorCode::malformed, "Invalid trusted-list sequence number or version");
    }
    return result;
}

Time list_time(std::string_view value) {
    const auto result = parse_time(value);
    if (!result) throw Error(ErrorCode::malformed, "Invalid trusted-list date and time");
    return *result;
}

std::vector<Certificate> identities(const xmlNode* node) {
    std::vector<Certificate> result;
    for (auto* id = node ? node->children : nullptr; id; id = id->next) {
        if (!element(id, tsl_ns, "DigitalId")) continue;
        if (const auto* cert = child(id, tsl_ns, "X509Certificate")) {
            result.push_back(certificate_der(decode_base64(text(cert))));
        }
    }
    return result;
}

} // namespace

bool country_code(std::string_view value) {
    return value.size() == 2 && std::ranges::all_of(value, [](char c) { return c >= 'A' && c <= 'Z'; });
}

std::string checked_pin(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c + ('a' - 'A'));
    }
    if (value.size() != 64 || value.find_first_not_of("0123456789abcdef") != std::string::npos) {
        throw Error(ErrorCode::invalid_argument, "An eIDAS LOTL pin must be a 64-character SHA-256 hex fingerprint");
    }
    return value;
}

std::size_t canonical_limit(std::size_t max_xml_bytes) {
    return max_xml_bytes + std::min(max_xml_bytes, std::numeric_limits<std::size_t>::max() - max_xml_bytes);
}

EidasListEvidence authenticate_list(std::string digest, const SignedListXml& xml, std::string_view type,
                                    std::string_view territory, std::string location, std::span<const std::string> pins,
                                    Time as_of, std::optional<std::uint64_t> minimum_sequence, bool archive) {
    const auto* scheme = child(xml.root(), tsl_ns, "SchemeInformation", true);
    const auto version = number(field(scheme, "TSLVersionIdentifier"));
    if (version != 5 && version != 6) throw Error(ErrorCode::unsupported, "Unsupported eIDAS trusted-list version");
    if (field(scheme, "TSLType") != type || field(scheme, "SchemeTerritory") != territory) {
        throw Error(ErrorCode::integrity, "Trusted-list type or territory disagrees with its authenticated source");
    }
    const auto sequence = number(field(scheme, "TSLSequenceNumber"));
    const auto issued = list_time(field(scheme, "ListIssueDateTime"));
    const auto* next_update = child(scheme, tsl_ns, "NextUpdate", true);
    const auto* next_field = child(next_update, tsl_ns, "dateTime");
    const bool closed = next_field == nullptr;
    if (closed && (type != national_type || !text(next_update).empty())) {
        throw Error(ErrorCode::malformed, "Only a national trusted list may have an empty NextUpdate element");
    }
    const auto next = closed ? Time::max() : list_time(text(next_field));
    if (as_of < issued || next <= issued || (!archive && as_of >= next)) {
        throw Error(ErrorCode::integrity, "Trusted list is outside its signed issue and update interval");
    }
    if (minimum_sequence && sequence < *minimum_sequence) {
        throw Error(ErrorCode::integrity, "Trusted-list sequence is below the configured minimum");
    }
    auto signature = xml.verify(pins, issued, archive ? issued : as_of, closed);
    return {std::string(territory), std::move(location), static_cast<unsigned int>(version), sequence,
            issued, next, std::move(digest), std::move(signature.signer_sha256),
            closed ? std::optional{issued} : std::nullopt, signature.archive_signing_time,
            std::move(signature.archive_payload_sha256)};
}

std::vector<EidasListPointer> read_pointers(const SignedListXml& xml, bool european) {
    std::vector<EidasListPointer> result;
    const auto* scheme = child(xml.root(), tsl_ns, "SchemeInformation", true);
    const auto* pointers = child(scheme, tsl_ns, "PointersToOtherTSL", true);
    for (auto* pointer = pointers->children; pointer; pointer = pointer->next) {
        if (!element(pointer, tsl_ns, "OtherTSLPointer")) continue;
        const auto* information = child(pointer, tsl_ns, "AdditionalInformation");
        std::string type, territory, mime;
        for (auto* item = information ? information->children : nullptr; item; item = item->next) {
            if (!element(item, tsl_ns, "OtherInformation")) continue;
            const auto read = [&](std::string& output, std::string_view ns, std::string_view key) {
                if (const auto* node = child(item, ns, key)) {
                    if (!output.empty()) throw Error(ErrorCode::malformed, "Duplicate LOTL pointer metadata");
                    output = text(node);
                }
            };
            read(type, tsl_ns, "TSLType");
            read(territory, tsl_ns, "SchemeTerritory");
            read(mime, additional_ns, "MimeType");
        }
        if (type != (european ? lotl_type : national_type) || mime != "application/vnd.etsi.tsl+xml") continue;
        if (!country_code(territory) || (territory == "EU") != european) {
            throw Error(ErrorCode::malformed, "Invalid LOTL pointer territory");
        }
        EidasListPointer evidence{std::move(territory), field(pointer, "TSLLocation"), {}};
        const auto* signing_ids = child(pointer, tsl_ns, "ServiceDigitalIdentities", true);
        for (auto* identity = signing_ids->children; identity; identity = identity->next) {
            if (!element(identity, tsl_ns, "ServiceDigitalIdentity")) continue;
            for (const auto& cert : identities(identity)) evidence.signer_sha256.push_back(fingerprint(cert.get()));
        }
        std::ranges::sort(evidence.signer_sha256);
        const auto duplicates = std::ranges::unique(evidence.signer_sha256);
        evidence.signer_sha256.erase(duplicates.begin(), duplicates.end());
        if (evidence.signer_sha256.empty() || evidence.location.empty()) {
            throw Error(ErrorCode::malformed, "LOTL XML pointer has no signing certificate or location");
        }
        if (std::ranges::find(result, evidence.location, &EidasListPointer::location) != result.end()) {
            throw Error(ErrorCode::malformed, "Ambiguous LOTL XML pointer location");
        }
        result.push_back(std::move(evidence));
    }
    return result;
}

namespace {

std::vector<std::string> names(const xmlNode* parent, std::string_view key) {
    std::vector<std::string> result;
    const auto* container = child(parent, tsl_ns, key);
    for (auto* node = container ? container->children : nullptr; node; node = node->next) {
        if (element(node, tsl_ns, "Name")) {
            auto name = text(node);
            if (!name.empty()) result.push_back(std::move(name));
        }
    }
    return result;
}

Criteria read_criteria(const xmlNode* node, unsigned depth = 0) {
    using Kind = Criteria::Kind;
    if (!node || depth >= 16) return {};
    Criteria result;
    if (element(node, qualifications_ns, "CriteriaList")) {
        const auto mode = attribute(node, "assert");
        if (mode == "all") result.kind = Kind::all;
        else if (mode == "atLeastOne") result.kind = Kind::any;
        else if (mode == "none") result.kind = Kind::none;
        else return {};
        for (auto* condition = node->children; condition; condition = condition->next) {
            if (condition->type != XML_ELEMENT_NODE || element(condition, qualifications_ns, "Description")) continue;
            result.children.push_back(read_criteria(condition, depth + 1));
        }
        if (result.children.empty()) return {};
    } else if (element(node, qualifications_ns, "KeyUsage")) {
        constexpr std::array<std::string_view, 9> bits{
            "digitalSignature", "nonRepudiation", "keyEncipherment", "dataEncipherment", "keyAgreement",
            "keyCertSign", "cRLSign", "encipherOnly", "decipherOnly"
        };
        result.kind = Kind::key_usage;
        for (auto* bit = node->children; bit; bit = bit->next) {
            if (bit->type != XML_ELEMENT_NODE) continue;
            if (!element(bit, qualifications_ns, "KeyUsageBit")) return {};
            auto name = attribute(bit, "name");
            if (name == "contentCommitment") name = "nonRepudiation";
            const auto found = std::ranges::find(bits, name);
            const auto value = text(bit);
            if (found == bits.end() || (value != "true" && value != "false" && value != "1" && value != "0")) return {};
            result.bits.emplace_back(static_cast<int>(found - bits.begin()), value == "true" || value == "1");
        }
        if (result.bits.empty()) return {};
    } else if (element(node, qualifications_ns, "otherCriteriaList")) {
        const xmlNode* criterion = nullptr;
        for (auto* item = node->children; item; item = item->next) {
            if (item->type != XML_ELEMENT_NODE) continue;
            if (criterion || (!element(item, additional_ns, "ExtendedKeyUsage") &&
                              !element(item, additional_ns, "CertSubjectDNAttribute"))) return {};
            criterion = item;
        }
        return read_criteria(criterion, depth + 1);
    } else {
        std::string_view ns, tag;
        if (element(node, qualifications_ns, "PolicySet")) {
            result.kind = Kind::policies;
            ns = qualifications_ns;
            tag = "PolicyIdentifier";
        } else if (element(node, additional_ns, "ExtendedKeyUsage")) {
            result.kind = Kind::extended_key_usage;
            ns = additional_ns;
            tag = "KeyPurposeId";
        } else if (element(node, additional_ns, "CertSubjectDNAttribute")) {
            result.kind = Kind::subject_attributes;
            ns = additional_ns;
            tag = "AttributeOID";
        } else {
            return {};
        }
        for (auto* item = node->children; item; item = item->next) {
            if (item->type != XML_ELEMENT_NODE) continue;
            if (!element(item, ns, tag)) return {};
            const auto* identifier = child(item, xades_ns, "Identifier");
            if (!identifier) return {};
            auto value = text(identifier);
            if (value.starts_with("urn:oid:")) value.erase(0, 8);
            if (value.empty() || value.find_first_not_of("0123456789.") != std::string::npos) return {};
            result.identifiers.push_back(std::move(value));
        }
        if (result.identifiers.empty()) return {};
    }
    return result;
}

void read_rules(ServiceSnapshot& snapshot, const xmlNode* qualifications) {
    for (auto* item = qualifications->children; item; item = item->next) {
        if (item->type != XML_ELEMENT_NODE) continue;
        if (!element(item, qualifications_ns, "QualificationElement")) {
            snapshot.unsupported_extension = true;
            continue;
        }
        QualificationRule rule;
        rule.criteria = read_criteria(child(item, qualifications_ns, "CriteriaList"));
        const auto* qualifiers = child(item, qualifications_ns, "Qualifiers");
        for (auto* qualifier = qualifiers ? qualifiers->children : nullptr; qualifier; qualifier = qualifier->next) {
            if (qualifier->type != XML_ELEMENT_NODE) continue;
            if (!element(qualifier, qualifications_ns, "Qualifier") || attribute(qualifier, "uri").empty()) {
                snapshot.unsupported_extension = true;
                continue;
            }
            rule.qualifiers.push_back(attribute(qualifier, "uri"));
        }
        if (rule.qualifiers.empty()) snapshot.unsupported_extension = true;
        else snapshot.rules.push_back(std::move(rule));
    }
}

void read_extensions(ServiceSnapshot& snapshot, const xmlNode* extensions) {
    for (auto* extension = extensions ? extensions->children : nullptr; extension; extension = extension->next) {
        if (!element(extension, tsl_ns, "Extension")) continue;
        const auto critical_value = attribute(extension, "Critical");
        const bool critical = critical_value != "false" && critical_value != "0";
        for (auto* item = extension->children; item; item = item->next) {
            if (item->type != XML_ELEMENT_NODE) continue;
            if (element(item, tsl_ns, "AdditionalServiceInformation")) {
                const auto uri = field(item, "URI");
                if (uri == std::string(service_extension) + "ForeSignatures" ||
                    uri == std::string(service_extension) + "ForeSeals" ||
                    uri == std::string(service_extension) + "ForWebSiteAuthentication") {
                    snapshot.scopes.insert(uri.substr(service_extension.size()));
                } else if (uri == std::string(service_extension) + "RootCA-QC") {
                    snapshot.root_ca = true;
                } else if (critical) {
                    snapshot.unsupported_extension = true;
                }
            } else if (element(item, qualifications_ns, "Qualifications")) {
                read_rules(snapshot, item);
            } else if (critical) {
                snapshot.unsupported_extension = true;
            }
        }
    }
}

ServiceSnapshot read_snapshot(const xmlNode* node) {
    ServiceSnapshot result;
    result.type = field(node, "ServiceTypeIdentifier");
    result.status = field(node, "ServiceStatus");
    result.since = list_time(field(node, "StatusStartingTime"));
    auto local_names = names(node, "ServiceName");
    if (!local_names.empty()) result.name = std::move(local_names.front());
    result.identities = identities(child(node, tsl_ns, "ServiceDigitalIdentity", true));
    read_extensions(result, child(node, tsl_ns, "ServiceInformationExtensions"));
    return result;
}

void resolve_historical_identity(ServiceSnapshot& snapshot, const xmlNode* historical,
                                 std::span<const Certificate> listed_certificates) {
    if (!snapshot.identities.empty() || listed_certificates.empty()) return;
    const auto* identity = child(historical, tsl_ns, "ServiceDigitalIdentity", true);
    std::vector<Certificate> matched;
    for (auto* id = identity->children; id; id = id->next) {
        if (!element(id, tsl_ns, "DigitalId")) continue;
        const auto* key_id = child(id, tsl_ns, "X509SKI");
        if (!key_id) continue;
        std::vector<std::uint8_t> ski;
        try {
            ski = decode_base64(text(key_id));
        } catch (const Error&) {
            return; // This history does not provide a usable identity.
        }
        for (const auto& certificate : listed_certificates) {
            const auto* listed = X509_get0_subject_key_id(certificate.get());
            if (!listed || ASN1_STRING_length(listed) <= 0) continue;
            const auto listed_ski = std::span(ASN1_STRING_get0_data(listed), static_cast<std::size_t>(ASN1_STRING_length(listed)));
            if (!std::ranges::equal(ski, listed_ski)) continue;
            if (!matched.empty() && EVP_PKEY_eq(X509_get0_pubkey(matched.front().get()), X509_get0_pubkey(certificate.get())) != 1) {
                return;
            }
            if (std::ranges::find(matched, certificate) == matched.end()) matched.push_back(certificate);
        }
    }
    snapshot.identities = std::move(matched);
}

void read_services(TrustData& data, const SignedListXml& xml, std::size_t list) {
    const auto* providers = child(xml.root(), tsl_ns, "TrustServiceProviderList");
    for (auto* provider = providers ? providers->children : nullptr; provider; provider = provider->next) {
        if (!element(provider, tsl_ns, "TrustServiceProvider")) continue;
        const auto* info = child(provider, tsl_ns, "TSPInformation", true);
        auto provider_names = names(info, "TSPName");
        const auto provider_name = provider_names.empty() ? std::string{} : provider_names.front();
        auto trade_names = names(info, "TSPTradeName");
        provider_names.insert(provider_names.end(), trade_names.begin(), trade_names.end());
        const auto* services = child(provider, tsl_ns, "TSPServices", true);
        for (auto* node = services->children; node; node = node->next) {
            if (!element(node, tsl_ns, "TSPService")) continue;
            Service service{list, provider_name, provider_names, {}};
            service.history.push_back(read_snapshot(child(node, tsl_ns, "ServiceInformation", true)));
            const auto* history = child(node, tsl_ns, "ServiceHistory");
            for (auto* past = history ? history->children : nullptr; past; past = past->next) {
                if (!element(past, tsl_ns, "ServiceHistoryInstance")) continue;
                auto snapshot = read_snapshot(past);
                resolve_historical_identity(snapshot, past, service.history.front().identities);
                service.unordered_history |= snapshot.since > service.history.back().since;
                service.history.push_back(std::move(snapshot));
            }
            if (service.unordered_history) std::ranges::stable_sort(service.history, std::greater{}, &ServiceSnapshot::since);
            data.services.push_back(std::move(service));
        }
    }
}

} // namespace

void add_national_list(TrustData& data, const EidasListPointer& pointer, std::span<const std::uint8_t> bytes,
                       std::size_t max_nodes, std::size_t max_bytes, std::optional<std::uint64_t> minimum_sequence) {
    if (bytes.size() > max_bytes) throw Error(ErrorCode::limit, "Trusted-list XML byte limit exceeded");
    const SignedListXml xml(bytes, max_nodes, canonical_limit(max_bytes));
    const auto index = data.lists.size();
    data.lists.push_back(authenticate_list(sha256(bytes), xml, national_type, pointer.territory, pointer.location,
                                           pointer.signer_sha256, data.as_of, minimum_sequence));
    read_services(data, xml, index);
}

} // namespace cydoclab::detail::eidas

namespace cydoclab {

EidasTrustStore EidasTrustStore::load(const EidasTrustOptions& options) {
    using namespace detail::eidas;
    if (options.lotl_xml.empty() || options.lotl_signer_sha256.empty() ||
        options.max_xml_bytes == 0 || options.max_xml_nodes == 0 || options.max_path_candidates == 0) {
        throw Error(ErrorCode::invalid_argument, "eIDAS requires a local LOTL, explicit signer pins and positive verification limits");
    }
    if (options.national_lists.size() > options.max_national_lists || options.lotl_signer_sha256.size() > 64) {
        throw Error(ErrorCode::limit, "Too many eIDAS national lists or LOTL signer pins");
    }
    auto impl = std::make_shared<Impl>();
    auto& data = impl->data;
    data.as_of = options.lists_as_of.value_or(std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
    data.max_path_candidates = options.max_path_candidates;
    std::vector<std::string> pins;
    for (const auto& value : options.lotl_signer_sha256) pins.push_back(checked_pin(value));
    {
        const auto lotl = Document::open(options.lotl_xml, {options.max_xml_bytes});
        const SignedListXml xml(lotl.bytes(), options.max_xml_nodes, canonical_limit(options.max_xml_bytes));
        data.lotl = authenticate_list(lotl.digest(), xml, lotl_type, "EU", "https://ec.europa.eu/tools/lotl/eu-lotl.xml",
                                      pins, data.as_of, options.minimum_lotl_sequence);
        data.pointers = read_pointers(xml);
    }
    for (const auto& input : options.national_lists) {
        const auto pointer = std::ranges::find(data.pointers, input.location, &EidasListPointer::location);
        if (pointer == data.pointers.end()) throw Error(ErrorCode::integrity, "National XML location is absent from the authenticated LOTL");
        if (std::ranges::find(data.lists, pointer->territory, &EidasListEvidence::territory) != data.lists.end()) {
            throw Error(ErrorCode::invalid_argument, "Only one trusted-list snapshot per national territory can be used");
        }
        const auto list = Document::open(input.xml, {options.max_xml_bytes});
        add_national_list(data, *pointer, list.bytes(), options.max_xml_nodes, options.max_xml_bytes, input.minimum_sequence);
    }
    return EidasTrustStore(std::move(impl));
}

std::chrono::sys_seconds EidasTrustStore::lists_as_of() const { return impl_->data.as_of; }
const EidasListEvidence& EidasTrustStore::lotl() const { return impl_->data.lotl; }
std::span<const EidasListPointer> EidasTrustStore::pointers() const { return impl_->data.pointers; }
std::span<const EidasListEvidence> EidasTrustStore::lists() const { return impl_->data.lists; }

EidasQualification EidasTrustStore::assess_certificate(std::span<const std::uint8_t> certificate_der,
                                                       std::span<const std::vector<std::uint8_t>> intermediates_der,
                                                       std::chrono::sys_seconds reference_time,
                                                       EidasCertificateKind purpose) const {
    return detail::eidas::qualify(impl_->data, certificate_der, intermediates_der, reference_time, purpose);
}

} // namespace cydoclab

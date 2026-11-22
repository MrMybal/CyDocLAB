#pragma once

#include "eidas_xml.hpp"

#include <set>

namespace cydoclab::detail::eidas {

inline constexpr std::string_view lotl_type{"http://uri.etsi.org/TrstSvc/TrustedList/TSLType/EUlistofthelists"};
inline constexpr std::string_view national_type{"http://uri.etsi.org/TrstSvc/TrustedList/TSLType/EUgeneric"};
inline constexpr std::string_view service_extension{"http://uri.etsi.org/TrstSvc/TrustedList/SvcInfoExt/"};

struct Criteria {
    enum class Kind { unsupported, all, any, none, key_usage, policies, extended_key_usage, subject_attributes };
    Kind kind = Kind::unsupported;
    std::vector<Criteria> children;
    std::vector<std::pair<int, bool>> bits;
    std::vector<std::string> identifiers;
};

struct QualificationRule {
    Criteria criteria;
    std::vector<std::string> qualifiers;
};

struct ServiceSnapshot {
    std::string name;
    std::string type;
    std::string status;
    Time since;
    std::vector<Certificate> identities;
    std::set<std::string, std::less<>> scopes;
    std::vector<QualificationRule> rules;
    bool root_ca = false;
    bool unsupported_extension = false;
};

struct Service {
    std::size_t list = 0;
    std::string provider;
    std::vector<std::string> provider_names;
    std::vector<ServiceSnapshot> history; // Most recent entry first.
    bool unordered_history = false;
};

struct TrustData {
    Time as_of;
    EidasListEvidence lotl;
    std::vector<EidasListPointer> pointers;
    std::vector<EidasListEvidence> lists;
    std::vector<Service> services;
    std::size_t max_path_candidates = 0;
};

bool country_code(std::string_view value);
std::string checked_pin(std::string value);
std::size_t canonical_limit(std::size_t max_xml_bytes);
EidasListEvidence authenticate_list(std::string digest, const SignedListXml& xml, std::string_view type,
                                    std::string_view territory, std::string location, std::span<const std::string> pins,
                                    Time as_of, std::optional<std::uint64_t> minimum_sequence = {}, bool archive = false);
std::vector<EidasListPointer> read_pointers(const SignedListXml& xml, bool european = false);
void add_national_list(TrustData& data, const EidasListPointer& pointer, std::span<const std::uint8_t> bytes,
                       std::size_t max_nodes, std::size_t max_bytes, std::optional<std::uint64_t> minimum_sequence = {});

EidasQualification qualify(const TrustData& data, std::span<const std::uint8_t> leaf,
                          std::span<const std::vector<std::uint8_t>> intermediates,
                          Time reference, EidasCertificateKind purpose);

} // namespace cydoclab::detail::eidas

namespace cydoclab {
struct EidasTrustStore::Impl { detail::eidas::TrustData data; };
}

#pragma once

#include <map>
#include <memory>
#include <string_view>

#include <libxml/tree.h>
#include <openssl/x509.h>

#include <cydoclab/eidas.hpp>

namespace cydoclab::detail::eidas {

using Time = std::chrono::sys_seconds;
using Certificate = std::shared_ptr<X509>;
using XmlDocument = std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)>;
inline constexpr std::string_view tsl_ns = "http://uri.etsi.org/02231/v2#";
inline constexpr std::string_view additional_ns = "http://uri.etsi.org/02231/v2/additionaltypes#";
inline constexpr std::string_view qualifications_ns = "http://uri.etsi.org/TrstSvc/SvcInfoExt/eSigDir-1999-93-EC-TrustedList/#";

bool element(const xmlNode* node, std::string_view ns, std::string_view name);
xmlNode* child(const xmlNode* parent, std::string_view ns, std::string_view name, bool required = false);
std::string text(const xmlNode* node);
std::string attribute(const xmlNode* node, const char* name);
std::optional<Time> parse_time(std::string_view value);
std::optional<Time> x509_time(const ASN1_TIME* value);
Certificate certificate_der(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> decode_base64(std::string_view value);
std::string fingerprint(X509* certificate);
XmlDocument parse_eidas_xml(std::span<const std::uint8_t> bytes);
bool xml_digest_matches(std::span<const std::uint8_t> content, const xmlNode* node);

struct ListSignature {
    std::string signer_sha256;
    std::optional<Time> archive_signing_time;
    std::string archive_payload_sha256;
};

class SignedListXml {
public:
    SignedListXml(std::span<const std::uint8_t> bytes, std::size_t max_nodes, std::size_t max_canonical_bytes);
    xmlNode* root() const { return xmlDocGetRootElement(document_.get()); }
    ListSignature verify(std::span<const std::string> signer_pins, Time issued, Time as_of, bool closed = false) const;

private:
    std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> document_{nullptr, xmlFreeDoc};
    std::map<std::string, xmlNode*, std::less<>> ids_;
    xmlNode* signature_ = nullptr;
    std::size_t canonical_limit_;
};

} // namespace cydoclab::detail::eidas

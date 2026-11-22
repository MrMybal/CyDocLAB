#include "eidas_xml.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <climits>
#include <ctime>

#include <libxml/c14n.h>
#include <libxml/parser.h>
#include <libxml/xmlIO.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/rsa.h>
#include <openssl/x509v3.h>

namespace cydoclab::detail::eidas {
namespace {

constexpr std::string_view ds = "http://www.w3.org/2000/09/xmldsig#";
constexpr std::string_view enveloped = "http://www.w3.org/2000/09/xmldsig#enveloped-signature";
constexpr std::string_view xades = "http://uri.etsi.org/01903/v1.3.2#";
constexpr std::string_view exc_c14n = "http://www.w3.org/2001/10/xml-exc-c14n#";

template <auto Free, class T>
auto own(T* value) { return std::unique_ptr<T, decltype(Free)>(value, Free); }

void free_xml(xmlChar* value) { xmlFree(value); }

std::string_view view(const xmlChar* value) {
    return value ? std::string_view(reinterpret_cast<const char*>(value)) : std::string_view{};
}

bool space(char value) { return value == ' ' || value == '\t' || value == '\r' || value == '\n'; }

bool descends(const xmlNode* node, const xmlNode* parent) {
    for (; node; node = node->parent) {
        if (node == parent) return true;
    }
    return false;
}

struct CanonicalMethod {
    int mode = XML_C14N_1_0;
    std::vector<std::string> prefixes;
};

CanonicalMethod canonical_method(const xmlNode* element) {
    const auto uri = attribute(element, "Algorithm");
    CanonicalMethod result;
    if (uri == exc_c14n) result.mode = XML_C14N_EXCLUSIVE_1_0;
    else if (uri == "http://www.w3.org/2006/12/xml-c14n11") result.mode = XML_C14N_1_1;
    else if (uri != "http://www.w3.org/TR/2001/REC-xml-c14n-20010315") {
        throw Error(ErrorCode::unsupported, "Unsupported trusted-list XML canonicalization algorithm");
    }
    bool has_parameters = false;
    for (auto* node = element->children; node; node = node->next) {
        if (node->type != XML_ELEMENT_NODE) continue;
        if (result.mode != XML_C14N_EXCLUSIVE_1_0 || !eidas::element(node, exc_c14n, "InclusiveNamespaces") ||
            has_parameters) throw Error(ErrorCode::unsupported, "Unsupported XML canonicalization parameters");
        has_parameters = true;
        const auto list = attribute(node, "PrefixList");
        std::size_t at = 0;
        while (at < list.size()) {
            if (space(list[at])) { ++at; continue; }
            const auto begin = at;
            while (at < list.size() && !space(list[at])) ++at;
            result.prefixes.push_back(list.substr(begin, at - begin));
        }
    }
    return result;
}

struct Visibility {
    const xmlNode* subtree;
    const xmlNode* excluded;
};

int visible(void* data, xmlNode* node, xmlNode* parent) {
    const auto& selection = *static_cast<const Visibility*>(data);
    const auto* element = node->type == XML_ATTRIBUTE_NODE || node->type == XML_NAMESPACE_DECL ? parent : node;
    return (!selection.subtree || descends(element, selection.subtree)) &&
        (!selection.excluded || !descends(element, selection.excluded));
}

struct Output {
    std::vector<std::uint8_t> bytes;
    std::size_t limit;
    bool failed = false;
};

int write_output(void* context, const char* input, int length) noexcept {
    auto& output = *static_cast<Output*>(context);
    if (length < 0 || static_cast<std::size_t>(length) > output.limit - output.bytes.size()) {
        output.failed = true;
        return -1;
    }
    try {
        output.bytes.insert(output.bytes.end(), input, input + length);
    } catch (...) {
        output.failed = true;
        return -1;
    }
    return length;
}

std::vector<std::uint8_t> canonical(xmlDoc* doc, Visibility selection, const CanonicalMethod& method, std::size_t limit) {
    Output data{{}, limit};
    auto* output = xmlOutputBufferCreateIO(write_output, nullptr, &data, nullptr);
    if (!output) throw Error(ErrorCode::io, "Could not allocate XML canonicalization output");
    std::vector<xmlChar*> prefixes;
    for (const auto& prefix : method.prefixes) {
        prefixes.push_back(reinterpret_cast<xmlChar*>(const_cast<char*>(prefix.c_str())));
    }
    prefixes.push_back(nullptr);
    const auto result = xmlC14NExecute(doc, visible, &selection, method.mode, prefixes.data(), 0, output);
    const auto closed = xmlOutputBufferClose(output);
    if (data.failed) throw Error(ErrorCode::limit, "Trusted-list canonical XML exceeds its byte limit");
    if (result < 0 || closed < 0) throw Error(ErrorCode::malformed, "Trusted-list XML canonicalization failed");
    return std::move(data.bytes);
}

const EVP_MD* digest(std::string_view uri) {
    if (uri == "http://www.w3.org/2001/04/xmlenc#sha256") return EVP_sha256();
    if (uri == "http://www.w3.org/2001/04/xmldsig-more#sha384") return EVP_sha384();
    if (uri == "http://www.w3.org/2001/04/xmlenc#sha512") return EVP_sha512();
    throw Error(ErrorCode::unsupported, "Unsupported trusted-list XML reference digest");
}

bool digest_matches(std::span<const std::uint8_t> content, const xmlNode* node) {
    const auto md = digest(attribute(child(node, ds, "DigestMethod", true), "Algorithm"));
    const auto expected = decode_base64(text(child(node, ds, "DigestValue", true)));
    std::array<unsigned char, EVP_MAX_MD_SIZE> actual{};
    unsigned int size = 0;
    return EVP_Digest(content.data(), content.size(), actual.data(), &size, md, nullptr) == 1 &&
        expected.size() == size && CRYPTO_memcmp(actual.data(), expected.data(), size) == 0;
}

struct SignatureMethod {
    const EVP_MD* digest;
    int key_type;
    bool pss = false;
};

SignatureMethod signature_method(const xmlNode* method) {
    for (auto* parameter = method->children; parameter; parameter = parameter->next) {
        if (parameter->type == XML_ELEMENT_NODE) throw Error(ErrorCode::unsupported, "Unsupported XML signature parameters");
    }
    const auto algorithm = attribute(method, "Algorithm");
    std::string_view uri = algorithm;
    constexpr std::string_view pss = "http://www.w3.org/2007/05/xmldsig-more#";
    if (uri.starts_with(pss)) {
        uri.remove_prefix(pss.size());
        if (uri == "sha256-rsa-MGF1") return {EVP_sha256(), EVP_PKEY_RSA, true};
        if (uri == "sha384-rsa-MGF1") return {EVP_sha384(), EVP_PKEY_RSA, true};
        if (uri == "sha512-rsa-MGF1") return {EVP_sha512(), EVP_PKEY_RSA, true};
    }
    constexpr std::string_view base = "http://www.w3.org/2001/04/xmldsig-more#";
    if (uri.starts_with(base)) {
        uri.remove_prefix(base.size());
        const auto key = uri.starts_with("rsa-") ? EVP_PKEY_RSA : uri.starts_with("ecdsa-") ? EVP_PKEY_EC : 0;
        if (key) {
            const auto hash = uri.substr(uri.find('-') + 1);
            if (hash == "sha256") return {EVP_sha256(), key};
            if (hash == "sha384") return {EVP_sha384(), key};
            if (hash == "sha512") return {EVP_sha512(), key};
        }
    }
    throw Error(ErrorCode::unsupported, "Unsupported trusted-list XML signature algorithm");
}

bool verify_signature(X509* cert, const SignatureMethod& method, std::span<const std::uint8_t> content,
                      std::span<const std::uint8_t> signature) {
    auto* key = X509_get0_pubkey(cert);
    if (!key || EVP_PKEY_get_security_bits(key) < 112) return false;
    const auto key_type = EVP_PKEY_get_base_id(key);
    if (key_type != method.key_type && !(method.pss && key_type == EVP_PKEY_RSA_PSS)) return false;
    std::vector<std::uint8_t> encoded;
    if (method.key_type == EVP_PKEY_EC) {
        const auto width = (EVP_PKEY_get_bits(key) + 7) / 8;
        if (width <= 0 || signature.size() != static_cast<std::size_t>(2 * width)) return false;
        const auto ec = own<ECDSA_SIG_free>(ECDSA_SIG_new());
        auto r = own<BN_free>(BN_bin2bn(signature.data(), width, nullptr));
        auto s = own<BN_free>(BN_bin2bn(signature.data() + width, width, nullptr));
        if (!ec || !r || !s || ECDSA_SIG_set0(ec.get(), r.get(), s.get()) != 1) return false;
        (void)r.release();
        (void)s.release();
        const auto length = i2d_ECDSA_SIG(ec.get(), nullptr);
        if (length <= 0) return false;
        encoded.resize(static_cast<std::size_t>(length));
        auto* cursor = encoded.data();
        if (i2d_ECDSA_SIG(ec.get(), &cursor) != length) return false;
        signature = encoded;
    }
    const auto ctx = own<EVP_MD_CTX_free>(EVP_MD_CTX_new());
    EVP_PKEY_CTX* parameters = nullptr;
    ERR_clear_error();
    if (!ctx || EVP_DigestVerifyInit(ctx.get(), &parameters, method.digest, nullptr, key) != 1) return false;
    if (method.pss && (EVP_PKEY_CTX_set_rsa_padding(parameters, RSA_PKCS1_PSS_PADDING) <= 0 ||
                       EVP_PKEY_CTX_set_rsa_mgf1_md(parameters, method.digest) <= 0 ||
                       EVP_PKEY_CTX_set_rsa_pss_saltlen(parameters, RSA_PSS_SALTLEN_DIGEST) <= 0)) return false;
    return EVP_DigestVerify(ctx.get(), signature.data(), signature.size(), content.data(), content.size()) == 1;
}

xmlParserErrors reject_resource(void*, const char*, const char*, xmlResourceType, xmlParserInputFlags, xmlParserInputPtr*) {
    return XML_IO_EACCES;
}

} // namespace

XmlDocument parse_eidas_xml(std::span<const std::uint8_t> bytes) {
    if (bytes.empty() || !std::in_range<int>(bytes.size())) throw Error(ErrorCode::limit, "Invalid XML byte size");
    auto parser = own<xmlFreeParserCtxt>(xmlNewParserCtxt());
    if (!parser) throw Error(ErrorCode::io, "Could not allocate an XML parser");
    xmlCtxtSetResourceLoader(parser.get(), reject_resource, nullptr);
    XmlDocument document(xmlCtxtReadMemory(parser.get(), reinterpret_cast<const char*>(bytes.data()),
        static_cast<int>(bytes.size()), nullptr, nullptr, XML_PARSE_NONET | XML_PARSE_NO_XXE | XML_PARSE_NOERROR |
        XML_PARSE_NOWARNING | XML_PARSE_NOCDATA), xmlFreeDoc);
    if (!document || document->intSubset || document->extSubset) {
        throw Error(ErrorCode::malformed, "Invalid XML or forbidden DTD in eIDAS evidence");
    }
    return document;
}

bool xml_digest_matches(std::span<const std::uint8_t> content, const xmlNode* node) {
    return digest_matches(content, node);
}

bool element(const xmlNode* node, std::string_view ns, std::string_view name) {
    return node && node->type == XML_ELEMENT_NODE && node->ns && view(node->ns->href) == ns && view(node->name) == name;
}

xmlNode* child(const xmlNode* parent, std::string_view ns, std::string_view name, bool required) {
    xmlNode* result = nullptr;
    for (auto* node = parent ? parent->children : nullptr; node; node = node->next) {
        if (!element(node, ns, name)) continue;
        if (result) throw Error(ErrorCode::malformed, "Duplicate XML element in trusted list: " + std::string(name));
        result = node;
    }
    if (!result && required) throw Error(ErrorCode::malformed, "Missing XML element in trusted list: " + std::string(name));
    return result;
}

std::string text(const xmlNode* node) {
    if (!node) return {};
    for (auto* item = node->children; item; item = item->next) {
        if (item->type == XML_ELEMENT_NODE) throw Error(ErrorCode::malformed, "Trusted-list XML scalar contains markup");
    }
    const auto content = own<free_xml>(xmlNodeGetContent(node));
    auto value = view(content.get());
    while (!value.empty() && space(value.front())) value.remove_prefix(1);
    while (!value.empty() && space(value.back())) value.remove_suffix(1);
    return std::string(value);
}

std::string attribute(const xmlNode* node, const char* name) {
    const auto value = own<free_xml>(xmlGetNoNsProp(node, reinterpret_cast<const xmlChar*>(name)));
    return std::string(view(value.get()));
}

std::optional<Time> parse_time(std::string_view value) {
    if (value.size() != 20 || !value.ends_with('Z') || value[4] != '-' || value[7] != '-' ||
        value[10] != 'T' || value[13] != ':' || value[16] != ':') return {};
    const auto integer = [&](std::size_t at, std::size_t length) -> int {
        const auto piece = value.substr(at, length);
        if (piece.size() != length || piece.find_first_not_of("0123456789") != std::string_view::npos) return -1;
        int result = 0;
        const auto conversion = std::from_chars(piece.data(), piece.data() + length, result);
        return conversion.ec == std::errc{} ? result : -1;
    };
    const auto date = std::chrono::year(integer(0, 4)) / static_cast<unsigned int>(integer(5, 2)) /
        static_cast<unsigned int>(integer(8, 2));
    const auto hour = integer(11, 2), minute = integer(14, 2), second = integer(17, 2);
    if (!date.ok() || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) return {};
    return std::chrono::sys_days(date) + std::chrono::hours(hour) + std::chrono::minutes(minute) +
        std::chrono::seconds(second);
}

std::optional<Time> x509_time(const ASN1_TIME* value) {
    std::tm date{};
    if (!value || ASN1_TIME_to_tm(value, &date) != 1) return {};
    const auto day = std::chrono::year(date.tm_year + 1900) / static_cast<unsigned int>(date.tm_mon + 1) /
        static_cast<unsigned int>(date.tm_mday);
    if (!day.ok()) return {};
    return std::chrono::sys_days(day) + std::chrono::hours(date.tm_hour) + std::chrono::minutes(date.tm_min) +
        std::chrono::seconds(date.tm_sec);
}

Certificate certificate_der(std::span<const std::uint8_t> bytes) {
    if (bytes.empty() || bytes.size() > 256 * 1024) throw Error(ErrorCode::malformed, "Invalid trusted-list DER certificate size");
    const auto* cursor = bytes.data();
    Certificate certificate(d2i_X509(nullptr, &cursor, static_cast<long>(bytes.size())), X509_free);
    if (!certificate || cursor != bytes.data() + bytes.size()) throw Error(ErrorCode::malformed, "Invalid trusted-list DER certificate");
    return certificate;
}

std::vector<std::uint8_t> decode_base64(std::string_view value) {
    std::string compact;
    compact.reserve(value.size());
    for (const auto ch : value) if (!space(ch)) compact.push_back(ch);
    if (compact.empty() || compact.size() > 384 * 1024 || compact.size() % 4 != 0) {
        throw Error(ErrorCode::malformed, "Invalid base64 field size in trusted-list XML");
    }
    const auto padding = compact.ends_with("==") ? 2 : compact.ends_with('=') ? 1 : 0;
    for (std::size_t index = 0; index < compact.size() - padding; ++index) {
        const auto ch = compact[index];
        if (!(ch >= 'A' && ch <= 'Z') && !(ch >= 'a' && ch <= 'z') && !(ch >= '0' && ch <= '9') && ch != '/' && ch != '+') {
            throw Error(ErrorCode::malformed, "Invalid base64 field in trusted-list XML");
        }
    }
    std::vector<std::uint8_t> result(compact.size() / 4 * 3);
    const auto decoded = EVP_DecodeBlock(result.data(), reinterpret_cast<const unsigned char*>(compact.data()),
        static_cast<int>(compact.size()));
    if (decoded < padding) throw Error(ErrorCode::malformed, "Could not decode trusted-list XML base64 field");
    result.resize(static_cast<std::size_t>(decoded - padding));
    return result;
}

std::string fingerprint(X509* certificate) {
    std::array<unsigned char, 32> hash{};
    unsigned int length = 0;
    if (X509_digest(certificate, EVP_sha256(), hash.data(), &length) != 1 || length != hash.size()) {
        throw Error(ErrorCode::integrity, "Could not fingerprint a trusted-list certificate");
    }
    constexpr std::string_view digits = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (const auto byte : hash) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}

SignedListXml::SignedListXml(std::span<const std::uint8_t> bytes, std::size_t max_nodes, std::size_t max_canonical_bytes)
    : document_(parse_eidas_xml(bytes)), canonical_limit_(max_canonical_bytes) {
    if (!element(root(), tsl_ns, "TrustServiceStatusList")) throw Error(ErrorCode::malformed, "Expected an ETSI trusted list");
    std::size_t count = 0;
    for (auto* node = root(); node;) {
        if (++count > max_nodes) throw Error(ErrorCode::limit, "Trusted-list XML node limit exceeded");
        if (node->type == XML_ENTITY_REF_NODE) throw Error(ErrorCode::malformed, "Entity reference in trusted-list XML");
        if (element(node, ds, "Signature")) {
            if (signature_ || node->parent != root()) throw Error(ErrorCode::malformed, "Trusted list has ambiguous XML signatures");
            signature_ = node;
        }
        if (node->type == XML_ELEMENT_NODE) {
            for (auto* attr = node->properties; attr; attr = attr->next) {
                if (++count > max_nodes) throw Error(ErrorCode::limit, "Trusted-list XML node limit exceeded");
                const auto name = view(attr->name);
                if (name != "Id" && name != "ID" && name != "id") continue;
                const auto value = own<free_xml>(xmlNodeListGetString(document_.get(), attr->children, 1));
                if (!view(value.get()).empty() && !ids_.emplace(view(value.get()), node).second) {
                    throw Error(ErrorCode::malformed, "Duplicate XML identifier in trusted list");
                }
            }
        }
        if (node->children) { node = node->children; continue; }
        while (node != root() && !node->next) node = node->parent;
        node = node == root() ? nullptr : node->next;
    }
    if (!signature_) throw Error(ErrorCode::integrity, "Trusted list has no enveloped XML signature");
}

ListSignature SignedListXml::verify(std::span<const std::string> signer_pins, Time issued, Time as_of, bool closed) const {
    auto* info = child(signature_, ds, "SignedInfo", true);
    const auto algorithm = signature_method(child(info, ds, "SignatureMethod", true));
    const auto signature = decode_base64(text(child(signature_, ds, "SignatureValue", true)));
    const auto signed_info = canonical(document_.get(), {info, nullptr},
        canonical_method(child(info, ds, "CanonicalizationMethod", true)), canonical_limit_);
    ListSignature verified;
    const xmlNode* signed_properties = nullptr;
    unsigned int references = 0, root_references = 0;
    for (auto* ref = info->children; ref; ref = ref->next) {
        if (!element(ref, ds, "Reference")) continue;
        if (++references > 8) throw Error(ErrorCode::limit, "Too many trusted-list XML signature references");
        if (!xmlHasNsProp(ref, BAD_CAST "URI", nullptr)) throw Error(ErrorCode::malformed, "XML reference URI is required");
        const auto uri = attribute(ref, "URI");
        const xmlNode* target = nullptr;
        if (!uri.empty()) {
            if (!uri.starts_with('#') || uri.size() == 1) throw Error(ErrorCode::unsupported, "External trusted-list XML reference");
            const auto id = ids_.find(std::string_view(uri).substr(1));
            if (id == ids_.end()) throw Error(ErrorCode::malformed, "Trusted-list XML reference has no unique target");
            target = id->second;
        }
        const bool whole = !target || target == root();
        if (!whole && (!element(target, xades, "SignedProperties") || !descends(target, signature_) ||
            attribute(ref, "Type") != "http://uri.etsi.org/01903#SignedProperties")) {
            throw Error(ErrorCode::unsupported, "Unsupported trusted-list XML signature reference target");
        }
        bool omit_signature = false, canon_present = false;
        CanonicalMethod method;
        const auto* transforms = child(ref, ds, "Transforms");
        for (auto* transform = transforms ? transforms->children : nullptr; transform; transform = transform->next) {
            if (transform->type != XML_ELEMENT_NODE) continue;
            if (!element(transform, ds, "Transform") || canon_present) throw Error(ErrorCode::unsupported, "Unsupported XML transform order");
            if (attribute(transform, "Algorithm") == enveloped) {
                if (!whole || omit_signature) throw Error(ErrorCode::unsupported, "Unsupported enveloped XML transform");
                for (auto* parameter = transform->children; parameter; parameter = parameter->next) {
                    if (parameter->type == XML_ELEMENT_NODE) throw Error(ErrorCode::unsupported, "Unsupported enveloped XML transform parameters");
                }
                omit_signature = true;
            } else {
                method = canonical_method(transform);
                canon_present = true;
            }
        }
        if (whole && (!omit_signature || ++root_references != 1)) {
            throw Error(ErrorCode::integrity, "Trusted-list signature must cover the entire list once");
        }
        const auto content = canonical(document_.get(), {target, omit_signature ? signature_ : nullptr}, method, canonical_limit_);
        if (!digest_matches(content, ref)) {
            throw Error(ErrorCode::integrity, "Trusted-list XML reference digest mismatch");
        }
        if (closed && !whole) {
            if (signed_properties) throw Error(ErrorCode::malformed, "Ambiguous signed properties on a closed trusted list");
            signed_properties = target;
        }
    }
    if (root_references != 1) throw Error(ErrorCode::integrity, "Trusted-list XML has no signed whole-list reference");
    if (closed) {
        CanonicalMethod payload_method;
        payload_method.mode = XML_C14N_EXCLUSIVE_1_0;
        verified.archive_payload_sha256 = sha256(canonical(document_.get(), {root(), signature_}, payload_method, canonical_limit_));
    }

    const xmlNode* certificate_digest = nullptr;
    const auto* properties = child(signed_properties, xades, "SignedSignatureProperties");
    if (const auto* signing_time = child(properties, xades, "SigningTime")) {
        const auto* qualifying = signed_properties->parent;
        const auto id = attribute(signature_, "Id");
        if (!element(qualifying, xades, "QualifyingProperties") || !element(qualifying->parent, ds, "Object") ||
            qualifying->parent->parent != signature_ || id.empty() || attribute(qualifying, "Target") != "#" + id) {
            throw Error(ErrorCode::integrity, "Archive signing time is not bound to the trusted-list signature");
        }
        verified.archive_signing_time = parse_time(text(signing_time));
        if (!verified.archive_signing_time || *verified.archive_signing_time < issued || *verified.archive_signing_time > as_of) {
            throw Error(ErrorCode::integrity, "Closed trusted-list signing time is outside its publication interval");
        }
        const auto* signing_certificate = child(properties, xades, "SigningCertificateV2");
        if (!signing_certificate) signing_certificate = child(properties, xades, "SigningCertificate");
        // XAdES puts the actual signing certificate first, before any optional chain entries.
        for (auto* item = signing_certificate ? signing_certificate->children : nullptr; item; item = item->next) {
            if (!element(item, xades, "Cert")) continue;
            certificate_digest = child(item, xades, "CertDigest", true);
            break;
        }
        if (!certificate_digest) throw Error(ErrorCode::integrity, "Archive signing time has no signed certificate digest");
    }

    const auto signature_date = verified.archive_signing_time.value_or(issued);
    const auto* key_info = child(signature_, ds, "KeyInfo", true);
    for (auto* data = key_info->children; data; data = data->next) {
        if (!element(data, ds, "X509Data")) continue;
        for (auto* node = data->children; node; node = node->next) {
            if (!element(node, ds, "X509Certificate")) continue;
            const auto bytes = decode_base64(text(node));
            const auto id = sha256(bytes);
            if (std::ranges::find(signer_pins, id) == signer_pins.end() ||
                (certificate_digest && !digest_matches(bytes, certificate_digest))) continue;
            const auto certificate = certificate_der(bytes);
            const auto from = x509_time(X509_get0_notBefore(certificate.get()));
            const auto until = x509_time(X509_get0_notAfter(certificate.get()));
            if (!from || !until || signature_date < *from || signature_date >= *until || signature_date > as_of ||
                ((X509_get_extension_flags(certificate.get()) & EXFLAG_KUSAGE) != 0 &&
                 (X509_get_key_usage(certificate.get()) & (KU_DIGITAL_SIGNATURE | KU_NON_REPUDIATION)) == 0)) continue;
            if (verify_signature(certificate.get(), algorithm, signed_info, signature)) {
                verified.signer_sha256 = id;
                return verified;
            }
        }
    }
    throw Error(ErrorCode::integrity, "Trusted-list XML signature does not verify with a pinned signer");
}

} // namespace cydoclab::detail::eidas

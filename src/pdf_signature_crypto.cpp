#include "pdf_signature_crypto.hpp"
#include "pdf_pades.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <limits>
#include <utility>

#include <openssl/bn.h>
#include <openssl/cms.h>
#include <openssl/err.h>
#include <openssl/ess.h>
#include <openssl/pem.h>
#include <openssl/ts.h>
#include <openssl/x509v3.h>

namespace cydoclab::detail {
namespace {

template <auto release, typename T>
auto own(T* pointer) {
    return std::unique_ptr<T, decltype(release)>(pointer, release);
}

void free_certificates(STACK_OF(X509)* stack) {
    sk_X509_pop_free(stack, X509_free);
}

void free_certificate_view(STACK_OF(X509)* stack) {
    sk_X509_free(stack);
}

void free_pem_records(STACK_OF(X509_INFO)* stack) {
    sk_X509_INFO_pop_free(stack, X509_INFO_free);
}

void free_openssl_string(char* pointer) {
    OPENSSL_free(pointer);
}

std::string openssl_error(std::string_view context) {
    const auto code = ERR_peek_last_error();
    if (code == 0) {
        return std::string(context);
    }
    std::array<char, 256> message{};
    ERR_error_string_n(code, message.data(), message.size());
    ERR_clear_error();
    return std::string(context) + ": " + message.data();
}

enum class PemRole { trust, intermediate, crl };

void retain_certificate(STACK_OF(X509)* certificates, X509* certificate) {
    if (X509_up_ref(certificate) != 1) {
        throw Error(ErrorCode::io, openssl_error("Could not retain an OpenSSL certificate"));
    }
    if (!sk_X509_push(certificates, certificate)) {
        X509_free(certificate);
        throw Error(ErrorCode::io, openssl_error("Could not retain an OpenSSL certificate"));
    }
}

void load_pem(const std::filesystem::path& path, PemRole role, X509_STORE* store, STACK_OF(X509)* certificates) {
    const auto input = Document::open(path, {16 * 1024 * 1024});
    ERR_clear_error();
    const auto bytes = input.bytes();
    const auto bio = own<BIO_free>(BIO_new_mem_buf(bytes.data(), static_cast<int>(bytes.size())));
    const auto decline_password = [](char*, int, int, void*) { return 0; };
    const auto records = own<free_pem_records>(bio ? PEM_X509_INFO_read_bio(bio.get(), nullptr, decline_password, nullptr) : nullptr);
    if (!records) {
        throw Error(ErrorCode::malformed, openssl_error("Could not load the configured certificate or CRL PEM file"));
    }
    int found = 0;
    for (int index = 0; index < sk_X509_INFO_num(records.get()); ++index) {
        const auto* record = sk_X509_INFO_value(records.get(), index);
        if (role == PemRole::crl && record->crl) {
            if (X509_STORE_add_crl(store, record->crl) != 1) {
                throw Error(ErrorCode::malformed, openssl_error("Could not load a configured CRL"));
            }
            ++found;
        } else if (role != PemRole::crl && record->x509) {
            if (role == PemRole::trust && X509_STORE_add_cert(store, record->x509) != 1) {
                throw Error(ErrorCode::malformed, openssl_error("Could not load a configured trust certificate"));
            }
            retain_certificate(certificates, record->x509);
            ++found;
        }
    }
    if (found == 0) {
        throw Error(ErrorCode::malformed, "The configured PEM file contains no certificates or CRLs for its role");
    }
}

std::string certificate_name(const X509_NAME* name) {
    const auto bio = own<BIO_free>(BIO_new(BIO_s_mem()));
    if (!bio || !name || X509_NAME_print_ex(bio.get(), name, 0, XN_FLAG_RFC2253) < 0) {
        return {};
    }
    char* data = nullptr;
    const auto length = BIO_get_mem_data(bio.get(), &data);
    return length > 0 ? std::string(data, static_cast<std::size_t>(length)) : std::string{};
}

std::optional<std::chrono::sys_seconds> certificate_time(const ASN1_TIME* value) {
    std::tm parsed{};
    if (!value || ASN1_TIME_to_tm(value, &parsed) != 1) {
        return std::nullopt;
    }
    namespace chrono = std::chrono;
    const auto date = chrono::year(parsed.tm_year + 1900) / static_cast<unsigned>(parsed.tm_mon + 1) /
        static_cast<unsigned>(parsed.tm_mday);
    if (!date.ok()) {
        return std::nullopt;
    }
    return chrono::sys_days(date) + chrono::hours(parsed.tm_hour) + chrono::minutes(parsed.tm_min) + chrono::seconds(parsed.tm_sec);
}

std::string certificate_fingerprint(X509* certificate) {
    std::array<std::uint8_t, EVP_MAX_MD_SIZE> digest{};
    unsigned size = 0;
    if (X509_digest(certificate, EVP_sha256(), digest.data(), &size) != 1) {
        return {};
    }
    constexpr std::string_view alphabet = "0123456789abcdef";
    std::string result;
    result.reserve(size * 2);
    for (unsigned index = 0; index < size; ++index) {
        result.push_back(alphabet[digest[index] >> 4]);
        result.push_back(alphabet[digest[index] & 15]);
    }
    return result;
}

std::string asn1_integer_hex(const ASN1_INTEGER* value) {
    const auto number = own<BN_free>(value ? ASN1_INTEGER_to_BN(value, nullptr) : nullptr);
    const auto hex = own<free_openssl_string>(number ? BN_bn2hex(number.get()) : nullptr);
    return hex ? std::string(hex.get()) : std::string{};
}

std::string algorithm_name(const ASN1_OBJECT* algorithm, bool numeric = false) {
    if (!algorithm) return {};
    const auto length = OBJ_obj2txt(nullptr, 0, algorithm, numeric);
    if (length <= 0) return {};
    std::string name(static_cast<std::size_t>(length) + 1, '\0');
    OBJ_obj2txt(name.data(), length + 1, algorithm, numeric);
    name.resize(static_cast<std::size_t>(length));
    return name;
}

PdfSigningCertificate certificate_details(X509* signer, CMS_SignerInfo* info, std::chrono::sys_seconds at) {
    PdfSigningCertificate result;
    result.subject = certificate_name(X509_get_subject_name(signer));
    result.issuer = certificate_name(X509_get_issuer_name(signer));
    result.serial_hex = asn1_integer_hex(X509_get0_serialNumber(signer));
    result.sha256 = certificate_fingerprint(signer);
    result.not_before = certificate_time(X509_get0_notBefore(signer));
    result.not_after = certificate_time(X509_get0_notAfter(signer));
    if (result.not_before && result.not_after && *result.not_before <= *result.not_after) {
        result.validity = at < *result.not_before ? PdfCertificateValidity::not_yet_valid :
            at > *result.not_after ? PdfCertificateValidity::expired : PdfCertificateValidity::valid;
    }
    if ((X509_get_extension_flags(signer) & EXFLAG_KUSAGE) != 0) {
        result.signing_key_usage = (X509_get_key_usage(signer) & (KU_DIGITAL_SIGNATURE | KU_NON_REPUDIATION)) != 0;
    }
    X509_ALGOR* digest = nullptr;
    CMS_SignerInfo_get0_algs(info, nullptr, nullptr, &digest, nullptr);
    if (digest) {
        const ASN1_OBJECT* algorithm = nullptr;
        X509_ALGOR_get0(&algorithm, nullptr, nullptr, digest);
        if (algorithm) {
            result.digest_algorithm = algorithm_name(algorithm);
            const auto nid = OBJ_obj2nid(algorithm);
            result.legacy_digest = nid == NID_sha1 || nid == NID_md5 || nid == NID_md4;
        }
    }
    return result;
}

struct ChainResult { int result; int error; std::string message; };

ChainResult verify_chain(X509_STORE* store, X509* signer, STACK_OF(X509)* untrusted, std::time_t time,
                         int purpose, bool check_revocation) {
    ERR_clear_error();
    const auto context = own<X509_STORE_CTX_free>(X509_STORE_CTX_new());
    if (!context || X509_STORE_CTX_init(context.get(), store, signer, untrusted) != 1 ||
        X509_STORE_CTX_set_purpose(context.get(), purpose) != 1) {
        return {-1, X509_V_OK, openssl_error("Could not initialize certificate chain validation")};
    }
    X509_STORE_CTX_set_time(context.get(), 0, time);
    X509_VERIFY_PARAM_set_auth_level(X509_STORE_CTX_get0_param(context.get()), 2);
    if (check_revocation) {
        // Check every certificate of the path: a revoked intermediate authority must not pass.
        X509_STORE_CTX_set_flags(context.get(), X509_V_FLAG_CRL_CHECK | X509_V_FLAG_CRL_CHECK_ALL);
    }
    const auto verified = X509_verify_cert(context.get());
    const auto code = X509_STORE_CTX_get_error(context.get());
    return {verified, code, X509_verify_cert_error_string(code)};
}

X509* find_certificate(CMS_SignerInfo* item, STACK_OF(X509)* supplemental, STACK_OF(X509)* embedded) {
    for (auto* stack : {embedded, supplemental}) {
        for (int index = 0; index < sk_X509_num(stack); ++index) {
            auto* certificate = sk_X509_value(stack, index);
            if (CMS_SignerInfo_cert_cmp(item, certificate) == 0) {
                return certificate;
            }
        }
    }
    return nullptr;
}

std::shared_ptr<X509> retain_for_pades(X509* certificate) {
    if (X509_up_ref(certificate) != 1) throw Error(ErrorCode::io, openssl_error("Could not retain a validation certificate"));
    return {certificate, X509_free};
}

PadesSubject capture_subject(X509* signer, STACK_OF(X509)* embedded) {
    PadesSubject result;
    result.leaf = retain_for_pades(signer);
    for (int index = 0; index < sk_X509_num(embedded); ++index) {
        result.cms_certificates.push_back(retain_for_pades(sk_X509_value(embedded, index)));
    }
    return result;
}

template <typename Attribute, auto decode, auto release>
auto signed_certificate_attribute(CMS_SignerInfo* item, int nid, bool& malformed) {
    const auto index = CMS_signed_get_attr_by_NID(item, nid, -1);
    if (index < 0) {
        return own<release>(static_cast<Attribute*>(nullptr));
    }
    auto* attribute = CMS_signed_get_attr(item, index);
    auto* value = attribute && X509_ATTRIBUTE_count(attribute) == 1 ? X509_ATTRIBUTE_get0_type(attribute, 0) : nullptr;
    if (!value || ASN1_TYPE_get(value) != V_ASN1_SEQUENCE || CMS_signed_get_attr_by_NID(item, nid, index) >= 0) {
        malformed = true;
        return own<release>(static_cast<Attribute*>(nullptr));
    }
    const auto length = ASN1_STRING_length(value->value.sequence);
    const auto* begin = ASN1_STRING_get0_data(value->value.sequence);
    const auto* cursor = begin;
    auto parsed = own<release>(length > 0 ? decode(nullptr, &cursor, length) : nullptr);
    malformed |= !parsed || cursor != begin + length;
    return parsed;
}

bool verify_ess(CMS_SignerInfo* item, X509* signer, STACK_OF(X509)* certificates) {
    bool malformed = false;
    const auto v1 = signed_certificate_attribute<ESS_SIGNING_CERT, d2i_ESS_SIGNING_CERT, ESS_SIGNING_CERT_free>(
        item, NID_id_smime_aa_signingCertificate, malformed);
    const auto v2 = signed_certificate_attribute<ESS_SIGNING_CERT_V2, d2i_ESS_SIGNING_CERT_V2, ESS_SIGNING_CERT_V2_free>(
        item, NID_id_smime_aa_signingCertificateV2, malformed);
    const auto with_leaf = own<free_certificate_view>(sk_X509_new_null());
    if (malformed || !with_leaf || !sk_X509_push(with_leaf.get(), signer)) {
        return false;
    }
    for (int index = 0; index < sk_X509_num(certificates); ++index) {
        auto* certificate = sk_X509_value(certificates, index);
        if (X509_cmp(certificate, signer) != 0 && !sk_X509_push(with_leaf.get(), certificate)) {
            return false;
        }
    }
    return OSSL_ESS_check_signing_certs(v1.get(), v2.get(), with_leaf.get(), 1) == 1;
}

auto available_certificates(STACK_OF(X509)* embedded, STACK_OF(X509)* supplemental) {
    auto available = own<free_certificate_view>(sk_X509_new_null());
    if (available) {
        for (auto* certificates : {embedded, supplemental}) {
            for (int index = 0; index < sk_X509_num(certificates); ++index) {
                if (!sk_X509_push(available.get(), sk_X509_value(certificates, index))) {
                    available.reset();
                    return available;
                }
            }
        }
    }
    return available;
}

bool timestamp_name_matches(GENERAL_NAME* name, X509* signer) {
    if (!name || (name->type == GEN_DIRNAME && X509_NAME_cmp(name->d.dirn, X509_get_subject_name(signer)) == 0)) {
        return true;
    }
    const auto names = own<GENERAL_NAMES_free>(
        static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(signer, NID_subject_alt_name, nullptr, nullptr)));
    for (int index = 0; index < sk_GENERAL_NAME_num(names.get()); ++index) {
        if (GENERAL_NAME_cmp(name, sk_GENERAL_NAME_value(names.get(), index)) == 0) return true;
    }
    return false;
}

using Bytes = std::span<const std::uint8_t>;

Bytes octets(const ASN1_STRING* string) {
    if (!string || ASN1_STRING_length(string) <= 0) return {};
    return {ASN1_STRING_get0_data(string), static_cast<std::size_t>(ASN1_STRING_length(string))};
}

std::optional<std::string> contents_vri_key(Bytes decoded_contents) {
    std::array<std::uint8_t, EVP_MAX_MD_SIZE> hash{};
    unsigned int size = 0;
    // SHA-1 is the PDF VRI lookup identifier. The timestamp message imprint is verified separately.
    if (EVP_Digest(decoded_contents.data(), decoded_contents.size(), hash.data(), &size, EVP_sha1(), nullptr) != 1) {
        ERR_clear_error();
        return {};
    }
    constexpr std::string_view hex = "0123456789ABCDEF";
    std::string key;
    key.reserve(size * 2);
    for (unsigned int index = 0; index < size; ++index) {
        key.push_back(hex[hash[index] >> 4]);
        key.push_back(hex[hash[index] & 15]);
    }
    return key;
}

auto timestamp_info(CMS_ContentInfo* token) {
    auto** content = CMS_get0_content(token);
    const auto encoded = octets(content ? *content : nullptr);
    const auto* cursor = encoded.data();
    auto info = own<TS_TST_INFO_free>(
        encoded.empty() ? nullptr : d2i_TS_TST_INFO(nullptr, &cursor, static_cast<long>(encoded.size())));
    if (info && cursor != encoded.data() + encoded.size()) info.reset();
    return info;
}

bool verify_imprint(TS_TST_INFO* info, Bytes before, Bytes after, PdfTimestampValidation& report) {
    auto* imprint = TS_TST_INFO_get_msg_imprint(info);
    const auto* alg = imprint ? TS_MSG_IMPRINT_get_algo(imprint) : nullptr;
    const ASN1_OBJECT* oid = nullptr;
    int parameter_type = V_ASN1_UNDEF;
    if (alg) X509_ALGOR_get0(&oid, &parameter_type, nullptr, alg);
    report.imprint_algorithm = algorithm_name(oid);
    const auto* md = oid ? EVP_get_digestbyobj(oid) : nullptr;
    if (!md || EVP_MD_get_size(md) < 28 || (EVP_MD_get_flags(md) & EVP_MD_FLAG_XOF) != 0 ||
        (parameter_type != V_ASN1_UNDEF && parameter_type != V_ASN1_NULL)) {
        report.integrity = PdfSignatureIntegrity::unsupported;
        report.diagnostics.emplace_back("The RFC 3161 message imprint digest is unsupported or too weak");
        return false;
    }
    const auto ctx = own<EVP_MD_CTX_free>(EVP_MD_CTX_new());
    std::array<std::uint8_t, EVP_MAX_MD_SIZE> computed{};
    unsigned int size = 0;
    if (!ctx || EVP_DigestInit_ex(ctx.get(), md, nullptr) != 1 ||
        EVP_DigestUpdate(ctx.get(), before.data(), before.size()) != 1 ||
        (!after.empty() && EVP_DigestUpdate(ctx.get(), after.data(), after.size()) != 1) ||
        EVP_DigestFinal_ex(ctx.get(), computed.data(), &size) != 1) {
        report.diagnostics.push_back(openssl_error("Could not compute the RFC 3161 message imprint"));
        return false;
    }
    const auto expected = octets(TS_MSG_IMPRINT_get_msg(imprint));
    if (size != expected.size() || CRYPTO_memcmp(computed.data(), expected.data(), size) != 0) {
        report.integrity = PdfSignatureIntegrity::invalid;
        report.diagnostics.emplace_back("The RFC 3161 message imprint differs from the timestamped bytes");
        return false;
    }
    return true;
}

} // namespace

struct PdfSignatureCrypto::Impl {
    std::unique_ptr<X509_STORE, decltype(&X509_STORE_free)> store{X509_STORE_new(), X509_STORE_free};
    std::unique_ptr<STACK_OF(X509), decltype(&free_certificates)> supplemental{sk_X509_new_null(), free_certificates};
    std::chrono::sys_seconds at;
    bool check_trust;
    bool check_revocation;
    std::size_t max_timestamps;
    DssTimestampInputs vri;

    Impl(const PdfSignatureOptions& options, std::chrono::sys_seconds validation_time, STACK_OF(X509)* dss_certificates,
        DssTimestampInputs vri_inputs)
        : at(validation_time), check_trust(options.use_openssl_default_trust_paths || !options.trusted_pem_files.empty()),
          check_revocation(!options.crl_pem_files.empty()), max_timestamps(options.max_timestamps_per_signature),
          vri(vri_inputs) {
        if (!store || !supplemental) {
            throw Error(ErrorCode::io, openssl_error("Could not initialize OpenSSL certificate storage"));
        }
        const auto seconds = at.time_since_epoch().count();
        if (!std::in_range<std::time_t>(seconds)) {
            throw Error(ErrorCode::invalid_argument, "Certificate validation time is outside the OpenSSL time range");
        }
        if (options.use_openssl_default_trust_paths && X509_STORE_set_default_paths(store.get()) != 1) {
            throw Error(ErrorCode::io, openssl_error("Could not initialize OpenSSL default trust paths"));
        }
        for (const auto& path : options.trusted_pem_files) load_pem(path, PemRole::trust, store.get(), supplemental.get());
        for (const auto& path : options.intermediate_pem_files) load_pem(path, PemRole::intermediate, store.get(), supplemental.get());
        for (const auto& path : options.crl_pem_files) load_pem(path, PemRole::crl, store.get(), supplemental.get());
        for (int index = 0; index < sk_X509_num(dss_certificates); ++index) {
            retain_certificate(supplemental.get(), sk_X509_value(dss_certificates, index));
        }
    }

    void check_certificate(PdfSigningCertificate& report, X509* signer, STACK_OF(X509)* untrusted,
                           std::chrono::sys_seconds at_time, int purpose) const {
        const auto seconds = at_time.time_since_epoch().count();
        if (!std::in_range<std::time_t>(seconds)) {
            if (check_trust) report.trust = PdfCertificateTrust::indeterminate;
            if (check_revocation) report.revocation = PdfCertificateRevocation::indeterminate;
            report.trust_detail = "Certificate validation time is outside the OpenSSL time range";
            return;
        }
        const auto time = static_cast<std::time_t>(seconds);
        if (check_trust) {
            const auto chain = verify_chain(store.get(), signer, untrusted, time, purpose, false);
            report.trust = chain.result == 1 ? PdfCertificateTrust::trusted :
                chain.result == 0 ? PdfCertificateTrust::untrusted : PdfCertificateTrust::indeterminate;
            report.trust_detail = chain.message;
        }
        if (check_revocation) {
            if (report.trust != PdfCertificateTrust::trusted) {
                report.revocation = PdfCertificateRevocation::indeterminate;
                report.revocation_detail = "A trusted certificate chain is required to verify the configured CRLs";
                return;
            }
            const auto checked = verify_chain(store.get(), signer, untrusted, time, purpose, true);
            report.revocation = checked.result == 1 ? PdfCertificateRevocation::good :
                checked.error == X509_V_ERR_CERT_REVOKED ? PdfCertificateRevocation::revoked : PdfCertificateRevocation::indeterminate;
            report.revocation_detail = checked.message;
        }
    }

    void verify_timestamp(CMS_ContentInfo* token, Bytes before, Bytes after, PdfTimestampValidation& report,
                          PadesSubject* material) const {
        const auto invalidate = [&](std::string message) {
            report.integrity = PdfSignatureIntegrity::invalid;
            report.diagnostics.push_back(std::move(message));
        };
        if (!token || OBJ_obj2nid(CMS_get0_type(token)) != NID_pkcs7_signed ||
            CMS_is_detached(token) != 0 || OBJ_obj2nid(CMS_get0_eContentType(token)) != NID_id_smime_ct_TSTInfo ||
            sk_CMS_SignerInfo_num(CMS_get0_SignerInfos(token)) != 1) {
            invalidate("RFC 3161 requires an encapsulated TSTInfo with exactly one CMS signer");
            return;
        }
        const auto info = timestamp_info(token);
        if (!info || TS_TST_INFO_get_version(info.get()) != 1) {
            invalidate("RFC 3161 TSTInfo is missing or malformed");
            return;
        }
        const auto* time = TS_TST_INFO_get_time(info.get());
        const auto time_bytes = octets(time);
        if (!time_bytes.empty()) {
            report.generalized_time.assign(reinterpret_cast<const char*>(time_bytes.data()), time_bytes.size());
        }
        report.generation_time = certificate_time(time);
        report.policy_oid = algorithm_name(TS_TST_INFO_get_policy_id(info.get()), true);
        report.serial_hex = asn1_integer_hex(TS_TST_INFO_get_serial(info.get()));
        if (!report.generation_time || report.generalized_time.size() < 15 || !report.generalized_time.ends_with('Z') ||
            report.policy_oid.empty() || report.serial_hex.empty() || report.serial_hex.starts_with('-')) {
            invalidate("RFC 3161 generation time, policy or serial number is invalid");
            return;
        }
        if (TS_TST_INFO_get_ext_by_critical(info.get(), 1, -1) >= 0) {
            report.integrity = PdfSignatureIntegrity::unsupported;
            report.diagnostics.emplace_back("RFC 3161 token contains an unsupported critical extension");
            return;
        }
        auto* signer_info = sk_CMS_SignerInfo_value(CMS_get0_SignerInfos(token), 0);
        const auto embedded = own<free_certificates>(CMS_get1_certs(token));
        const auto available = available_certificates(embedded.get(), supplemental.get());
        auto* signer = find_certificate(signer_info, supplemental.get(), embedded.get());
        if (!available || !signer) {
            report.diagnostics.emplace_back("RFC 3161 timestamp signer certificate is unavailable");
            return;
        }
        report.certificate = certificate_details(signer, signer_info, *report.generation_time);
        check_certificate(*report.certificate, signer, available.get(), *report.generation_time, X509_PURPOSE_TIMESTAMP_SIGN);
        ERR_clear_error();
        if (X509_check_purpose(signer, X509_PURPOSE_TIMESTAMP_SIGN, 0) != 1 ||
            !timestamp_name_matches(TS_TST_INFO_get_tsa(info.get()), signer)) {
            invalidate("RFC 3161 TSA certificate purpose or name does not match the timestamp");
            return;
        }
        CMS_SignerInfo_set1_signer_cert(signer_info, signer);
        if (CMS_verify(token, supplemental.get(), nullptr, nullptr, nullptr, CMS_BINARY | CMS_NO_SIGNER_CERT_VERIFY) != 1) {
            invalidate(openssl_error("RFC 3161 CMS signature failed"));
            return;
        }
        X509* verified_signer = nullptr;
        CMS_SignerInfo_get0_algs(signer_info, nullptr, &verified_signer, nullptr, nullptr);
        if (!verified_signer || X509_cmp(verified_signer, signer) != 0 || !verify_ess(signer_info, signer, available.get())) {
            invalidate(openssl_error("RFC 3161 CMS signature or ESS certificate binding failed"));
            return;
        }
        if (*report.generation_time > at) {
            invalidate("RFC 3161 generation time follows the configured validation time");
            return;
        }
        if (verify_imprint(info.get(), before, after, report)) {
            report.integrity = PdfSignatureIntegrity::verified;
            if (material) *material = capture_subject(signer, embedded.get());
        }
    }

    bool append_timestamps(CMS_SignerInfo* signer, std::size_t index, PdfSignatureValidation& result,
                           PadesSignatureMaterial* material) const {
        const auto signed_value = octets(CMS_SignerInfo_get0_signature(signer));
        int position = -1;
        while ((position = CMS_unsigned_get_attr_by_NID(signer, NID_id_smime_aa_timeStampToken, position)) >= 0) {
            auto* attribute = CMS_unsigned_get_attr(signer, position);
            for (int value = 0; value < std::max(1, X509_ATTRIBUTE_count(attribute)); ++value) {
                if (result.timestamps.size() >= max_timestamps) return false;
                PdfTimestampValidation timestamp;
                timestamp.kind = PdfTimestampKind::signature_value;
                timestamp.signer_index = index;
                auto* timestamp_material = material ? &material->timestamps.emplace_back() : nullptr;
                auto* raw = X509_ATTRIBUTE_get0_type(attribute, value);
                const auto encoded = raw && ASN1_TYPE_get(raw) == V_ASN1_SEQUENCE ? octets(raw->value.sequence) : Bytes{};
                const auto* cursor = encoded.data();
                const auto token = own<CMS_ContentInfo_free>(
                    encoded.empty() ? nullptr : d2i_CMS_ContentInfo(nullptr, &cursor, static_cast<long>(encoded.size())));
                if (!token || cursor != encoded.data() + encoded.size() || signed_value.empty()) {
                    timestamp.integrity = PdfSignatureIntegrity::invalid;
                    timestamp.diagnostics.emplace_back("Malformed CMS signature timestamp attribute");
                } else {
                    verify_timestamp(token.get(), signed_value, {}, timestamp, timestamp_material);
                }
                result.timestamps.push_back(std::move(timestamp));
            }
        }
        return true;
    }

    void append_vri_timestamps(CMS_ContentInfo* signed_data, PdfSignatureValidation& signature,
                               PadesSignatureMaterial* material) const {
        if (!signature.vri_key || signature.integrity != PdfSignatureIntegrity::verified) return;
        auto* signers = CMS_get0_SignerInfos(signed_data);
        for (std::size_t index = 0; index < vri.records.size(); ++index) {
            const auto& record = vri.records[index];
            if (record.kind != PdfDssEvidenceKind::vri_timestamp ||
                std::ranges::find(record.vri_keys, *signature.vri_key) == record.vri_keys.end()) continue;
            if (signature.timestamps.size() >= max_timestamps) {
                signature.diagnostics.emplace_back("VRI timestamp inventory exceeded the configured limit");
                return;
            }
            PdfTimestampValidation timestamp;
            timestamp.kind = PdfTimestampKind::vri_signature_value;
            timestamp.dss_evidence = index;
            auto* subject = material ? &material->timestamps.emplace_back() : nullptr;
            const auto valid_location = std::ranges::any_of(record.timestamp_locations, [&](const auto& location) {
                return location.key == *signature.vri_key && !location.has_tu && location.revision &&
                    signature.signed_revision && *location.revision > *signature.signed_revision;
            });
            if (!valid_location) {
                timestamp.integrity = PdfSignatureIntegrity::invalid;
                timestamp.diagnostics.emplace_back("VRI/TS requires a later VRI revision with no simultaneous TU entry");
            } else if (record.status != PdfDssEvidenceStatus::decoded) {
                timestamp.integrity = record.status == PdfDssEvidenceStatus::malformed ? PdfSignatureIntegrity::invalid :
                    PdfSignatureIntegrity::unavailable;
                timestamp.diagnostics.push_back(record.diagnostic);
            } else {
                const auto& bytes = vri.material[index];
                const auto* cursor = bytes.data();
                const auto token = own<CMS_ContentInfo_free>(bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<long>::max())
                    ? nullptr : d2i_CMS_ContentInfo(nullptr, &cursor, static_cast<long>(bytes.size())));
                if (!token || cursor != bytes.data() + bytes.size() ||
                    OBJ_obj2nid(CMS_get0_eContentType(token.get())) != NID_id_smime_ct_TSTInfo) {
                    timestamp.integrity = PdfSignatureIntegrity::invalid;
                    timestamp.diagnostics.emplace_back("VRI/TS is not a complete RFC 3161 token");
                } else {
                    const auto info = timestamp_info(token.get());
                    Bytes signature_value;
                    for (int signer = 0; info && signer < sk_CMS_SignerInfo_num(signers); ++signer) {
                        const auto value = octets(CMS_SignerInfo_get0_signature(sk_CMS_SignerInfo_value(signers, signer)));
                        PdfTimestampValidation probe;
                        if (value.empty() || !verify_imprint(info.get(), value, {}, probe)) continue;
                        if (timestamp.signer_index) {
                            timestamp.signer_index.reset();
                            break;
                        }
                        timestamp.signer_index = static_cast<std::size_t>(signer);
                        signature_value = value;
                    }
                    if (!timestamp.signer_index) {
                        timestamp.integrity = PdfSignatureIntegrity::invalid;
                        timestamp.diagnostics.emplace_back("The VRI timestamp imprint does not identify exactly one CMS signature value");
                    } else {
                        verify_timestamp(token.get(), signature_value, {}, timestamp, subject);
                    }
                }
            }
            signature.timestamps.push_back(std::move(timestamp));
        }
    }
};

PdfSignatureCrypto::PdfSignatureCrypto(const PdfSignatureOptions& options, std::chrono::sys_seconds validation_time,
                                       STACK_OF(X509)* dss_certificates, DssTimestampInputs vri)
    : impl_(std::make_unique<Impl>(options, validation_time, dss_certificates, vri)) {}

PdfSignatureCrypto::~PdfSignatureCrypto() = default;

void PdfSignatureCrypto::verify_rfc3161(CMS_ContentInfo* token, std::span<const std::uint8_t> content,
                                      PdfTimestampValidation& result, PadesSubject* material) const {
    impl_->verify_timestamp(token, content, {}, result, material);
}

std::vector<X509_CRL*> PdfSignatureCrypto::configured_crls() const {
    std::vector<X509_CRL*> result;
    const auto* objects = X509_STORE_get0_objects(impl_->store.get());
    for (int index = 0; index < sk_X509_OBJECT_num(objects); ++index) {
        if (auto* crl = X509_OBJECT_get0_X509_CRL(sk_X509_OBJECT_value(objects, index))) result.push_back(crl);
    }
    return result;
}

X509_STORE* PdfSignatureCrypto::trust_store() const {
    return impl_->check_trust ? impl_->store.get() : nullptr;
}

STACK_OF(X509)* PdfSignatureCrypto::supplemental_certificates() const {
    return impl_->supplemental.get();
}

void PdfSignatureCrypto::verify(std::span<const std::uint8_t> der, std::span<const std::uint8_t> before,
                                std::span<const std::uint8_t> after, PdfSignatureValidation& result,
                                PadesSignatureMaterial* material) const {
    if (der.size() > static_cast<std::size_t>(std::numeric_limits<long>::max()) ||
        before.size() + after.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        result.diagnostics.emplace_back("CMS verification input exceeds the OpenSSL buffer range");
        return;
    }
    ERR_clear_error();
    const auto* cursor = der.data();
    const auto cms = own<CMS_ContentInfo_free>(d2i_CMS_ContentInfo(nullptr, &cursor, static_cast<long>(der.size())));
    if (!cms || !std::all_of(cursor, der.data() + der.size(), [](auto byte) { return byte == 0; }) ||
        OBJ_obj2nid(CMS_get0_type(cms.get())) != NID_pkcs7_signed) {
        result.integrity = PdfSignatureIntegrity::invalid;
        result.diagnostics.push_back(openssl_error("Contents do not contain a CMS SignedData value with zero padding"));
        return;
    }
    result.vri_key = contents_vri_key(der);
    if (result.subfilter == "/ETSI.RFC3161") {
        PdfTimestampValidation timestamp;
        auto* timestamp_material = material ? &material->timestamps.emplace_back() : nullptr;
        impl_->verify_timestamp(cms.get(), before, after, timestamp, timestamp_material);
        result.integrity = timestamp.integrity;
        result.timestamps.push_back(std::move(timestamp));
        impl_->append_vri_timestamps(cms.get(), result, material);
        return;
    }
    if (CMS_is_detached(cms.get()) != 1) {
        result.integrity = PdfSignatureIntegrity::invalid;
        result.diagnostics.emplace_back("Contents do not contain detached CMS data");
        return;
    }

    const auto embedded = own<free_certificates>(CMS_get1_certs(cms.get()));
    auto* infos = CMS_get0_SignerInfos(cms.get());
    const auto count = sk_CMS_SignerInfo_num(infos);
    if (count <= 0) {
        result.integrity = PdfSignatureIntegrity::invalid;
        result.diagnostics.emplace_back("Detached CMS contains no signer information");
        return;
    }
    const auto available = available_certificates(embedded.get(), impl_->supplemental.get());
    if (!available) {
        result.diagnostics.emplace_back("Unable to allocate a certificate set");
        return;
    }
    bool missing_certificate = false;
    for (int index = 0; index < count; ++index) {
        auto* info = sk_CMS_SignerInfo_value(infos, index);
        auto* certificate = find_certificate(info, impl_->supplemental.get(), embedded.get());
        if (certificate) CMS_SignerInfo_set1_signer_cert(info, certificate);
        missing_certificate |= certificate == nullptr;
    }
    if (missing_certificate) {
        result.diagnostics.emplace_back("A CMS signer certificate is absent from both the signature and supplemental certificates");
    } else {
        std::vector<std::uint8_t> signed_data;
        signed_data.reserve(before.size() + after.size());
        signed_data.insert(signed_data.end(), before.begin(), before.end());
        signed_data.insert(signed_data.end(), after.begin(), after.end());
        const auto input = own<BIO_free>(BIO_new_mem_buf(signed_data.data(), static_cast<int>(signed_data.size())));
        ERR_clear_error();
        // Chain trust is evaluated separately. CMS still verifies the signature and its signed content.
        if (!input) {
            result.diagnostics.emplace_back("Unable to allocate detached CMS data input");
        } else if (CMS_verify(cms.get(), impl_->supplemental.get(), nullptr, input.get(), nullptr,
                              CMS_BINARY | CMS_NO_SIGNER_CERT_VERIFY) == 1) {
            result.integrity = PdfSignatureIntegrity::verified;
            // Collisions make MD5 and MD4 signatures unable to bind the signed bytes.
            for (int index = 0; index < count; ++index) {
                X509_ALGOR* digest = nullptr;
                CMS_SignerInfo_get0_algs(sk_CMS_SignerInfo_value(infos, index), nullptr, nullptr, &digest, nullptr);
                const ASN1_OBJECT* algorithm = nullptr;
                if (digest) X509_ALGOR_get0(&algorithm, nullptr, nullptr, digest);
                const auto nid = algorithm ? OBJ_obj2nid(algorithm) : NID_undef;
                if (nid == NID_md5 || nid == NID_md4) {
                    result.integrity = PdfSignatureIntegrity::unsupported;
                    result.diagnostics.emplace_back("The signature uses an MD5 or MD4 digest, which does not protect against collisions");
                    break;
                }
            }
        } else {
            result.integrity = PdfSignatureIntegrity::invalid;
            result.diagnostics.push_back(openssl_error("Detached CMS integrity verification failed"));
        }
    }

    bool timestamp_inventory_complete = true;
    for (int index = 0; index < count; ++index) {
        auto* info = sk_CMS_SignerInfo_value(infos, index);
        if (timestamp_inventory_complete) {
            timestamp_inventory_complete = impl_->append_timestamps(info, static_cast<std::size_t>(index), result, material);
        }
        X509* signer = nullptr;
        CMS_SignerInfo_get0_algs(info, nullptr, &signer, nullptr, nullptr);
        if (!signer) signer = find_certificate(info, impl_->supplemental.get(), embedded.get());
        if (!signer) continue;
        if (result.subfilter == "/ETSI.CAdES.detached" && result.integrity == PdfSignatureIntegrity::verified) {
            ERR_clear_error();
            if (!verify_ess(info, signer, available.get())) {
                result.integrity = PdfSignatureIntegrity::invalid;
                result.diagnostics.push_back(openssl_error("CAdES signing certificate binding could not be verified"));
            }
        }
        auto certificate = certificate_details(signer, info, impl_->at);
        impl_->check_certificate(certificate, signer, available.get(), impl_->at, X509_PURPOSE_ANY);
        if (material) material->signers.push_back(capture_subject(signer, embedded.get()));
        result.signers.push_back(std::move(certificate));
    }
    if (!timestamp_inventory_complete) {
        result.diagnostics.emplace_back("CMS signature timestamp inventory exceeded the configured limit");
    }
    impl_->append_vri_timestamps(cms.get(), result, material);
}

} // namespace cydoclab::detail

#include <cydoclab/pdf_signatures.hpp>
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
#include <cydoclab/eidas_archive.hpp>
#include <miniz.h>
#endif
#ifdef CYDOCLAB_EIDAS_SYNC_ENABLED
#include <cydoclab/eidas_sync.hpp>
#endif

#include <algorithm>
#include <array>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string_view>

#ifdef CYDOCLAB_EIDAS_ENABLED
#include <fstream>
#endif

#include <openssl/cms.h>
#include <openssl/ocsp.h>
#include <openssl/pem.h>
#include <openssl/ts.h>
#include <openssl/x509v3.h>

using namespace cydoclab;

namespace {

template <auto release, typename T>
auto own(T* pointer) {
    return std::unique_ptr<T, decltype(release)>(pointer, release);
}

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

auto key() {
    auto result = own<EVP_PKEY_free>(EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "prime256v1"));
    require(static_cast<bool>(result), "Could not generate a fixture EC key");
    return result;
}

auto time_value(const char* utc) {
    auto result = own<ASN1_TIME_free>(ASN1_TIME_new());
    require(result && ASN1_TIME_set_string_X509(result.get(), utc) == 1, "Could not set fixture certificate time");
    return result;
}

void extension(X509* cert, X509* issuer, int nid, const char* value) {
    X509V3_CTX context{};
    X509V3_set_ctx(&context, issuer, cert, nullptr, nullptr, 0);
    const auto ext = own<X509_EXTENSION_free>(X509V3_EXT_conf_nid(nullptr, &context, nid, value));
    require(ext && X509_add_ext(cert, ext.get(), -1) == 1, "Could not set fixture certificate extension");
}

auto certificate(std::string_view name, EVP_PKEY* subject_key, long serial, X509* issuer = nullptr,
                 EVP_PKEY* issuer_key = nullptr, bool tsa = false, bool intermediary = false, bool eidas = false,
                 const char* country = "FR") {
    auto cert = own<X509_free>(X509_new());
    require(cert && X509_set_version(cert.get(), 2) == 1 && ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), serial) == 1 &&
            X509_set_pubkey(cert.get(), subject_key) == 1, "Could not create a fixture certificate");
    auto* subject = X509_get_subject_name(cert.get());
    require(subject && X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC,
            reinterpret_cast<const unsigned char*>(name.data()), static_cast<int>(name.size()), -1, 0) == 1,
            "Could not set fixture subject name");
    if (eidas) {
        require(X509_NAME_add_entry_by_txt(subject, "C", MBSTRING_ASC,
                reinterpret_cast<const unsigned char*>(country), -1, -1, 0) == 1 &&
                X509_NAME_add_entry_by_txt(subject, "O", MBSTRING_ASC,
                reinterpret_cast<const unsigned char*>("Fixture Trust Provider"), -1, -1, 0) == 1,
                "Could not add fixture trust provider identity");
    }
    require(X509_set_issuer_name(cert.get(), issuer ? X509_get_subject_name(issuer) : subject) == 1 &&
            X509_set1_notBefore(cert.get(), time_value("20250101000000Z").get()) == 1 &&
            X509_set1_notAfter(cert.get(), time_value("20310101000000Z").get()) == 1, "Could not set fixture certificate validity");
    const bool is_ca = !issuer || intermediary;
    extension(cert.get(), issuer ? issuer : cert.get(), NID_basic_constraints, is_ca ? "critical,CA:TRUE" : "critical,CA:FALSE");
    extension(cert.get(), issuer ? issuer : cert.get(), NID_key_usage,
              is_ca ? "critical,keyCertSign,cRLSign" : "critical,digitalSignature,nonRepudiation");
    if (tsa) extension(cert.get(), issuer, NID_ext_key_usage, "critical,timeStamping");
    require(X509_sign(cert.get(), issuer_key ? issuer_key : subject_key, EVP_sha256()) > 0, "Could not sign fixture certificate");
    return cert;
}

struct PemFiles {
    std::filesystem::path root{"cydoclab-fixture-root.pem"};
    std::filesystem::path wrong{"cydoclab-fixture-other-root.pem"};
    std::filesystem::path crl{"cydoclab-fixture-revoked.pem"};

    ~PemFiles() {
        std::error_code error;
        std::filesystem::remove(root, error);
        std::filesystem::remove(wrong, error);
        std::filesystem::remove(crl, error);
    }
};

void write_certificate(const std::filesystem::path& path, X509* cert) {
    const auto bio = own<BIO_free>(BIO_new_file(path.string().c_str(), "wb"));
    require(bio && PEM_write_bio_X509(bio.get(), cert) == 1, "Could not write the fixture CA certificate");
}

auto make_crl(X509* issuer, EVP_PKEY* issuer_key, X509* revoked_cert = nullptr,
              const char* next_update = "20280101000000Z") {
    auto list = own<X509_CRL_free>(X509_CRL_new());
    require(list && X509_CRL_set_version(list.get(), 1) == 1 &&
            X509_CRL_set_issuer_name(list.get(), X509_get_subject_name(issuer)) == 1 &&
            X509_CRL_set1_lastUpdate(list.get(), time_value(revoked_cert ? "20260301000000Z" : "20260101000000Z").get()) == 1 &&
            X509_CRL_set1_nextUpdate(list.get(), time_value(next_update).get()) == 1, "Could not initialize the fixture CRL");
    if (revoked_cert) {
        auto entry = own<X509_REVOKED_free>(X509_REVOKED_new());
        require(entry && X509_REVOKED_set_serialNumber(entry.get(), X509_get_serialNumber(revoked_cert)) == 1 &&
                X509_REVOKED_set_revocationDate(entry.get(), time_value("20260201000000Z").get()) == 1 &&
                X509_CRL_add0_revoked(list.get(), entry.get()) == 1, "Could not add fixture revocation");
        (void)entry.release();
    }
    require(X509_CRL_sort(list.get()) == 1 && X509_CRL_sign(list.get(), issuer_key, EVP_sha256()) > 0, "Could not sign the fixture CRL");
    return list;
}

void write_crl(const std::filesystem::path& path, X509* issuer, EVP_PKEY* issuer_key, X509* revoked_cert) {
    const auto list = make_crl(issuer, issuer_key, revoked_cert);
    const auto output = own<BIO_free>(BIO_new_file(path.string().c_str(), "wb"));
    require(output && PEM_write_bio_X509_CRL(output.get(), list.get()) == 1, "Could not write the fixture CRL");
}

std::string decimal_offset(std::size_t value) {
    std::ostringstream output;
    output << std::setw(10) << std::setfill('0') << value;
    return output.str();
}

struct Fixture { std::string bytes; std::size_t xref; };

constexpr std::size_t hex_capacity = 8192;
const std::string placeholder = " /ByteRange [0 0000000000 0000000000 0000000000] /Contents <" +
    std::string(hex_capacity, '0') + ">";

template <class Encode>
void fill_signature(Fixture& fixture, std::size_t offset, Encode&& encode) {
    constexpr std::string_view key = "/Contents ";
    const auto before = fixture.bytes.find(key, offset) + key.size();
    const auto after = before + hex_capacity + 2;
    constexpr std::string_view start = "/ByteRange [0 ";
    const auto range = fixture.bytes.find(start, offset) + start.size();
    fixture.bytes.replace(range, 32, decimal_offset(before) + ' ' + decimal_offset(after) + ' ' + decimal_offset(fixture.bytes.size() - after));
    const auto der = encode(fixture.bytes.substr(0, before) + fixture.bytes.substr(after));
    require(der.size() * 2 <= hex_capacity, "Fixture signature exceeds its placeholder");
    constexpr std::string_view digits = "0123456789ABCDEF";
    for (std::size_t index = 0; index < der.size(); ++index) {
        fixture.bytes[before + 1 + index * 2] = digits[der[index] >> 4];
        fixture.bytes[before + 2 + index * 2] = digits[der[index] & 15];
    }
}

template <auto Encode, class Value>
std::vector<unsigned char> der_encode(Value* value) {
    const auto size = Encode(value, nullptr);
    require(size > 0, "Could not size fixture DER");
    std::vector<unsigned char> der(static_cast<std::size_t>(size));
    auto* cursor = der.data();
    require(Encode(value, &cursor) == size, "Could not encode fixture DER");
    return der;
}

auto timestamp_token(std::string_view content, X509* tsa, EVP_PKEY* tsa_key, bool bad_imprint = false,
                     const char* generation_time = "20261009080522.123Z") {
    std::array<unsigned char, EVP_MAX_MD_SIZE> hash{};
    unsigned int length = 0;
    require(EVP_Digest(content.data(), content.size(), hash.data(), &length, EVP_sha256(), nullptr) == 1,
            "Could not hash fixture timestamp data");
    if (bad_imprint) hash[0] ^= 1;
    const auto alg = own<X509_ALGOR_free>(X509_ALGOR_new());
    const auto imprint = own<TS_MSG_IMPRINT_free>(TS_MSG_IMPRINT_new());
    const auto info = own<TS_TST_INFO_free>(TS_TST_INFO_new());
    const auto policy = own<ASN1_OBJECT_free>(OBJ_txt2obj("1.2.3.4", 1));
    const auto serial = own<ASN1_INTEGER_free>(ASN1_INTEGER_new());
    const auto time = own<ASN1_GENERALIZEDTIME_free>(ASN1_GENERALIZEDTIME_new());
    require(alg && imprint && info && policy && serial && time, "Could not allocate fixture timestamp data");
    require(X509_ALGOR_set0(alg.get(), OBJ_nid2obj(NID_sha256), V_ASN1_NULL, nullptr) == 1 &&
            TS_MSG_IMPRINT_set_algo(imprint.get(), alg.get()) == 1 &&
            TS_MSG_IMPRINT_set_msg(imprint.get(), hash.data(), static_cast<int>(length)) == 1 &&
            TS_TST_INFO_set_version(info.get(), 1) == 1 && TS_TST_INFO_set_policy_id(info.get(), policy.get()) == 1 &&
            TS_TST_INFO_set_msg_imprint(info.get(), imprint.get()) == 1 &&
            ASN1_INTEGER_set(serial.get(), 23) == 1 && TS_TST_INFO_set_serial(info.get(), serial.get()) == 1 &&
            ASN1_GENERALIZEDTIME_set_string(time.get(), generation_time) == 1 &&
            TS_TST_INFO_set_time(info.get(), time.get()) == 1, "Could not set fixture TSTInfo");
    const auto der = der_encode<i2d_TS_TST_INFO>(info.get());
    const auto input = own<BIO_free>(BIO_new_mem_buf(der.data(), static_cast<int>(der.size())));
    const auto cms = own<CMS_ContentInfo_free>(CMS_sign(nullptr, nullptr, nullptr, nullptr, CMS_PARTIAL | CMS_BINARY));
    require(input && cms && CMS_set1_eContentType(cms.get(), OBJ_nid2obj(NID_id_smime_ct_TSTInfo)) == 1 &&
            CMS_add1_signer(cms.get(), tsa, tsa_key, EVP_sha256(), CMS_CADES) &&
            CMS_final(cms.get(), input.get(), nullptr, CMS_BINARY) == 1, "Could not sign fixture TSTInfo");
    return der_encode<i2d_CMS_ContentInfo>(cms.get());
}

struct FixturePolicies {
    std::string transform;
    std::string lock;
    bool certify = true;
    bool nested_field = false;
    bool page_template = false;
    bool template_widget = false;
    bool field_appearance = false;
};

Fixture signed_pdf(X509* signer, EVP_PKEY* signer_key, bool cades = false, bool ess = true,
                   int permission = 2, X509* tsa = nullptr, EVP_PKEY* tsa_key = nullptr, bool bad_timestamp = false,
                   const FixturePolicies& policies = {}) {
    const auto subfilter = cades ? "/ETSI.CAdES.detached" : "/adbe.pkcs7.detached";
    std::string references;
    if (policies.certify) {
        references += "<< /TransformMethod /DocMDP /TransformParams << /Type /TransformParams /P " +
            std::to_string(permission) + " /V /1.2 >> >> ";
    }
    if (!policies.transform.empty()) {
        references += "<< /Type /SigRef /TransformMethod /FieldMDP /Data 1 0 R /TransformParams " + policies.transform + " >>";
    }
    const int model_id = policies.nested_field ? 10 : 9;
    std::vector<std::string> objects{
        std::string("<< /Type /Catalog /Pages 2 0 R /AcroForm 5 0 R") +
            (policies.certify ? " /Perms << /DocMDP 7 0 R >>" : "") +
            (policies.page_template ? " /Names << /Templates << /Names [(Invoice) " + std::to_string(model_id) + " 0 R] >> >>" : "") + " >>",
        "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Contents 4 0 R /Annots [6 0 R 8 0 R] >>",
        "<< /Length 4 /Label (Before) >>\nstream\nq Q\nendstream",
        policies.nested_field ? "<< /Fields [6 0 R 9 0 R] /SigFlags 3 >>" : "<< /Fields [6 0 R 8 0 R] /SigFlags 3 >>",
        std::string("<< /Type /Annot /Subtype /Widget /Rect [0 0 0 0] /P 3 0 R /FT /Sig /T (Approval) /V 7 0 R") +
            (policies.lock.empty() ? "" : " /Lock " + policies.lock) + " >>",
        std::string("<< /Type /Sig /Filter /Adobe.PPKLite /SubFilter ") + subfilter + placeholder +
            (references.empty() ? "" : " /Reference [" + references + "]") + " >>",
        policies.nested_field ?
            "<< /Type /Annot /Subtype /Widget /Rect [30 30 90 90] /P 3 0 R /Parent 9 0 R /T (Text) >>" :
            "<< /Type /Annot /Subtype /Widget /Rect [30 30 90 90] /P 3 0 R /FT /Tx /T (Text) /V (Blank) >>",
    };
    if (policies.nested_field) objects.emplace_back("<< /T (Group) /FT /Tx /V (Blank) /Kids [8 0 R] >>");
    if (policies.page_template) {
        objects.emplace_back("<< /Type /Template /MediaBox [0 0 300 300] /Resources << >> /Contents " +
            std::to_string(model_id + 1) + " 0 R" +
            (policies.template_widget ? " /Annots [" + std::to_string(model_id + 2) + " 0 R]" : "") + " >>");
        objects.emplace_back("<< /Length 4 >>\nstream\nq Q\nendstream");
        if (policies.template_widget) {
            objects.emplace_back("<< /Type /Annot /Subtype /Widget /Rect [20 20 90 40] /FT /Tx /T (Amount) /V (Zero) >>");
        }
    }
    if (policies.field_appearance) {
        const auto appearance = std::to_string(objects.size() + 1);
        objects[7].insert(objects[7].size() - 2, "/AP << /N " + appearance + " 0 R >> ");
        objects.emplace_back("<< /Type /XObject /Subtype /Form /BBox [0 0 60 60] /Resources << >> /Length 4 >>\nstream\nq Q\nendstream");
    }
    Fixture fixture{"%PDF-1.7\n", 0};
    std::vector<std::size_t> offsets;
    for (std::size_t index = 0; index < objects.size(); ++index) {
        offsets.push_back(fixture.bytes.size());
        fixture.bytes += std::to_string(index + 1) + " 0 obj\n" + objects[index] + "\nendobj\n";
    }
    fixture.xref = fixture.bytes.size();
    fixture.bytes += "xref\n0 " + std::to_string(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (const auto offset : offsets) fixture.bytes += decimal_offset(offset) + " 00000 n \n";
    fixture.bytes += "trailer\n<< /Size " + std::to_string(objects.size() + 1) +
        " /Root 1 0 R >>\nstartxref\n" + std::to_string(fixture.xref) + "\n%%EOF\n";
    fill_signature(fixture, offsets[6], [&](const std::string& content) {
        const auto input = own<BIO_free>(BIO_new_mem_buf(content.data(), static_cast<int>(content.size())));
        const auto cms = own<CMS_ContentInfo_free>(CMS_sign(signer, signer_key, nullptr, input.get(),
            CMS_BINARY | CMS_DETACHED | (cades && ess ? CMS_CADES : 0)));
        require(static_cast<bool>(cms), "Could not generate a fixture detached CMS signature");
        if (tsa) {
            auto* item = sk_CMS_SignerInfo_value(CMS_get0_SignerInfos(cms.get()), 0);
            const auto* value = CMS_SignerInfo_get0_signature(item);
            const std::string_view signature(reinterpret_cast<const char*>(ASN1_STRING_get0_data(value)), ASN1_STRING_length(value));
            const auto token = timestamp_token(signature, tsa, tsa_key, bad_timestamp);
            require(CMS_unsigned_add1_attr_by_NID(item, NID_id_smime_aa_timeStampToken, V_ASN1_SEQUENCE,
                    token.data(), static_cast<int>(token.size())) == 1, "Could not attach fixture signature timestamp");
        }
        return der_encode<i2d_CMS_ContentInfo>(cms.get());
    });
    return fixture;
}

std::string append_revision(const Fixture& signed_pdf, bool remove_signature) {
    auto output = signed_pdf.bytes;
    const auto offset = output.size();
    if (remove_signature) {
        output += "6 0 obj\n<< /Type /Annot /Subtype /Widget /Rect [0 0 0 0] /P 3 0 R /FT /Sig /T (Approval) >>\nendobj\n";
    } else {
        output += "4 0 obj\n<< /Length 4 /Label (After) >>\nstream\nq Q\nendstream\nendobj\n";
    }
    const auto xref = output.size();
    output += remove_signature ? "xref\n6 2\n" : "xref\n4 1\n";
    output += decimal_offset(offset) + " 00000 n \n";
    if (remove_signature) output += "0000000000 00001 f \n";
    output += "trailer\n<< /Size 9 /Root 1 0 R /Prev " + std::to_string(signed_pdf.xref) +
        " >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    return output;
}

Fixture append_objects(const Fixture& pdf, const std::map<int, std::string>& objects, int size) {
    Fixture result{pdf.bytes, 0};
    std::map<int, std::size_t> offsets;
    for (const auto& [id, content] : objects) {
        offsets.emplace(id, result.bytes.size());
        result.bytes += std::to_string(id) + " 0 obj\n" + content + "\nendobj\n";
    }
    result.xref = result.bytes.size();
    result.bytes += "xref\n";
    for (const auto& [id, offset] : offsets) {
        result.bytes += std::to_string(id) + " 1\n" + decimal_offset(offset) + " 00000 n \n";
    }
    result.bytes += "trailer\n<< /Size " + std::to_string(size) + " /Root 1 0 R /Prev " + std::to_string(pdf.xref) +
        " >>\nstartxref\n" + std::to_string(result.xref) + "\n%%EOF\n";
    return result;
}

Document document(const std::string& bytes) {
    return Document({bytes.begin(), bytes.end()}, "signature-fixture.pdf");
}

const PdfSignatureValidation& one(const PdfSignatureReport& report) {
    require(report.signatures.size() == 1, "Expected exactly one signature value");
    return report.signatures.front();
}

std::vector<unsigned char> ocsp_response(X509* target, X509* issuer, X509* responder, EVP_PKEY* key) {
    const auto id = own<OCSP_CERTID_free>(OCSP_cert_to_id(EVP_sha256(), target, issuer));
    const auto basic = own<OCSP_BASICRESP_free>(OCSP_BASICRESP_new());
    const auto first = time_value("20261001000000Z");
    const auto last = time_value("20271201000000Z");
    require(id && basic && OCSP_basic_add1_status(basic.get(), id.get(), V_OCSP_CERTSTATUS_GOOD,
            0, nullptr, first.get(), last.get()) &&
            OCSP_basic_sign(basic.get(), responder, key, EVP_sha256(), nullptr, 0) == 1,
            "Could not initialize a fixture OCSP response");
    auto* produced = const_cast<ASN1_GENERALIZEDTIME*>(OCSP_resp_get0_produced_at(basic.get()));
    require(produced && ASN1_GENERALIZEDTIME_set_string(produced, "20261010000000Z") == 1 &&
            OCSP_basic_sign(basic.get(), responder, key, EVP_sha256(), nullptr, OCSP_NOTIME | OCSP_NOCERTS) == 1,
            "Could not set the independent fixture OCSP production date");
    const auto wrapped = own<OCSP_RESPONSE_free>(OCSP_response_create(OCSP_RESPONSE_STATUS_SUCCESSFUL, basic.get()));
    require(static_cast<bool>(wrapped), "Could not wrap the fixture OCSP response");
    return der_encode<i2d_OCSP_RESPONSE>(wrapped.get());
}

std::string dss_stream(const std::vector<unsigned char>& der, bool hex = false) {
    std::string bytes;
    if (hex) {
        constexpr std::string_view digits = "0123456789ABCDEF";
        for (const auto byte : der) {
            bytes += digits[byte >> 4];
            bytes += digits[byte & 15];
        }
        bytes += '>';
    } else {
        bytes.assign(der.begin(), der.end());
    }
    return "<< /Length " + std::to_string(bytes.size()) + (hex ? " /Filter /ASCIIHexDecode" : "") +
        " >>\nstream\n" + bytes + "\nendstream";
}

struct DssFixtureItem {
    PdfDssEvidenceKind kind;
    std::vector<unsigned char> bytes;
};

struct VriFixtureTimestamp {
    std::string key;
    std::vector<unsigned char> token;
    bool has_tu = false;
};

Fixture add_dss(const Fixture& signed_pdf, int dss_id, const std::vector<DssFixtureItem>& items,
                const VriFixtureTimestamp* vri = nullptr) {
    std::map<int, std::string> objects{
        {1, "<< /Type /Catalog /Pages 2 0 R /AcroForm 5 0 R /Perms << /DocMDP 7 0 R >> /DSS " + std::to_string(dss_id) + " 0 R >>"},
    };
    std::map<PdfDssEvidenceKind, std::string> arrays;
    for (std::size_t index = 0; index < items.size(); ++index) {
        const int ref = dss_id + 1 + static_cast<int>(index);
        arrays[items[index].kind] += std::to_string(ref) + " 0 R ";
        objects.emplace(ref, dss_stream(items[index].bytes, index == 0));
    }
    std::string dictionary = "<< /Type /DSS";
    for (const auto& [kind, refs] : arrays) {
        const auto key = kind == PdfDssEvidenceKind::certificate ? "/Certs" : kind == PdfDssEvidenceKind::crl ? "/CRLs" : "/OCSPs";
        dictionary += std::string(" ") + key + " [" + refs + "]";
    }
    const int first_free = dss_id + static_cast<int>(items.size()) + 1;
    if (vri) {
        dictionary += " /VRI << /" + vri->key + " << /TS " + std::to_string(first_free) + " 0 R";
        if (vri->has_tu) dictionary += " /TU (D:20261009080522Z)";
        dictionary += " >> >>";
        objects.emplace(first_free, dss_stream(vri->token));
    } else if (arrays.contains(PdfDssEvidenceKind::certificate)) {
        dictionary += " /VRI << /0123456789ABCDEF0123456789ABCDEF01234567 << /Cert [" +
            arrays.at(PdfDssEvidenceKind::certificate) + "] >> >>";
    }
    objects.emplace(dss_id, dictionary + " >>");
    return append_objects(signed_pdf, objects, first_free + (vri ? 1 : 0));
}

Fixture archive_stamp(const Fixture& pdf, int id, std::string previous, X509* tsa, EVP_PKEY* key, const char* date) {
    const auto widgets = "6 0 R 8 0 R " + previous + std::to_string(id) + " 0 R";
    auto result = append_objects(pdf, {
        {3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Contents 4 0 R /Annots [" + widgets + "] >>"},
        {5, "<< /Fields [" + widgets + "] /SigFlags 3 >>"},
        {id, "<< /Type /Annot /Subtype /Widget /Rect [0 0 0 0] /P 3 0 R /FT /Sig /T (Archive" + std::to_string(id) +
            ") /V " + std::to_string(id + 1) + " 0 R >>"},
        {id + 1, "<< /Type /DocTimeStamp /Filter /Adobe.PPKLite /SubFilter /ETSI.RFC3161" + placeholder + " >>"}}, id + 2);
    fill_signature(result, result.bytes.find(std::to_string(id + 1) + " 0 obj\n", pdf.bytes.size()),
        [&](const std::string& content) { return timestamp_token(content, tsa, key, false, date); });
    return result;
}

auto directory_names(const X509_NAME* name) {
    auto names = own<GENERAL_NAMES_free>(sk_GENERAL_NAME_new_null());
    auto entry = own<GENERAL_NAME_free>(GENERAL_NAME_new());
    auto copy = own<X509_NAME_free>(X509_NAME_dup(name));
    require(names && entry && copy, "Could not create fixture issuer names");
    GENERAL_NAME_set0_value(entry.get(), GEN_DIRNAME, copy.release());
    require(sk_GENERAL_NAME_push(names.get(), entry.get()) == 1, "Could not add fixture issuer name");
    (void)entry.release();
    return names;
}

auto distribution_name(std::string_view uri) {
    auto point = own<DIST_POINT_NAME_free>(DIST_POINT_NAME_new());
    auto entry = own<GENERAL_NAME_free>(GENERAL_NAME_new());
    auto address = own<ASN1_IA5STRING_free>(ASN1_IA5STRING_new());
    require(point && entry && address && ASN1_STRING_set(address.get(), uri.data(), static_cast<int>(uri.size())) == 1,
        "Could not create a fixture CRL distribution point");
    point->type = 0;
    point->name.fullname = sk_GENERAL_NAME_new_null();
    GENERAL_NAME_set0_value(entry.get(), GEN_URI, address.release());
    require(point->name.fullname && sk_GENERAL_NAME_push(point->name.fullname, entry.get()) == 1,
        "Could not add fixture CRL distribution point name");
    (void)entry.release();
    return point;
}

void add_indirect_distribution_point(X509* target, X509* delegate, std::string_view uri) {
    auto points = own<CRL_DIST_POINTS_free>(CRL_DIST_POINTS_new());
    auto point = own<DIST_POINT_free>(DIST_POINT_new());
    require(points && point, "Could not allocate fixture certificate distribution points");
    point->distpoint = distribution_name(uri).release();
    point->CRLissuer = directory_names(X509_get_subject_name(delegate)).release();
    require(sk_DIST_POINT_push(points.get(), point.get()) == 1, "Could not add fixture CRL distribution point");
    (void)point.release();
    require(X509_add1_ext_i2d(target, NID_crl_distribution_points, points.get(), 0, 0) == 1,
        "Could not encode fixture certificate distribution point");
}

struct CrlFixtureEntry {
    X509* certificate;
    int reason;
    const X509_NAME* issuer = nullptr;
};

std::vector<unsigned char> scoped_crl(X509* signer, EVP_PKEY* key, long number, std::optional<long> base,
    const char* issued, const char* next, std::initializer_list<CrlFixtureEntry> records = {},
    std::string_view indirect_uri = {}, unsigned int reason_scope = 0) {
    const auto list = own<X509_CRL_free>(X509_CRL_new());
    auto crl_number = own<ASN1_INTEGER_free>(ASN1_INTEGER_new());
    require(list && crl_number && X509_CRL_set_version(list.get(), 1) == 1 &&
        X509_CRL_set_issuer_name(list.get(), X509_get_subject_name(signer)) == 1 &&
        X509_CRL_set1_lastUpdate(list.get(), time_value(issued).get()) == 1 &&
        X509_CRL_set1_nextUpdate(list.get(), time_value(next).get()) == 1 &&
        ASN1_INTEGER_set(crl_number.get(), number) == 1 &&
        X509_CRL_add1_ext_i2d(list.get(), NID_crl_number, crl_number.get(), 0, 0) == 1,
        "Could not initialize fixture CRL");
    if (base) {
        require(ASN1_INTEGER_set(crl_number.get(), *base) == 1 &&
            X509_CRL_add1_ext_i2d(list.get(), NID_delta_crl, crl_number.get(), 1, 0) == 1,
            "Could not encode fixture base CRL number");
    }
    if (!indirect_uri.empty() || reason_scope != 0) {
        auto point = own<ISSUING_DIST_POINT_free>(ISSUING_DIST_POINT_new());
        require(static_cast<bool>(point), "Could not allocate fixture CRL scope");
        if (!indirect_uri.empty()) {
            point->indirectCRL = 0xff;
            point->distpoint = distribution_name(indirect_uri).release();
        }
        if (reason_scope != 0) {
            point->onlysomereasons = ASN1_BIT_STRING_new();
            require(point->onlysomereasons != nullptr, "Could not allocate fixture CRL reasons");
            for (int bit = 1; bit <= 8; ++bit) {
                if ((reason_scope & (1u << bit)) != 0) {
                    require(ASN1_BIT_STRING_set_bit(point->onlysomereasons, bit, 1) == 1,
                        "Could not encode fixture CRL reason");
                }
            }
        }
        require(X509_CRL_add1_ext_i2d(list.get(), NID_issuing_distribution_point, point.get(), 1, 0) == 1,
            "Could not encode fixture CRL scope");
    }
    for (const auto& record : records) {
        auto entry = own<X509_REVOKED_free>(X509_REVOKED_new());
        const auto reason = own<ASN1_ENUMERATED_free>(ASN1_ENUMERATED_new());
        require(entry && reason && ASN1_ENUMERATED_set(reason.get(), record.reason) == 1 &&
            X509_REVOKED_set_serialNumber(entry.get(), X509_get_serialNumber(record.certificate)) == 1 &&
            X509_REVOKED_set_revocationDate(entry.get(), time_value(issued).get()) == 1 &&
            X509_REVOKED_add1_ext_i2d(entry.get(), NID_crl_reason, reason.get(), 0, 0) == 1,
            "Could not encode fixture CRL entry");
        if (record.issuer) {
            const auto name = directory_names(record.issuer);
            require(X509_REVOKED_add1_ext_i2d(entry.get(), NID_certificate_issuer, name.get(), 1, 0) == 1,
                "Could not encode fixture indirect CRL certificate issuer");
        }
        require(X509_CRL_add0_revoked(list.get(), entry.get()) == 1, "Could not append fixture CRL entry");
        (void)entry.release();
    }
    require(X509_CRL_sign(list.get(), key, EVP_sha256()) > 0, "Could not sign fixture scoped CRL");
    return der_encode<i2d_X509_CRL>(list.get());
}

VriFixtureTimestamp vri_timestamp(const Fixture& fixture, X509* tsa, EVP_PKEY* tsa_key, bool wrong_imprint = false) {
    constexpr std::string_view digits = "0123456789ABCDEF";
    const auto at = fixture.bytes.find("/Contents <", fixture.bytes.find("/SubFilter /ETSI.CAdES.detached"));
    require(at != std::string::npos, "Could not find fixture signature Contents");
    const auto contents = std::string_view(fixture.bytes).substr(at + std::string_view("/Contents <").size(), hex_capacity);
    std::vector<unsigned char> decoded;
    for (std::size_t index = 0; index < contents.size(); index += 2) {
        decoded.push_back(static_cast<unsigned char>(16 * digits.find(contents[index]) + digits.find(contents[index + 1])));
    }
    std::array<unsigned char, EVP_MAX_MD_SIZE> hash{};
    unsigned int bytes = 0;
    require(EVP_Digest(decoded.data(), decoded.size(), hash.data(), &bytes, EVP_sha1(), nullptr) == 1, "Could not hash fixture VRI key");
    VriFixtureTimestamp result;
    for (unsigned int index = 0; index < bytes; ++index) {
        result.key += digits[hash[index] >> 4];
        result.key += digits[hash[index] & 15];
    }
    const auto* cursor = decoded.data();
    const auto cms = own<CMS_ContentInfo_free>(d2i_CMS_ContentInfo(nullptr, &cursor, static_cast<long>(decoded.size())));
    require(static_cast<bool>(cms), "Could not decode the fixture CMS signature for VRI");
    auto* value = CMS_SignerInfo_get0_signature(sk_CMS_SignerInfo_value(CMS_get0_SignerInfos(cms.get()), 0));
    require(value && ASN1_STRING_length(value) > 0, "Could not find the fixture CMS signature value");
    result.token = timestamp_token({reinterpret_cast<const char*>(ASN1_STRING_get0_data(value)),
        static_cast<std::size_t>(ASN1_STRING_length(value))}, tsa, tsa_key, wrong_imprint);
    return result;
}

void test_pades(X509* root, EVP_PKEY* root_key, X509* wrong_issuer, EVP_PKEY* wrong_key,
                X509* tsa, EVP_PKEY* tsa_key, const PdfSignatureOptions& options) {
    const auto intermediate_key = key();
    const auto intermediate = certificate("PAdES Fixture Intermediate", intermediate_key.get(), 10, root, root_key, false, true);
    const auto signer_key = key();
    const auto signer = certificate("PAdES Fixture Signer", signer_key.get(), 11, intermediate.get(), intermediate_key.get());
    const auto original = signed_pdf(signer.get(), signer_key.get(), true, true, 2, tsa, tsa_key);
    const auto root_crl = make_crl(root, root_key);
    const auto intermediate_crl = make_crl(intermediate.get(), intermediate_key.get());
    const std::vector<DssFixtureItem> evidence{
        {PdfDssEvidenceKind::certificate, der_encode<i2d_X509>(intermediate.get())},
        {PdfDssEvidenceKind::certificate, der_encode<i2d_X509>(root)},
        {PdfDssEvidenceKind::crl, der_encode<i2d_X509_CRL>(root_crl.get())},
        {PdfDssEvidenceKind::crl, der_encode<i2d_X509_CRL>(intermediate_crl.get())},
    };
    const auto inspect = [&](const Fixture& pdf) { return validate_pdf_signatures(document(pdf.bytes), options); };
    const auto protracted = add_dss(original, 9, evidence);
    const auto lt = inspect(protracted);
    const auto& signature = one(lt);
    require(lt.dss_inventory_complete && lt.dss_evidence.size() == 4 && lt.dss_revisions == std::vector<std::size_t>{1} &&
            signature.integrity == PdfSignatureIntegrity::verified && signature.signers[0].trust == PdfCertificateTrust::trusted &&
            signature.pades.lt == PdfPadesEvidenceStatus::verified && signature.pades.lta == PdfPadesEvidenceStatus::indeterminate &&
            signature.pades.signer_chains.size() == 1 && signature.pades.signer_chains[0].chain.size() == 3 &&
            signature.pades.signer_chains[0].chain[1].embedded_certificate &&
            !lt.dss_evidence[*signature.pades.signer_chains[0].chain[1].embedded_certificate].vri_keys.empty(),
            "PAdES-LT should validate the CMS, the DSS-only intermediate and revocation for both non-anchor certificates");
    auto no_anchors = options;
    no_anchors.trusted_pem_files.clear();
    const auto untrusted = validate_pdf_signatures(document(protracted.bytes), no_anchors);
    require(one(untrusted).pades.lt == PdfPadesEvidenceStatus::indeterminate &&
            one(untrusted).signers[0].trust == PdfCertificateTrust::not_checked,
            "A root stored in the DSS must not establish trust");

    auto revoked_items = evidence;
    const auto revoke = make_crl(intermediate.get(), intermediate_key.get(), signer.get());
    revoked_items.back().bytes = der_encode<i2d_X509_CRL>(revoke.get());
    require(one(inspect(add_dss(original, 9, revoked_items))).pades.lt == PdfPadesEvidenceStatus::invalid,
            "A DSS CRL should reject a certificate revoked before its historical reference time");
    auto stale_items = evidence;
    const auto stale = make_crl(intermediate.get(), intermediate_key.get(), nullptr, "20260901000000Z");
    stale_items.back().bytes = der_encode<i2d_X509_CRL>(stale.get());
    require(one(inspect(add_dss(original, 9, stale_items))).pades.lt == PdfPadesEvidenceStatus::indeterminate,
            "A stale CRL must not establish historical good status outside its interval");

    const auto responder_key = key();
    const auto responder = certificate("Delegated fixture OCSP", responder_key.get(), 12, intermediate.get(), intermediate_key.get());
    extension(responder.get(), intermediate.get(), NID_ext_key_usage, "OCSPSigning");
    extension(responder.get(), intermediate.get(), NID_id_pkix_OCSP_noCheck, "ignored");
    require(X509_sign(responder.get(), intermediate_key.get(), EVP_sha256()) > 0, "Could not certify fixture OCSP responder");
    auto ocsp_items = evidence;
    ocsp_items.back() = {PdfDssEvidenceKind::ocsp, ocsp_response(signer.get(), intermediate.get(), responder.get(), responder_key.get())};
    const auto ocsp = inspect(add_dss(original, 9, ocsp_items));
    const auto& ocsp_signer = one(ocsp);
    if (ocsp_signer.pades.lt != PdfPadesEvidenceStatus::verified) {
        for (const auto& path : ocsp_signer.pades.signer_chains) {
            for (const auto& cert : path.chain) std::cerr << cert.subject << ' ' << cert.diagnostic << '\n';
        }
    }
    require(ocsp_signer.pades.lt == PdfPadesEvidenceStatus::verified &&
            ocsp_signer.pades.signer_chains[0].chain[0].revocation_evidence.size() == 1 &&
            ocsp.dss_evidence[ocsp_signer.pades.signer_chains[0].chain[0].revocation_evidence[0]].kind == PdfDssEvidenceKind::ocsp,
            "An authorized and matched OCSP response should substitute for the signer's CRL");
    ocsp_items.back().bytes = ocsp_response(signer.get(), intermediate.get(), wrong_issuer, wrong_key);
    require(one(inspect(add_dss(original, 9, ocsp_items))).pades.lt == PdfPadesEvidenceStatus::indeterminate,
            "A signed OCSP response from an unauthorized issuer must be ignored");
    ocsp_items.back().bytes = {0x30, 0x02, 0x01, 0x00};
    const auto malformed = inspect(add_dss(original, 9, ocsp_items));
    require(one(malformed).pades.lt == PdfPadesEvidenceStatus::indeterminate &&
            std::ranges::any_of(malformed.dss_evidence, [](const auto& record) {
                return record.kind == PdfDssEvidenceKind::ocsp && record.status == PdfDssEvidenceStatus::malformed;
            }), "Invalid DER must remain visible in the evidence inventory");

    const auto frozen = archive_stamp(protracted, 14, {}, tsa, tsa_key, "20261101000000Z");
    const auto lta = inspect(frozen);
    require(lta.signatures.size() == 2 && lta.dss_revisions == std::vector<std::size_t>{1, 2} &&
            lta.signatures[0].pades.lt == PdfPadesEvidenceStatus::verified &&
            lta.signatures[0].pades.lta == PdfPadesEvidenceStatus::verified && lta.signatures[0].pades.archive_covers_current_file &&
            lta.signatures[0].pades.archive_timestamp_revisions == std::vector<std::size_t>{2},
            "An RFC 3161 document timestamp should seal the applicable historic DSS data");
    const auto too_early = archive_stamp(original, 9, {}, tsa, tsa_key, "20261101000000Z");
    const auto unsealed = inspect(add_dss(too_early, 11, evidence));
    require(unsealed.signatures[0].pades.lt == PdfPadesEvidenceStatus::verified &&
            unsealed.signatures[0].pades.lta == PdfPadesEvidenceStatus::indeterminate &&
            !unsealed.signatures[0].pades.archive_covers_current_file,
            "DSS material appended after an archive timestamp must remain outside its seal");

    const auto expired_key = key();
    const auto expired_tsa = certificate("Renewed archive TSA", expired_key.get(), 13, root, root_key, true);
    require(X509_set1_notAfter(expired_tsa.get(), time_value("20261110000000Z").get()) == 1 &&
            X509_sign(expired_tsa.get(), root_key, EVP_sha256()) > 0, "Could not expire the old fixture TSA");
    const auto old_stamp = archive_stamp(protracted, 14, {}, expired_tsa.get(), expired_key.get(), "20261101000000Z");
    const auto no_renewal = inspect(old_stamp);
    require(no_renewal.signatures[0].pades.lta == PdfPadesEvidenceStatus::indeterminate,
            "An expired terminal TSA must not establish a new archive seal");
    const auto renewed = inspect(archive_stamp(old_stamp, 16, "14 0 R ", tsa, tsa_key, "20261105000000Z"));
    require(renewed.signatures[0].pades.lta == PdfPadesEvidenceStatus::verified &&
            renewed.signatures[0].pades.archive_timestamp_revisions == std::vector<std::size_t>{2, 3} &&
            renewed.signatures[1].timestamps[0].historical_time_trusted,
            "A later trusted timestamp should renew an earlier seal within the earlier TSA's lifetime");

    auto delta_items = evidence;
    delta_items.back().bytes = scoped_crl(intermediate.get(), intermediate_key.get(), 10, {},
        "20260901000000Z", "20261001000000Z", {{signer.get(), CRL_REASON_CERTIFICATE_HOLD}});
    delta_items.push_back({PdfDssEvidenceKind::crl, scoped_crl(intermediate.get(), intermediate_key.get(), 11, 10,
        "20261002000000Z", "20271201000000Z", {{signer.get(), CRL_REASON_REMOVE_FROM_CRL}})});
    const auto released = inspect(add_dss(original, 9, delta_items));
    const auto& released_signer = one(released);
    require(released_signer.pades.lt == PdfPadesEvidenceStatus::verified &&
            released_signer.pades.signer_chains[0].chain[0].revocation_evidence.size() == 2,
            "A valid delta must use its complete CRL and can lift certificateHold");
    delta_items.back().bytes = scoped_crl(intermediate.get(), intermediate_key.get(), 11, 10,
        "20261002000000Z", "20271201000000Z", {{signer.get(), CRL_REASON_KEY_COMPROMISE}});
    require(one(inspect(add_dss(original, 9, delta_items))).pades.lt == PdfPadesEvidenceStatus::invalid,
            "A matched delta CRL must apply a permanent revocation");
    delta_items.back().bytes = scoped_crl(intermediate.get(), intermediate_key.get(), 13, 12,
        "20261002000000Z", "20271201000000Z");
    require(one(inspect(add_dss(original, 9, delta_items))).pades.lt == PdfPadesEvidenceStatus::indeterminate,
            "A delta with a base number higher than the available complete CRL must remain inconclusive");
    auto scoped_items = evidence;
    scoped_items.back().bytes = scoped_crl(intermediate.get(), intermediate_key.get(), 30, {},
        "20261001000000Z", "20271201000000Z", {}, {}, 0x02);
    require(one(inspect(add_dss(original, 9, scoped_items))).pades.lt == PdfPadesEvidenceStatus::indeterminate,
            "A CRL scoped to one revocation reason must not establish full good status");
    scoped_items.push_back({PdfDssEvidenceKind::crl, scoped_crl(intermediate.get(), intermediate_key.get(), 30, {},
        "20261001000000Z", "20271201000000Z", {}, {}, 0x1fc)});
    require(one(inspect(add_dss(original, 9, scoped_items))).pades.lt == PdfPadesEvidenceStatus::verified,
            "Authenticated complementary reason scopes may establish complete good status");

    const auto delegate_key = key();
    const auto delegate = certificate("Local indirect CRL issuer", delegate_key.get(), 34, root, root_key);
    const auto old_usage = own<X509_EXTENSION_free>(
        X509_delete_ext(delegate.get(), X509_get_ext_by_NID(delegate.get(), NID_key_usage, -1)));
    extension(delegate.get(), root, NID_key_usage, "critical,cRLSign");
    require(X509_sign(delegate.get(), root_key, EVP_sha256()) > 0, "Could not sign fixture delegated CRL certificate");
    const auto indirect_target = certificate("PAdES indirect CRL target", signer_key.get(), 33, intermediate.get(), intermediate_key.get());
    constexpr std::string_view dp_uri = "https://example.invalid/indirect.crl";
    add_indirect_distribution_point(indirect_target.get(), delegate.get(), dp_uri);
    require(X509_sign(indirect_target.get(), intermediate_key.get(), EVP_sha256()) > 0,
        "Could not certify fixture indirect CRL distribution point");
    const auto indirect_pdf = signed_pdf(indirect_target.get(), signer_key.get(), true, true, 2, tsa, tsa_key);
    auto indirect_items = evidence;
    indirect_items.insert(indirect_items.begin() + 2, {PdfDssEvidenceKind::certificate, der_encode<i2d_X509>(delegate.get())});
    indirect_items.back().bytes = scoped_crl(delegate.get(), delegate_key.get(), 20, {}, "20261001000000Z", "20271201000000Z",
        {{indirect_target.get(), CRL_REASON_KEY_COMPROMISE, X509_get_subject_name(root)}}, dp_uri);
    const auto distinct_issuer = inspect(add_dss(indirect_pdf, 9, indirect_items));
    require(one(distinct_issuer).pades.lt == PdfPadesEvidenceStatus::verified &&
            one(distinct_issuer).pades.signer_chains[0].chain[0].revocation_evidence.size() == 2,
            "A delegated CRL with the same serial from another issuer must not revoke the target");
    auto missing_delegate = indirect_items;
    missing_delegate.erase(missing_delegate.begin() + 2);
    require(one(inspect(add_dss(indirect_pdf, 9, missing_delegate))).pades.lt == PdfPadesEvidenceStatus::indeterminate,
            "An indirect CRL needs the authorized signer's certificate");
    indirect_items.back().bytes = scoped_crl(delegate.get(), delegate_key.get(), 21, {}, "20261001000000Z", "20271201000000Z",
        {{delegate.get(), CRL_REASON_KEY_COMPROMISE, X509_get_subject_name(intermediate.get())},
         {indirect_target.get(), CRL_REASON_KEY_COMPROMISE}}, dp_uri);
    require(one(inspect(add_dss(indirect_pdf, 9, indirect_items))).pades.lt == PdfPadesEvidenceStatus::invalid,
            "An indirect CRL entry must inherit the preceding certificateIssuer");
    indirect_items.back().bytes = scoped_crl(delegate.get(), delegate_key.get(), 22, {}, "20261001000000Z", "20271201000000Z",
        {}, "https://example.invalid/unrelated.crl");
    require(one(inspect(add_dss(indirect_pdf, 9, indirect_items))).pades.lt == PdfPadesEvidenceStatus::indeterminate,
            "A delegated CRL with a different issuing distribution point must not establish good status");

    const auto unstamped = signed_pdf(signer.get(), signer_key.get(), true, true, 1);
    auto vri = vri_timestamp(unstamped, tsa, tsa_key);
    const auto legacy_time = inspect(add_dss(unstamped, 9, evidence, &vri));
    const auto& with_vri = one(legacy_time);
    require(with_vri.vri_key == vri.key && with_vri.timestamps.size() == 1 &&
            with_vri.timestamps[0].kind == PdfTimestampKind::vri_signature_value &&
            with_vri.timestamps[0].integrity == PdfSignatureIntegrity::verified && with_vri.timestamps[0].signer_index == 0 &&
            with_vri.timestamps[0].historical_time_trusted && with_vri.timestamps[0].dss_evidence &&
            legacy_time.dss_evidence[*with_vri.timestamps[0].dss_evidence].kind == PdfDssEvidenceKind::vri_timestamp &&
            with_vri.doc_mdp_status == PdfDocMdpStatus::allowed && with_vri.pades.lt == PdfPadesEvidenceStatus::indeterminate,
            "VRI/TS should prove the CMS signature value without asserting baseline LT by itself");
    vri.has_tu = true;
    require(one(inspect(add_dss(unstamped, 9, evidence, &vri))).timestamps[0].integrity == PdfSignatureIntegrity::invalid,
            "A VRI containing TS and TU at the same time must not supply a valid time");
    auto wrong_vri = vri_timestamp(unstamped, tsa, tsa_key, true);
    const auto wrong_timestamp = inspect(add_dss(unstamped, 9, evidence, &wrong_vri));
    require(one(wrong_timestamp).integrity == PdfSignatureIntegrity::verified &&
            one(wrong_timestamp).timestamps[0].integrity == PdfSignatureIntegrity::invalid,
            "A wrong VRI timestamp imprint must not invalidate the independently verified CMS");
    wrong_vri.key[0] = wrong_vri.key[0] == '0' ? '1' : '0';
    const auto unrelated_timestamp = inspect(add_dss(unstamped, 9, evidence, &wrong_vri));
    require(one(unrelated_timestamp).timestamps.empty() &&
            std::ranges::any_of(unrelated_timestamp.dss_evidence, [](const auto& artifact) {
                return artifact.kind == PdfDssEvidenceKind::vri_timestamp && artifact.timestamp_locations.size() == 1;
            }), "A VRI under an unrelated lookup key should remain in the DSS inventory");

    auto bounded = options;
    bounded.max_dss_stream_bytes = 64;
    const auto limited = validate_pdf_signatures(document(protracted.bytes), bounded);
    require(!limited.dss_inventory_complete && one(limited).pades.lt == PdfPadesEvidenceStatus::indeterminate,
            "A bounded DSS inventory cannot authorize a long-term signature");
}

void test_modification_policies(X509* signer, EVP_PKEY* key, const PdfSignatureOptions& options) {
    const auto fixture = [&](const FixturePolicies& policies, int permission = 2) {
        return signed_pdf(signer, key, false, true, permission, nullptr, nullptr, false, policies);
    };
    const auto inspect = [&](const Fixture& pdf) { return validate_pdf_signatures(document(pdf.bytes), options); };
    const auto fill = [](const Fixture& pdf, std::string_view value) {
        return append_objects(pdf, {{8, "<< /Type /Annot /Subtype /Widget /Rect [30 30 90 90] /P 3 0 R /FT /Tx /T (Text) /V (" +
            std::string(value) + ") >>"}}, 9);
    };
    const auto include = fixture({.transform = "<< /Action /Include /Fields [(Text)] /V /1.2 >>"});
    const auto filled = fill(include, "Filled");
    const auto checked = inspect(filled);
    const auto& signed_form = one(checked);
    require(signed_form.integrity == PdfSignatureIntegrity::verified && signed_form.doc_mdp_status == PdfDocMdpStatus::allowed &&
        signed_form.field_mdp_status == PdfFieldMdpStatus::forbidden && signed_form.field_mdp_policy &&
        signed_form.field_mdp_policy->action == PdfFieldMdpAction::include &&
        signed_form.field_mdp_revisions.size() == 1 && signed_form.field_mdp_revisions[0].changes.size() == 1 &&
        signed_form.field_mdp_revisions[0].changes[0].field_name == "Text" &&
        signed_form.field_mdp_revisions[0].changes[0].kind == PdfFieldMdpChangeKind::modified,
        "A fill allowed by DocMDP should still violate the signed FieldMDP lock");
    const auto reverted = inspect(fill(filled, "Blank"));
    require(one(reverted).field_mdp_status == PdfFieldMdpStatus::forbidden && one(reverted).field_mdp_revisions.size() == 2,
        "Reverting a locked field must retain the earlier violation");

    const auto exclude = fixture({.transform = "<< /Action /Exclude /Fields [(Text)] >>"});
    require(one(inspect(fill(exclude, "Allowed"))).field_mdp_status == PdfFieldMdpStatus::allowed,
        "A field excluded from the lock should remain editable");
    const auto lock_only = fixture({.lock = "<< /Type /SigFieldLock /Action /All >>", .certify = false});
    const auto locked = inspect(fill(lock_only, "Changed"));
    require(one(locked).doc_mdp_status == PdfDocMdpStatus::not_applicable &&
            one(locked).field_mdp_status == PdfFieldMdpStatus::forbidden && one(locked).field_mdp_policy &&
            one(locked).field_mdp_policy->source == PdfFieldMdpSource::signature_field_lock,
        "A signed field lock should be assessed on an approval signature without DocMDP");
    const auto conflict = fixture({.transform = "<< /Action /All >>", .lock = "<< /Action /Include /Fields [(Text)] >>"});
    require(one(inspect(fill(conflict, "Ambiguous"))).field_mdp_status == PdfFieldMdpStatus::indeterminate,
        "Conflicting authenticated FieldMDP declarations should be indeterminate");

    const auto nested = fixture({.transform = "<< /Action /Include /Fields [(Group)] >>", .nested_field = true});
    const auto inherited = inspect(append_objects(nested, {{9, "<< /T (Group) /FT /Tx /V (Inherited) /Kids [8 0 R] >>"}}, 10));
    require(one(inherited).field_mdp_status == PdfFieldMdpStatus::forbidden &&
            one(inherited).field_mdp_revisions[0].changes[0].field_name == "Group.Text",
        "A group lock should cover inherited values of its descendant fields");
    const auto renamed = inspect(append_objects(include, {
        {8, "<< /Type /Annot /Subtype /Widget /Rect [30 30 90 90] /P 3 0 R /FT /Tx /T (Renamed) /V (Blank) >>"}}, 9));
    require(one(renamed).field_mdp_status == PdfFieldMdpStatus::forbidden &&
            one(renamed).field_mdp_revisions[0].changes[0].kind == PdfFieldMdpChangeKind::removed,
        "Renaming a locked field should be recorded as removal of its original name");
    const auto appearance = fixture({.transform = "<< /Action /Include /Fields [(Text)] >>", .field_appearance = true});
    const auto appearance_changed = inspect(append_objects(appearance, {
        {9, "<< /Type /XObject /Subtype /Form /BBox [0 0 60 60] /Resources << >> /Length 4 >>\nstream\nq q\nendstream"}}, 10));
    require(one(appearance_changed).field_mdp_status == PdfFieldMdpStatus::forbidden &&
            one(appearance_changed).field_mdp_revisions[0].changes[0].field_name == "Text",
        "Changing just the locked widget appearance stream should violate FieldMDP");

    const auto spawn = [](const Fixture& pdf, std::string_view content, std::string_view marker = "/Invoice") {
        return append_objects(pdf, {
            {2, "<< /Type /Pages /Count 2 /Kids [11 0 R 3 0 R] >>"},
            {11, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Contents 12 0 R /TemplateInstantiated " +
                std::string(marker) + " >>"},
            {12, "<< /Length 4 >>\nstream\n" + std::string(content) + "\nendstream"}}, 13);
    };
    const auto model = fixture({.page_template = true});
    const auto copied = inspect(spawn(model, "q Q"));
    const auto& checked_copy = one(copied);
    if (!checked_copy.doc_mdp_revisions.empty() && checked_copy.doc_mdp_status != PdfDocMdpStatus::allowed) {
        for (const auto& diagnostic : checked_copy.doc_mdp_revisions[0].diagnostics) std::cerr << diagnostic << '\n';
    }
    require(checked_copy.doc_mdp_status == PdfDocMdpStatus::allowed && checked_copy.doc_mdp_revisions.size() == 1 &&
            checked_copy.doc_mdp_revisions[0].template_instances.size() == 1 &&
            checked_copy.doc_mdp_revisions[0].template_instances[0].name == "Invoice" &&
            checked_copy.doc_mdp_revisions[0].template_instances[0].template_page == PdfObjectRef{9, 0} &&
            checked_copy.doc_mdp_revisions[0].template_instances[0].created_page == PdfObjectRef{11, 0},
        "P=2 should allow insertion of a copy of a signed template, including its copied content stream");
    require(one(inspect(spawn(fixture({.page_template = true}, 3), "q Q"))).doc_mdp_status == PdfDocMdpStatus::allowed,
        "P=3 should also allow a verified model instance");
    require(one(inspect(spawn(fixture({.page_template = true}, 1), "q Q"))).doc_mdp_status == PdfDocMdpStatus::forbidden,
        "P=1 should forbid insertion of a template page");
    require(one(inspect(spawn(model, "q q"))).doc_mdp_status == PdfDocMdpStatus::forbidden &&
            one(inspect(spawn(model, "q Q", "/Unknown"))).doc_mdp_status == PdfDocMdpStatus::forbidden,
        "A marker alone must not authorize foreign content or an unknown signed template");
    const auto altered_model = append_objects(model, {{10, "<< /Length 4 >>\nstream\nq q\nendstream"}}, 11);
    const auto copied_alteration = inspect(spawn(altered_model, "q q"));
    require(one(copied_alteration).doc_mdp_revisions.size() == 2 &&
            one(copied_alteration).doc_mdp_revisions[1].status == PdfDocMdpStatus::forbidden,
        "An inserted page should be compared with the signed template, even if that template was subsequently modified");

    const auto model_with_fields = fixture({.page_template = true, .template_widget = true});
    const auto widget_page = append_objects(model_with_fields, {
        {2, "<< /Type /Pages /Count 2 /Kids [12 0 R 3 0 R] >>"},
        {5, "<< /Fields [6 0 R 8 0 R 15 0 R] /SigFlags 3 >>"},
        {12, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Contents 10 0 R /Annots [13 0 R] /TemplateInstantiated /Invoice >>"},
        {13, "<< /Type /Annot /Subtype /Widget /Rect [20 20 90 40] /FT /Tx /T (Amount) /V (Zero) /P 12 0 R /Parent 14 0 R >>"},
        {14, "<< /T (Invoice) /Parent 15 0 R /Kids [13 0 R] >>"},
        {15, "<< /T (P0) /Kids [14 0 R] >>"}}, 16);
    const auto checked_widget = inspect(widget_page);
    if (one(checked_widget).doc_mdp_status != PdfDocMdpStatus::allowed) {
        for (const auto& revision : one(checked_widget).doc_mdp_revisions) {
            for (const auto& diagnostic : revision.diagnostics) std::cerr << diagnostic << '\n';
        }
    }
    require(one(checked_widget).doc_mdp_status == PdfDocMdpStatus::allowed,
        "A verified template may copy its widget into a fresh, renamed field hierarchy");
}

#ifdef CYDOCLAB_EIDAS_ENABLED
#include "eidas_fixture.hpp"
#endif

void test_signatures() {
    const auto root_key = key();
    const auto root = certificate("CyDocLab Test CA", root_key.get(), 1);
    const auto other_key = key();
    const auto other = certificate("CyDocLab Unrelated CA", other_key.get(), 2);
    const auto signer_key = key();
    const auto signer = certificate("CyDocLab Test Signer", signer_key.get(), 3, root.get(), root_key.get());
    const PemFiles files;
    write_certificate(files.root, root.get());
    write_certificate(files.wrong, other.get());
    write_crl(files.crl, root.get(), root_key.get(), signer.get());

    const auto original = signed_pdf(signer.get(), signer_key.get());
    const auto input = document(original.bytes);
    const auto at = std::chrono::sys_days(std::chrono::year(2026) / 11 / 22);
    PdfSignatureOptions options;
    options.validation_time = at;
    options.trusted_pem_files = {files.root};
    const auto valid = validate_pdf_signatures(input, options);
    const auto& current = one(valid);
    if (current.integrity != PdfSignatureIntegrity::verified) {
        for (const auto& diagnostic : current.diagnostics) std::cerr << diagnostic << '\n';
    }
    require(valid.sha256 == input.digest() && valid.revision_history_complete && valid.signature_inventory_complete,
            "Expected a complete inventory of the signed PDF and its revision");
    require(current.integrity == PdfSignatureIntegrity::verified && current.coverage == PdfSignatureCoverage::whole_file &&
            current.bytes_after_signature == 0 && current.signed_revision == 0,
            "Expected a byte-bound signature on the complete PDF");
    require(current.referenced_by_latest_field && current.field_name == "Approval" && current.declared_doc_mdp_permission == 2,
            "Expected the original signature field and declared DocMDP permission");
    require(current.doc_mdp_status == PdfDocMdpStatus::allowed && current.doc_mdp_revisions.empty(),
            "Expected the certification signature to bind DocMDP on the signed revision");
    require(current.signers.size() == 1 && current.signers[0].trust == PdfCertificateTrust::trusted &&
            current.signers[0].validity == PdfCertificateValidity::valid && current.signers[0].sha256.size() == 64 &&
            current.signers[0].signing_key_usage == true && current.signers[0].revocation == PdfCertificateRevocation::not_checked,
            "Expected a verifiable signer and certificate chain");

    auto unconfigured = options;
    unconfigured.trusted_pem_files.clear();
    const auto no_trust = validate_pdf_signatures(input, unconfigured);
    require(one(no_trust).integrity == PdfSignatureIntegrity::verified &&
            one(no_trust).signers[0].trust == PdfCertificateTrust::not_checked, "Integrity should remain independent from configured trust");
    auto unrelated = options;
    unrelated.trusted_pem_files = {files.wrong};
    const auto wrong_chain = validate_pdf_signatures(input, unrelated);
    require(one(wrong_chain).integrity == PdfSignatureIntegrity::verified &&
            one(wrong_chain).signers[0].trust == PdfCertificateTrust::untrusted, "An unrelated root must not establish signer trust");
    auto expired = options;
    expired.validation_time = std::chrono::sys_days(std::chrono::year(2032) / 1 / 1);
    const auto later = validate_pdf_signatures(input, expired);
    require(one(later).signers[0].validity == PdfCertificateValidity::expired &&
            one(later).signers[0].trust == PdfCertificateTrust::untrusted, "Expected certificate expiry at the supplied date");
    auto revocation = options;
    revocation.crl_pem_files = {files.crl};
    const auto revoked = validate_pdf_signatures(input, revocation);
    require(one(revoked).signers[0].trust == PdfCertificateTrust::trusted &&
            one(revoked).signers[0].revocation == PdfCertificateRevocation::revoked, "Expected local CRL revocation of the signing certificate");

    auto edited = original.bytes;
    edited.replace(edited.find("(Before)"), 8, "(Edited)");
    require(one(validate_pdf_signatures(document(edited), options)).integrity == PdfSignatureIntegrity::invalid,
            "Changing a signed object must fail detached CMS verification");
    auto broken_range = original.bytes;
    const auto range = broken_range.find("/ByteRange [0 ");
    broken_range.replace(range + std::string_view("/ByteRange [0 ").size(), 10, "0000000000");
    const auto invalid_range = validate_pdf_signatures(document(broken_range), options);
    require(one(invalid_range).coverage == PdfSignatureCoverage::invalid_byte_range && one(invalid_range).signers.empty(),
            "An invalid ByteRange must not be submitted to certificate or CMS validation");
    const auto updated = validate_pdf_signatures(document(append_revision(original, false)), options);
    const auto& older = one(updated);
    require(older.integrity == PdfSignatureIntegrity::verified && older.coverage == PdfSignatureCoverage::signed_revision &&
            older.signed_revision == 0 && older.bytes_after_signature > 0 && older.subsequent_revisions == std::vector<std::size_t>{1} &&
            updated.revisions[1].replaced == std::vector<PdfObjectRef>{{4, 0}}, "Expected the signed revision and the later page object replacement");
    if (older.doc_mdp_status != PdfDocMdpStatus::forbidden) {
        for (const auto& revision : older.doc_mdp_revisions) {
            for (const auto& diagnostic : revision.diagnostics) std::cerr << diagnostic << '\n';
        }
    }
    require(older.doc_mdp_status == PdfDocMdpStatus::forbidden && older.doc_mdp_revisions.size() == 1 &&
            older.doc_mdp_revisions.front().objects == std::vector<PdfObjectRef>{{4, 0}},
            "Expected DocMDP to forbid the replaced page content");
    const auto removed = validate_pdf_signatures(document(append_revision(original, true)), options);
    require(one(removed).integrity == PdfSignatureIntegrity::verified && !one(removed).present_in_latest_xref &&
            !one(removed).referenced_by_latest_field && one(removed).signed_revision == 0,
            "Expected to discover the original signature after its removal from the latest revision");
    const auto appended_bytes = validate_pdf_signatures(document(original.bytes + "\nAdditional fixture bytes\n"), options);
    require(one(appended_bytes).integrity == PdfSignatureIntegrity::verified && !appended_bytes.revision_history_complete &&
            one(appended_bytes).bytes_after_signature > 0 && one(appended_bytes).subsequent_revisions.empty(),
            "Extra bytes should remain visible even without a later recognized revision");

    const auto cades = signed_pdf(signer.get(), signer_key.get(), true);
    require(one(validate_pdf_signatures(document(cades.bytes), options)).integrity == PdfSignatureIntegrity::verified,
            "Expected valid CAdES certificate binding");
    const auto missing_binding = signed_pdf(signer.get(), signer_key.get(), true, false);
    require(one(validate_pdf_signatures(document(missing_binding.bytes), options)).integrity == PdfSignatureIntegrity::invalid,
            "A declared CAdES signature needs its signing-certificate attribute");

    auto limited = options;
    limited.max_cms_bytes = 16;
    require(one(validate_pdf_signatures(input, limited)).integrity == PdfSignatureIntegrity::unavailable,
            "Expected a bounded CMS result when the signature data budget is exceeded");

    const auto form_update = [](const Fixture& fixture) {
        return append_objects(fixture, {{8, "<< /Type /Annot /Subtype /Widget /Rect [30 30 90 90] /P 3 0 R /FT /Tx /T (Text) /V (Filled) >>"}}, 9);
    };
    const auto annotation_update = [](const Fixture& fixture) {
        return append_objects(fixture, {
            {3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Contents 4 0 R /Annots [6 0 R 8 0 R 9 0 R] >>"},
            {9, "<< /Type /Annot /Subtype /Text /Rect [10 10 20 20] /Contents (Review note) /P 3 0 R >>"}}, 10);
    };
    const auto no_changes = signed_pdf(signer.get(), signer_key.get(), false, true, 1);
    const auto annotate = signed_pdf(signer.get(), signer_key.get(), false, true, 3);
    require(one(validate_pdf_signatures(document(form_update(no_changes).bytes), options)).doc_mdp_status == PdfDocMdpStatus::forbidden,
            "P=1 should forbid a form value change");
    require(one(validate_pdf_signatures(document(form_update(original).bytes), options)).doc_mdp_status == PdfDocMdpStatus::allowed,
            "P=2 should allow a supported form value change");
    const auto approval_update = [&](const Fixture& fixture) {
        auto approval = append_objects(fixture, {
            {3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Contents 4 0 R /Annots [6 0 R 8 0 R 9 0 R] >>"},
            {5, "<< /Fields [6 0 R 8 0 R 9 0 R] /SigFlags 3 >>"},
            {9, "<< /Type /Annot /Subtype /Widget /Rect [10 10 90 40] /P 3 0 R /FT /Sig /T (Second approval) /V 10 0 R >>"},
            {10, "<< /Type /Sig /Filter /Adobe.PPKLite /SubFilter /adbe.pkcs7.detached" + placeholder + " >>"}}, 11);
        fill_signature(approval, approval.bytes.find("10 0 obj\n", fixture.bytes.size()), [&](const std::string& content) {
            const auto input = own<BIO_free>(BIO_new_mem_buf(content.data(), static_cast<int>(content.size())));
            const auto cms = own<CMS_ContentInfo_free>(
                CMS_sign(signer.get(), signer_key.get(), nullptr, input.get(), CMS_BINARY | CMS_DETACHED));
            require(static_cast<bool>(cms), "Could not generate an additional approval signature");
            return der_encode<i2d_CMS_ContentInfo>(cms.get());
        });
        return approval;
    };
    const auto approval_p2 = validate_pdf_signatures(document(approval_update(original).bytes), options);
    const auto approval_p1 = validate_pdf_signatures(document(approval_update(no_changes).bytes), options);
    require(approval_p2.signatures.size() == 2 && approval_p2.signatures[1].integrity == PdfSignatureIntegrity::verified &&
            approval_p2.signatures[0].doc_mdp_status == PdfDocMdpStatus::allowed &&
            approval_p1.signatures[0].doc_mdp_status == PdfDocMdpStatus::forbidden,
            "An additional approval signature should be authorized at P=2 and forbidden at P=1");
    require(one(validate_pdf_signatures(document(annotation_update(original).bytes), options)).doc_mdp_status == PdfDocMdpStatus::forbidden,
            "P=2 should forbid a conventional annotation addition");
    require(one(validate_pdf_signatures(document(annotation_update(annotate).bytes), options)).doc_mdp_status == PdfDocMdpStatus::allowed,
            "P=3 should allow a conventional annotation addition");
    const auto dss = append_objects(no_changes, {
        {1, "<< /Type /Catalog /Pages 2 0 R /AcroForm 5 0 R /Perms << /DocMDP 7 0 R >> /DSS 9 0 R >>"},
        {9, "<< /Type /DSS /Certs [10 0 R] >>"}, {10, "<< /Length 4 >>\nstream\ntest\nendstream"}}, 11);
    require(one(validate_pdf_signatures(document(dss.bytes), options)).doc_mdp_status == PdfDocMdpStatus::allowed,
            "A DSS-only appended revision should be allowed at P=1");
    const auto unknown = append_objects(original, {{9, "<< /Other (Unclassified) >>"}}, 10);
    require(one(validate_pdf_signatures(document(unknown.bytes), options)).doc_mdp_status == PdfDocMdpStatus::indeterminate,
            "An unsupported change should keep the policy decision indeterminate");
    auto revision_budget = options;
    revision_budget.max_doc_mdp_nodes = 1;
    require(one(validate_pdf_signatures(document(form_update(original).bytes), revision_budget)).doc_mdp_status == PdfDocMdpStatus::indeterminate,
            "Exceeding the DocMDP walk budget must never produce an allowed decision");

    const auto tsa_key = key();
    const auto tsa = certificate("CyDocLab Fixture TSA", tsa_key.get(), 4, root.get(), root_key.get(), true);
    const auto timestamped = [&](X509* authority, EVP_PKEY* authority_key) {
        auto stamped = append_objects(no_changes, {
            {3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Contents 4 0 R /Annots [6 0 R 8 0 R 9 0 R] >>"},
            {5, "<< /Fields [6 0 R 8 0 R 9 0 R] /SigFlags 3 >>"},
            {9, "<< /Type /Annot /Subtype /Widget /Rect [0 0 0 0] /P 3 0 R /FT /Sig /T (Timestamp) /V 10 0 R >>"},
            {10, "<< /Type /DocTimeStamp /Filter /Adobe.PPKLite /SubFilter /ETSI.RFC3161" + placeholder + " >>"}}, 11);
        fill_signature(stamped, stamped.bytes.find("10 0 obj\n", no_changes.bytes.size()), [&](const std::string& content) {
            return timestamp_token(content, authority, authority_key);
        });
        return stamped;
    };
    const auto stamped = timestamped(tsa.get(), tsa_key.get());
    const auto valid_stamp = validate_pdf_signatures(document(stamped.bytes), options);
    require(valid_stamp.signatures.size() == 2 && valid_stamp.signatures[1].timestamps.size() == 1,
            "Expected a document timestamp in the later PDF revision");
    const auto& stamp = valid_stamp.signatures[1].timestamps.front();
    for (const auto& text : stamp.diagnostics) std::cerr << text << '\n';
    require(stamp.integrity == PdfSignatureIntegrity::verified && stamp.kind == PdfTimestampKind::document &&
            stamp.policy_oid == "1.2.3.4" && stamp.generalized_time == "20261009080522.123Z" &&
            stamp.certificate && stamp.certificate->trust == PdfCertificateTrust::trusted &&
            valid_stamp.signatures[0].doc_mdp_status == PdfDocMdpStatus::allowed,
            "Expected a trusted timestamp and the timestamp-only DocMDP exception at P=1");
    const auto wrong_tsa = timestamped(signer.get(), signer_key.get());
    require(validate_pdf_signatures(document(wrong_tsa.bytes), options).signatures[1].integrity == PdfSignatureIntegrity::invalid,
            "A regular signing certificate must fail the RFC 3161 TSA certificate purpose check");
    const auto untrusted_stamp = validate_pdf_signatures(document(stamped.bytes), unrelated);
    require(untrusted_stamp.signatures[1].integrity == PdfSignatureIntegrity::verified &&
            untrusted_stamp.signatures[1].timestamps.front().certificate->trust == PdfCertificateTrust::untrusted,
            "Timestamp integrity must remain independent of TSA chain trust");
    auto altered_stamp = stamped.bytes;
    altered_stamp.replace(altered_stamp.find("(Before)"), 8, "(Edited)");
    require(validate_pdf_signatures(document(altered_stamp), options).signatures[1].integrity == PdfSignatureIntegrity::invalid,
            "Changing the timestamped PDF data must fail the timestamp imprint");

    for (const auto bad_imprint : {false, true}) {
        const auto embedded_stamp = signed_pdf(signer.get(), signer_key.get(), true, true, 2, tsa.get(), tsa_key.get(), bad_imprint);
        const auto checked = validate_pdf_signatures(document(embedded_stamp.bytes), options);
        const auto& signature = one(checked);
        require(signature.integrity == PdfSignatureIntegrity::verified && signature.timestamps.size() == 1 &&
                signature.timestamps[0].kind == PdfTimestampKind::signature_value && signature.timestamps[0].signer_index == 0 &&
                signature.timestamps[0].integrity == (bad_imprint ? PdfSignatureIntegrity::invalid : PdfSignatureIntegrity::verified),
                "An embedded timestamp must cover its CMS signature value independently of the parent signature");
    }
    test_modification_policies(signer.get(), signer_key.get(), options);
    test_pades(root.get(), root_key.get(), other.get(), other_key.get(), tsa.get(), tsa_key.get(), options);
}

} // namespace

int main() {
    try {
        test_signatures();
#ifdef CYDOCLAB_EIDAS_ENABLED
        test_eidas();
        test_eidas_archive();
#endif
#ifdef CYDOCLAB_EIDAS_SYNC_ENABLED
        test_eidas_sync();
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
        test_eidas_asic();
#endif
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

#include <cydoclab/pdf_signatures.hpp>

#include <algorithm>
#include <map>
#include <tuple>
#include <utility>

#include <openssl/crypto.h>
#include <qpdf/QPDFAcroFormDocumentHelper.hh>
#include <qpdf/QPDFExc.hh>

#include "pdf_detail.hpp"
#include "pdf_dss.hpp"
#include "pdf_doc_mdp.hpp"
#include "pdf_pades.hpp"
#include "pdf_signature_crypto.hpp"
#ifdef CYDOCLAB_EIDAS_ENABLED
#include "pdf_eidas.hpp"
#endif

namespace cydoclab {
namespace {

using Bytes = std::span<const std::uint8_t>;
using SignatureKey = std::tuple<int, int, int, std::int64_t, int, std::int64_t>;

struct Candidate {
    struct Observation {
        std::size_t revision;
        std::optional<int> doc_mdp;
        bool declares_doc_mdp;
    };

    PdfSignatureValidation result;
    std::optional<std::uint64_t> contents_offset;
    std::vector<Observation> observations;
};

bool pdf_space(std::uint8_t value) {
    return value == 0 || value == '\t' || value == '\n' || value == '\f' || value == '\r' || value == ' ';
}

bool looks_like_signature(QPDFObjectHandle dictionary) {
    if (!dictionary.isDictionary()) {
        return false;
    }
    auto type = dictionary.getKey("/Type");
    return type.isNameAndEquals("/Sig") || type.isNameAndEquals("/DocTimeStamp") ||
        (dictionary.hasKey("/ByteRange") && dictionary.hasKey("/Contents"));
}

std::vector<std::uint64_t> read_byte_range(QPDFObjectHandle dictionary) {
    auto range = dictionary.getKey("/ByteRange");
    if (!range.isArray() || range.isIndirect() || range.getArrayNItems() > 32) {
        return {};
    }
    std::vector<std::uint64_t> result;
    for (int index = 0; index < range.getArrayNItems(); ++index) {
        auto value = range.getArrayItem(index);
        if (!value.isInteger() || value.isIndirect() || value.getIntValue() < 0) {
            return {};
        }
        result.push_back(static_cast<std::uint64_t>(value.getIntValue()));
    }
    return result;
}

std::optional<int> doc_mdp(QPDFObjectHandle dictionary, bool& declared) {
    auto references = dictionary.getKey("/Reference");
    if (!references.isArray()) {
        return std::nullopt;
    }
    for (int index = 0; index < references.getArrayNItems(); ++index) {
        auto reference = references.getArrayItem(index);
        if (!reference.isDictionary() || !reference.getKey("/TransformMethod").isNameAndEquals("/DocMDP")) {
            continue;
        }
        declared = true;
        auto params = reference.getKey("/TransformParams");
        if (params.isDictionary()) {
            auto permission = params.getKey("/P");
            if (permission.isNull()) {
                return 2; // ISO 32000 default when the DocMDP permission is omitted.
            }
            if (permission.isInteger() && permission.getIntValue() >= 1 && permission.getIntValue() <= 3) {
                return static_cast<int>(permission.getIntValue());
            }
        }
        break;
    }
    return std::nullopt;
}

void collect_candidates(QPDF& pdf, const PdfSignatureOptions& options, PdfSignatureReport& report,
                        std::map<SignatureKey, Candidate>& candidates, bool latest,
                        std::optional<std::size_t> revision) {
    const auto entries = pdf.getXRefTable();
    if (entries.size() > options.pdf.max_objects) {
        throw Error(ErrorCode::limit, "PDF signature inventory exceeds the configured object limit");
    }
    std::map<QPDFObjGen, std::string> fields;
    for (auto& field : QPDFAcroFormDocumentHelper(pdf).getFormFields()) {
        if (field.getFieldType() == "/Sig") {
            auto value = field.getValue();
            if (looks_like_signature(value)) {
                const auto id = value.isIndirect() ? value.getObjGen() : field.getObjectHandle().getObjGen();
                fields.try_emplace(id, field.getFullyQualifiedName());
            }
        }
    }
    for (const auto& [id, entry] : entries) {
        const auto type = entry.getType();
        if (type != 1 && type != 2) {
            continue;
        }
        auto object = pdf.getObject(id);
        if (!object.isDictionary()) {
            continue;
        }
        auto dictionary = object;
        const auto field = fields.find(id);
        if (!looks_like_signature(dictionary)) {
            dictionary = object.getKey("/V");
            if (dictionary.isIndirect() || !looks_like_signature(dictionary)) {
                continue;
            }
        }

        const auto parsed = dictionary.getParsedOffset();
        const SignatureKey key{id.getObj(), id.getGen(), type,
                               type == 1 ? entry.getOffset() : entry.getObjStreamNumber(),
                               type == 2 ? entry.getObjStreamIndex() : 0, parsed};
        auto found = candidates.find(key);
        if (found == candidates.end()) {
            if (candidates.size() >= options.max_signatures) {
                report.signature_inventory_complete = false;
                constexpr std::string_view warning = "PDF signature inventory exceeded the configured signature limit";
                if (std::ranges::find(report.warnings, warning) == report.warnings.end()) {
                    report.warnings.emplace_back(warning);
                }
                continue;
            }
            Candidate candidate;
            candidate.result.object = {id.getObj(), id.getGen()};
            if (type == 1 && parsed >= 0) {
                candidate.result.dictionary_offset = static_cast<std::uint64_t>(parsed);
            }
            auto subfilter = dictionary.getKey("/SubFilter");
            if (subfilter.isName() && !subfilter.isIndirect()) {
                candidate.result.subfilter = subfilter.getName();
            }
            candidate.result.byte_range = read_byte_range(dictionary);
            bool declares_doc_mdp = false;
            candidate.result.declared_doc_mdp_permission = doc_mdp(dictionary, declares_doc_mdp);
            if (declares_doc_mdp) candidate.result.doc_mdp_status = PdfDocMdpStatus::indeterminate;
            auto references = dictionary.getKey("/Reference");
            for (int index = 0; references.isArray() && index < references.getArrayNItems(); ++index) {
                auto method = references.getArrayItem(index).getKeyIfDict("/TransformMethod");
                if (method.isNameAndEquals("/FieldMDP")) {
                    candidate.result.field_mdp_status = PdfFieldMdpStatus::indeterminate;
                    break;
                }
            }
            auto contents = dictionary.getKey("/Contents");
            if (type == 1 && contents.isString() && !contents.isIndirect() && contents.getParsedOffset() >= 0) {
                candidate.contents_offset = static_cast<std::uint64_t>(contents.getParsedOffset());
            }
            found = candidates.emplace(key, std::move(candidate)).first;
        }
        found->second.result.present_in_latest_xref |= latest;
        if (field != fields.end()) {
            found->second.result.referenced_by_latest_field |= latest;
            if (found->second.result.field_name.empty()) {
                found->second.result.field_name = field->second;
            }
        }
        if (revision) {
            bool declares_doc_mdp = false;
            const auto permission = doc_mdp(dictionary, declares_doc_mdp);
            found->second.observations.push_back({*revision, permission, declares_doc_mdp});
        }
    }
}

struct SignedRegion { std::size_t before; std::size_t after; std::size_t end; };

std::optional<SignedRegion> signed_region(const Candidate& candidate, Bytes bytes) {
    const auto& range = candidate.result.byte_range;
    if (range.size() != 4 || range[0] != 0 || range[1] == 0 || range[1] >= range[2] || range[2] > bytes.size() ||
        range[3] == 0 || range[3] > bytes.size() - range[2] || candidate.contents_offset != range[1] ||
        range[2] - range[1] < 3 || bytes[static_cast<std::size_t>(range[1])] != '<' ||
        bytes[static_cast<std::size_t>(range[2] - 1)] != '>') {
        return std::nullopt;
    }
    return SignedRegion{static_cast<std::size_t>(range[1]), static_cast<std::size_t>(range[2]),
                        static_cast<std::size_t>(range[2] + range[3])};
}

int hex_digit(std::uint8_t byte) {
    if (byte >= '0' && byte <= '9') return byte - '0';
    if (byte >= 'a' && byte <= 'f') return byte - 'a' + 10;
    if (byte >= 'A' && byte <= 'F') return byte - 'A' + 10;
    return -1;
}

std::vector<std::uint8_t> decode_contents(Bytes source, std::size_t limit) {
    std::vector<std::uint8_t> result;
    result.reserve(std::min(source.size() / 2, limit));
    int high = -1;
    for (const auto byte : source) {
        if (pdf_space(byte)) {
            continue;
        }
        const auto digit = hex_digit(byte);
        if (digit < 0) {
            throw Error(ErrorCode::malformed, "Signature Contents contain a non-hexadecimal byte");
        }
        if (high < 0) {
            high = digit;
        } else {
            if (result.size() >= limit) {
                throw Error(ErrorCode::limit, "PDF signature CMS data exceed the configured byte limit");
            }
            result.push_back(static_cast<std::uint8_t>(high * 16 + digit));
            high = -1;
        }
    }
    if (high >= 0 || result.empty()) {
        throw Error(ErrorCode::malformed, "Signature Contents do not contain full hexadecimal byte pairs");
    }
    return result;
}

bool matches_revision_end(Bytes bytes, std::size_t signed_end, std::size_t revision_end) {
    auto token_end = revision_end;
    while (token_end > 0 && pdf_space(bytes[token_end - 1])) {
        --token_end;
    }
    if (signed_end < token_end) {
        return false;
    }
    return signed_end <= revision_end ||
        std::ranges::all_of(bytes.subspan(revision_end, signed_end - revision_end), pdf_space);
}

void assign_coverage(Candidate& candidate, const PdfSignatureReport& report, Bytes bytes, SignedRegion region) {
    auto& result = candidate.result;
    result.signed_byte_end = region.end;
    result.bytes_after_signature = bytes.size() - region.end;
    for (auto observation = candidate.observations.rbegin(); observation != candidate.observations.rend(); ++observation) {
        const auto revision = observation->revision;
        if (matches_revision_end(bytes, region.end, static_cast<std::size_t>(report.revisions[revision].end_offset))) {
            result.signed_revision = revision;
            result.declared_doc_mdp_permission = observation->doc_mdp;
            result.doc_mdp_status = observation->declares_doc_mdp ? PdfDocMdpStatus::indeterminate : PdfDocMdpStatus::not_applicable;
            for (auto next = revision + 1; next < report.revisions.size(); ++next) {
                result.subsequent_revisions.push_back(next);
            }
            break;
        }
    }
    if (region.end == bytes.size() && result.present_in_latest_xref) {
        result.coverage = PdfSignatureCoverage::whole_file;
    } else if (result.signed_revision) {
        result.coverage = PdfSignatureCoverage::signed_revision;
    } else {
        result.diagnostics.emplace_back("The signed byte endpoint could not be linked to an observed PDF revision");
    }
}

} // namespace

PdfSignatureReport validate_pdf_signatures(const Document& document, const PdfSignatureOptions& options) {
    auto scan_options = options.pdf;
    scan_options.max_indicator_nodes = 0;
    auto structure = inspect_pdf(document, scan_options);
    PdfSignatureReport report;
    report.sha256 = document.digest();
    report.openssl_version = OpenSSL_version(OPENSSL_VERSION);
    report.validation_time = options.validation_time.value_or(std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
    report.revision_history_complete = structure.revision_history_complete;
    report.signature_inventory_complete = structure.revision_history_complete;
    report.revisions = std::move(structure.revisions);
    report.warnings = std::move(structure.warnings);

    const auto bytes = document.bytes();
    const std::string_view input(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::map<SignatureKey, Candidate> candidates;
    detail::PdfDssInventory dss(options, report);
    const auto read_dss = [&](QPDF& pdf, std::optional<std::size_t> revision, bool latest) {
        try {
            dss.read(pdf, revision, latest);
        } catch (const QPDFExc& error) {
            report.dss_inventory_complete = false;
            report.warnings.emplace_back(std::string("Unable to inventory DSS evidence in a PDF revision: ") + error.what());
        }
    };
    const auto latest_revision = !report.revisions.empty() && report.revisions.back().end_offset == input.size()
        ? std::optional(report.revisions.size() - 1) : std::nullopt;
    {
        QPDF pdf;
        try {
            detail::parse_pdf(pdf, input, options.pdf);
            collect_candidates(pdf, options, report, candidates, true, latest_revision);
            read_dss(pdf, latest_revision, true);
        } catch (const QPDFExc& error) {
            throw Error(error.getErrorCode() == qpdf_e_password ? ErrorCode::password : ErrorCode::malformed, error.what());
        }
    }
    for (std::size_t revision = 0; revision < report.revisions.size(); ++revision) {
        if (latest_revision == revision) {
            continue;
        }
        QPDF pdf;
        try {
            detail::parse_pdf(pdf, input.substr(0, static_cast<std::size_t>(report.revisions[revision].end_offset)), options.pdf);
            collect_candidates(pdf, options, report, candidates, false, revision);
            read_dss(pdf, revision, false);
        } catch (const QPDFExc& error) {
            report.signature_inventory_complete = false;
            report.dss_inventory_complete = false;
            report.warnings.emplace_back(std::string("Unable to inventory signatures in a historical PDF revision: ") + error.what());
        }
    }

    std::ranges::sort(report.dss_revisions);
    for (auto& record : report.dss_evidence) {
        std::ranges::sort(record.revisions);
        std::ranges::sort(record.dss_array_revisions);
    }
    std::optional<detail::PdfSignatureCrypto> crypto;
    std::optional<detail::PdfPadesBackend> pades;
    std::vector<detail::PadesSignatureMaterial> materials;
    if (!report.dss_evidence.empty() || !report.dss_revisions.empty()) {
        pades.emplace(report, dss.material());
    }
    const bool collect_material = pades.has_value() || options.eidas_trust != nullptr;
    if (collect_material) materials.reserve(candidates.size());
    for (auto& [key, candidate] : candidates) {
        auto& result = candidate.result;
        auto* material = collect_material ? &materials.emplace_back() : nullptr;
        const auto region = signed_region(candidate, bytes);
        if (!region) {
            result.coverage = PdfSignatureCoverage::invalid_byte_range;
            result.integrity = PdfSignatureIntegrity::invalid;
            result.diagnostics.emplace_back("ByteRange does not cover the signed prefix with one gap at the direct hexadecimal Contents string");
        } else {
            assign_coverage(candidate, report, bytes, *region);
            if (result.subfilter != "/adbe.pkcs7.detached" && result.subfilter != "/ETSI.CAdES.detached" &&
                result.subfilter != "/ETSI.RFC3161") {
                result.integrity = PdfSignatureIntegrity::unsupported;
                result.diagnostics.emplace_back("The PDF signature SubFilter is outside the supported detached CMS formats");
            } else if (region->before + (region->end - region->after) > options.max_signed_bytes) {
                result.diagnostics.emplace_back("Signed PDF data exceed the configured verification byte limit");
            } else {
                std::vector<std::uint8_t> der;
                try {
                    der = decode_contents(bytes.subspan(region->before + 1, region->after - region->before - 2), options.max_cms_bytes);
                } catch (const Error& error) {
                    if (error.code() == ErrorCode::malformed) {
                        result.integrity = PdfSignatureIntegrity::invalid;
                    }
                    result.diagnostics.emplace_back(error.what());
                }
                if (!der.empty()) {
                    if (!crypto) {
                        crypto.emplace(options, report.validation_time, pades ? pades->certificates() : nullptr,
                            detail::DssTimestampInputs{report.dss_evidence, dss.material()});
                    }
                    crypto->verify(der, bytes.first(region->before), bytes.subspan(region->after, region->end - region->after), result, material);
                }
            }
        }
        report.signatures.push_back(std::move(result));
    }
    if (pades) pades->assess(report, options, crypto ? crypto->trust_store() : nullptr, materials);
#ifdef CYDOCLAB_EIDAS_ENABLED
    if (options.eidas_trust) {
        detail::assess_pdf_eidas(report, *options.eidas_trust, materials, crypto ? crypto->supplemental_certificates() : nullptr);
    }
#endif
    detail::assess_pdf_doc_mdp(input, options, report);
    return report;
}

} // namespace cydoclab

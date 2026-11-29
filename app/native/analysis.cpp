#include "bridge.hpp"

#ifdef CYDOCLAB_UI_OCR
#include "model_hub.hpp"
#endif

#include <ostream>
#include <sstream>
#include <utility>

namespace app {
namespace {

thread_local std::string last_error;

struct Analysis {
    Payload data;
#ifdef CYDOCLAB_APP_PDFIUM
    std::optional<cydoclab::PdfBitmap> preview;
#endif
};

void quoted(std::ostream& out, std::string_view value) {
    out << '"';
    for (const unsigned char c : value) {
        if (c == '"' || c == '\\') out << '\\' << c;
        else if (c < 32) {
            constexpr std::string_view digits = "0123456789abcdef";
            out << "\\u00" << digits[c >> 4] << digits[c & 15];
        } else out << c;
    }
    out << '"';
}

std::string summarize(const Request& request, const Report& report) {
    using namespace cydoclab;
    std::ostringstream out;
    out << "{\"schemaVersion\":1,\"document\":";
    quoted(out, report.document.name());
    out << ",\"sha256\":";
    quoted(out, report.document.digest());
    out << ",\"bytes\":" << report.document.bytes().size() << ",\"mode\":";
    constexpr const char* mode_names[]{"pdf", "office", "ocr", "visual", "signatures", "archive", "metadata"};
    quoted(out, mode_names[request.mode]);
    out << ",\"result\":{";
    std::visit([&]<typename T>(const T& value) {
        if constexpr (std::is_same_v<T, PdfReport>) {
            out << "\"pages\":" << value.pages.size() << ",\"objects\":" << value.objects.size()
                << ",\"revisions\":" << value.revisions.size() << ",\"revisionHistoryComplete\":"
                << (value.revision_history_complete ? "true" : "false") << ",\"indicators\":[";
            bool comma = false;
            constexpr const char* kinds[]{"javascript", "launch", "uri", "external_file", "open_action", "additional_actions", "embedded_file"};
            for (const auto& item : value.indicators) {
                if (std::exchange(comma, true)) out << ',';
                out << "{\"kind\":";
                quoted(out, kinds[static_cast<int>(item.kind)]);
                out << ",\"path\":";
                quoted(out, item.path);
                out << ",\"target\":";
                quoted(out, item.target);
                if (item.object) out << ",\"object\":" << item.object->number << ",\"generation\":" << item.object->generation;
                out << '}';
            }
            out << ']';
        }
        else if constexpr (std::is_same_v<T, MetadataReport>) {
            out << "\"properties\":" << value.properties.size() << ",\"historyEvents\":" << value.history.size()
                << ",\"complete\":" << (value.complete ? "true" : "false");
            for (const auto& [key, text] : {std::pair{"title", &value.title}, std::pair{"author", &value.author},
                                            std::pair{"lastAuthor", &value.last_author}, std::pair{"creatorTool", &value.creator_tool},
                                            std::pair{"producer", &value.producer}, std::pair{"created", &value.created},
                                            std::pair{"modified", &value.modified}}) {
                out << ",\"" << key << "\":";
                quoted(out, *text);
            }
        }
#ifdef CYDOCLAB_UI_OFFICE
        else if constexpr (std::is_same_v<T, OfficeReport>) {
            out << "\"macros\":" << value.macros.size() << ",\"embeddedObjects\":" << value.embedded_objects.size()
                << ",\"externalReferences\":[";
            bool comma = false;
            for (const auto& item : value.external_references) {
                if (std::exchange(comma, true)) out << ',';
                out << "{\"target\":";
                quoted(out, item.target);
                out << ",\"part\":";
                quoted(out, item.location.part);
                out << ",\"signalCount\":" << item.signals.size() << '}';
            }
            out << ']';
        }
#endif
#ifdef CYDOCLAB_UI_OCR
        else if constexpr (std::is_same_v<T, PdfScanComparison>) {
            out << "\"page\":" << value.page << ",\"scanCoverage\":" << value.scan_coverage
                << ",\"blocks\":" << value.blocks.size();
        }
#endif
#ifdef CYDOCLAB_UI_VISUAL
        else if constexpr (std::is_same_v<T, VisualScanReport>) {
            out << "\"width\":" << value.width << ",\"height\":" << value.height
                << ",\"repeatedRegions\":" << value.duplicates.regions.size() << ",\"pixelFindings\":" << value.pixel_findings.size();
        }
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
        else if constexpr (std::is_same_v<T, PdfSignatureReport>) {
            out << "\"signatures\":" << value.signatures.size() << ",\"dssEvidence\":" << value.dss_evidence.size();
        }
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
        else if constexpr (std::is_same_v<T, EidasArchiveReport>) {
            constexpr const char* statuses[]{"not_checked", "verified", "invalid", "indeterminate"};
            out << "\"timestamps\":" << value.timestamps.size() << ",\"status\":";
            quoted(out, statuses[static_cast<int>(value.status)]);
            out << ",\"revocationStatus\":";
            quoted(out, statuses[static_cast<int>(value.revocation_status)]);
        }
#endif
    }, report.payload);
    out << "},\"findings\":[";
    bool comma = false;
    for (const auto& finding : report_findings(report)) {
        if (std::exchange(comma, true)) out << ',';
        out << "{\"code\":";
        quoted(out, finding.code);
        out << ",\"severity\":";
        quoted(out, finding_severity_name(finding.severity));
        out << ",\"title\":";
        quoted(out, finding_text(finding.title, finding.title_values));
        out << ",\"detail\":";
        quoted(out, finding_text(finding.detail, finding.detail_values));
        out << '}';
    }
    out << "]}";
    return out.str();
}

Analysis inspect(const Request& request, const cydoclab::Document& document) {
    using namespace cydoclab;
    switch (request.mode) {
    case pdf: return {inspect_pdf(document)};
    case metadata: {
        if (document.format() == DocumentFormat::zip || document.format() == DocumentFormat::ole_compound) {
#ifdef CYDOCLAB_UI_OFFICE
            const auto office = inspect_office(document);
            MetadataReport result;
            result.sha256 = document.digest();
            result.format = document.format();
            result.properties = office.properties;
            assess_metadata(result);
            return {std::move(result)};
#else
            throw Error(ErrorCode::unsupported, "Office properties require the Office module.");
#endif
        }
        return {inspect_metadata(document)};
    }
#ifdef CYDOCLAB_UI_OFFICE
    case office: return {inspect_office(document)};
#endif
#ifdef CYDOCLAB_UI_OCR
    case ocr: {
        PdfScanOptions options;
        options.ocr.model_directory = path(request.tessdata);
        options.ocr.languages = request.languages;
        const auto page = static_cast<std::size_t>(request.page);
        auto result = request.use_model_hub
            ? compare_pdf_scan_with_models(document, page, options,
                resolve_ocr_models(options.ocr.languages, request.model_hub_id))
            : compare_pdf_scan(document, page, options);
        auto preview = render_pdf_page(document, page, options.view.render);
        return {std::move(result), std::move(preview)};
    }
#endif
#ifdef CYDOCLAB_UI_VISUAL
    case visual: {
        if (document.format() != DocumentFormat::pdf) return {analyze_visual_scan(document)};
        const auto page = static_cast<std::size_t>(request.page);
        auto result = analyze_pdf_visual_scan(document, page);
        auto preview = result.source == VisualRasterSource::embedded_pdf_image ? read_pdf_scan_image(document, page) :
            std::optional{render_pdf_page(document, page)};
        return {std::move(result), std::move(preview)};
    }
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
    case signatures: {
        PdfSignatureOptions options;
        if (*request.certificate) options.trusted_pem_files.push_back(path(request.certificate));
        return {validate_pdf_signatures(document, options)};
    }
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
    case archive: {
        EidasArchiveOptions options;
        options.historical_lotl_signer_sha256.emplace_back(request.archive_pin);
        if (*request.certificate) options.timestamp_trusted_pem_files.push_back(path(request.certificate));
        return {validate_eidas_archive(document, options)};
    }
#endif
    default: throw Error(ErrorCode::unsupported, "This analysis is unavailable in this build.");
    }
}

} // namespace

std::filesystem::path path(const char* utf8) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8)));
}

void set_error(const char* error) { last_error = error; }

std::vector<cydoclab::Finding> report_findings(const Report& report) {
    using namespace cydoclab;
    return std::visit([&]<typename T>(const T& value) -> std::vector<Finding> {
        if constexpr (std::is_same_v<T, PdfReport>) return pdf_findings(value);
        else if constexpr (std::is_same_v<T, MetadataReport>) return metadata_findings(value);
#ifdef CYDOCLAB_UI_OFFICE
        else if constexpr (std::is_same_v<T, OfficeReport>) return office_findings(value);
#endif
#ifdef CYDOCLAB_UI_OCR
        else if constexpr (std::is_same_v<T, PdfScanComparison>) return ocr_findings(value);
#endif
#ifdef CYDOCLAB_UI_VISUAL
        else if constexpr (std::is_same_v<T, VisualScanReport>) return visual_findings(value);
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
        else if constexpr (std::is_same_v<T, PdfSignatureReport>) return signature_findings(value);
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
        else if constexpr (std::is_same_v<T, EidasArchiveReport>) return archive_findings(value);
#endif
        else return {};
    }, report.payload);
}

} // namespace app

int cdl_features() {
    int features = (1 << app::pdf) | (1 << app::metadata);
#ifdef CYDOCLAB_UI_OFFICE
    features |= 1 << app::office;
#endif
#ifdef CYDOCLAB_UI_OCR
    features |= 1 << app::ocr;
#endif
#ifdef CYDOCLAB_UI_VISUAL
    features |= 1 << app::visual;
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
    features |= 1 << app::signatures;
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
    features |= 1 << app::archive;
#endif
    return features;
}

const char* cdl_error() { return app::last_error.c_str(); }

app::Report* cdl_analyze(const app::Request* request) {
    try {
        if (!request || !request->path || !request->name || !request->tessdata || !request->languages ||
            !request->certificate || !request->archive_pin || !request->model_hub_id ||
            request->mode < 0 || request->mode >= app::mode_count ||
            request->page < 1) throw std::invalid_argument("Invalid analysis request.");
        auto document = cydoclab::Document::open(app::path(request->path));
        auto result = app::inspect(*request, document);
        auto report = std::make_unique<app::Report>(app::Report{std::move(document), std::move(result.data), {}
#ifdef CYDOCLAB_APP_PDFIUM
            , std::move(result.preview)
#endif
        });
        report->summary = app::summarize(*request, *report);
        return report.release();
    } catch (const std::exception& error) {
        app::set_error(error.what());
        return nullptr;
    }
}

const char* cdl_summary(const app::Report* report) { return report->summary.c_str(); }
void cdl_release(app::Report* report) { delete report; }

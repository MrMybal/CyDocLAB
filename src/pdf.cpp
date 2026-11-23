#include <cydoclab/pdf.hpp>

#include <algorithm>
#include <string_view>
#include <utility>

#include <qpdf/QPDFExc.hh>
#include <qpdf/QPDFPageObjectHelper.hh>

#include "pdf_detail.hpp"

namespace cydoclab {
namespace {

std::string_view pdf_bytes(const Document& document) {
    if (document.format() != DocumentFormat::pdf) {
        throw Error(ErrorCode::unsupported, "Document is not a PDF");
    }
    const auto bytes = document.bytes();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

PdfObjectRef reference(const QPDFObjGen& id) {
    return {id.getObj(), id.getGen()};
}

std::optional<PdfObjectRef> indirect_reference(QPDFObjectHandle object) {
    return object.isIndirect() ? std::optional(reference(object.getObjGen())) : std::nullopt;
}

std::string name_of(QPDFObjectHandle value) {
    return value.isName() ? value.getName() : std::string{};
}

std::string file_specification(QPDFObjectHandle value) {
    if (value.isDictionary()) {
        auto filename = value.getKey("/UF");
        value = filename.isString() ? filename : value.getKey("/F");
    }
    return value.isString() ? value.getUTF8Value() : std::string{};
}

void append_reference(std::vector<PdfObjectRef>& refs, QPDFObjectHandle object) {
    if (const auto ref = indirect_reference(object)) {
        refs.push_back(*ref);
    }
}

bool has_font_file(QPDFObjectHandle font) {
    auto descriptor = font.getKey("/FontDescriptor");
    return descriptor.isDictionary() && (descriptor.getKey("/FontFile").isStream() ||
        descriptor.getKey("/FontFile2").isStream() || descriptor.getKey("/FontFile3").isStream());
}

bool is_embedded_font(QPDFObjectHandle font) {
    auto descendants = font.getKey("/DescendantFonts");
    if (descendants.isArray() && descendants.getArrayNItems() > 0) {
        auto descendant = descendants.getArrayItem(0);
        return descendant.isDictionary() && has_font_file(descendant);
    }
    return has_font_file(font) || font.getKey("/Subtype").isNameAndEquals("/Type3");
}

PdfPage read_page(QPDFObjectHandle object, std::size_t number) {
    PdfPage page;
    page.number = number;
    page.object = reference(object.getObjGen());
    auto contents = object.getKey("/Contents");
    if (contents.isArray()) {
        for (int index = 0; index < contents.getArrayNItems(); ++index) {
            append_reference(page.contents, contents.getArrayItem(index));
        }
    } else if (contents.isStream()) {
        append_reference(page.contents, contents);
    }

    QPDFPageObjectHelper helper(object);
    auto resources = helper.getAttribute("/Resources", false);
    if (resources.isDictionary()) {
        auto fonts = resources.getKey("/Font");
        if (fonts.isDictionary()) {
            for (const auto& [key, font] : fonts.getDictAsMap()) {
                if (font.isDictionary()) {
                    page.fonts.push_back({indirect_reference(font), key, name_of(font.getKey("/BaseFont")),
                                          name_of(font.getKey("/Subtype")), is_embedded_font(font)});
                }
            }
        }
    }
    return page;
}

void read_signature(PdfReport& report, QPDFObjectHandle object, PdfObjectRef ref) {
    if (!object.isDictionary()) {
        return;
    }
    auto type = object.getKey("/Type");
    auto range = object.getKey("/ByteRange");
    if (!type.isNameAndEquals("/Sig") && !type.isNameAndEquals("/DocTimeStamp") &&
        !(range.isArray() && object.getKey("/Contents").isString())) {
        return;
    }
    PdfSignature signature{ref, {}};
    if (range.isArray() && range.getArrayNItems() <= 32) {
        for (int index = 0; index < range.getArrayNItems(); ++index) {
            auto item = range.getArrayItem(index);
            if (!item.isInteger() || item.getIntValue() < 0) {
                signature.byte_range.clear();
                break;
            }
            signature.byte_range.push_back(static_cast<std::uint64_t>(item.getIntValue()));
        }
    }
    report.signatures.push_back(std::move(signature));
}

class IndicatorSearch {
public:
    IndicatorSearch(PdfReport& report, const PdfOptions& options)
        : report_(report), remaining_(options.max_indicator_nodes), target_limit_(options.max_object_bytes) {}

    void inspect(QPDFObjectHandle value, std::optional<PdfObjectRef> ref, const std::string& path = {},
                 unsigned depth = 0) {
        if (depth > 0 && value.isIndirect()) {
            return; // Every in-use indirect object is visited separately.
        }
        if (remaining_ == 0 || depth > 32) {
            report_.indicator_search_complete = false;
            return;
        }
        --remaining_;
        if (value.isStream()) {
            value = value.getDict();
        }
        if (value.isDictionary()) {
            inspect_dictionary(value, ref, path);
            for (const auto& [key, child] : value.getDictAsMap()) {
                inspect(child, ref, path + key, depth + 1);
                if (remaining_ == 0) {
                    report_.indicator_search_complete = false;
                    return;
                }
            }
        } else if (value.isArray()) {
            for (int index = 0; index < value.getArrayNItems(); ++index) {
                inspect(value.getArrayItem(index), ref, path + '[' + std::to_string(index) + ']', depth + 1);
                if (remaining_ == 0) {
                    report_.indicator_search_complete = false;
                    return;
                }
            }
        }
    }

private:
    void add(PdfIndicatorKind kind, std::optional<PdfObjectRef> ref, std::string path, std::string target = {}) {
        if (target.size() > target_limit_) {
            target.clear();
            report_.indicator_search_complete = false;
        }
        report_.indicators.push_back({kind, ref, std::move(path), std::move(target)});
    }

    void inspect_dictionary(QPDFObjectHandle dictionary, std::optional<PdfObjectRef> ref, const std::string& path) {
        const auto action = name_of(dictionary.getKey("/S"));
        if (action == "/JavaScript" || dictionary.hasKey("/JS")) {
            add(PdfIndicatorKind::javascript, ref, path + (dictionary.hasKey("/JS") ? "/JS" : "/S"));
        } else if (action == "/Launch") {
            add(PdfIndicatorKind::launch, ref, path + "/F", file_specification(dictionary.getKey("/F")));
        } else if (action == "/URI") {
            add(PdfIndicatorKind::uri, ref, path + "/URI", file_specification(dictionary.getKey("/URI")));
        } else if (action == "/GoToR" || action == "/SubmitForm" || action == "/ImportData") {
            add(PdfIndicatorKind::external_file, ref, path + "/F", file_specification(dictionary.getKey("/F")));
        }
        if (dictionary.hasKey("/OpenAction")) {
            add(PdfIndicatorKind::open_action, ref, path + "/OpenAction");
        }
        if (dictionary.hasKey("/AA")) {
            add(PdfIndicatorKind::additional_actions, ref, path + "/AA");
        }
        if (dictionary.getKey("/Type").isNameAndEquals("/EmbeddedFile")) {
            add(PdfIndicatorKind::embedded_file, ref, path + "/Type");
        }
        if (dictionary.hasKey("/EF")) {
            add(PdfIndicatorKind::embedded_file, ref, path + "/EF", file_specification(dictionary));
        }
    }

    PdfReport& report_;
    std::size_t remaining_;
    std::size_t target_limit_;
};

[[noreturn]] void throw_pdf_error(const QPDFExc& error) {
    const auto code = error.getErrorCode() == qpdf_e_password ? ErrorCode::password : ErrorCode::malformed;
    throw Error(code, error.what());
}

} // namespace

detail::PdfObjectIndex detail::object_index(QPDF& pdf, const PdfOptions& options) {
    const auto entries = pdf.getXRefTable();
    if (entries.size() > options.max_objects) {
        throw Error(ErrorCode::limit, "PDF exceeds the configured object limit");
    }
    PdfObjectIndex objects;
    for (const auto& [id, entry] : entries) {
        PdfObjectLocation location;
        switch (entry.getType()) {
        case 1:
            if (entry.getOffset() >= 0) {
                location.offset = static_cast<std::uint64_t>(entry.getOffset());
            }
            break;
        case 2:
            location.object_stream = entry.getObjStreamNumber();
            location.stream_index = entry.getObjStreamIndex();
            break;
        default:
            continue;
        }
        objects.emplace(reference(id), location);
    }
    return objects;
}

PdfReport inspect_pdf(const Document& document, const PdfOptions& options) {
    const auto bytes = pdf_bytes(document);
    try {
        QPDF pdf;
        detail::parse_pdf(pdf, bytes, options);
        const auto index = detail::object_index(pdf, options);
        auto history = detail::read_history(pdf, bytes, options, index);

        PdfReport report;
        report.sha256 = document.digest();
        report.parser_version = QPDF::QPDFVersion();
        report.pdf_version = pdf.getPDFVersion();
        report.encrypted = pdf.isEncrypted();
        report.linearized = pdf.isLinearized();
        report.revisions = std::move(history.revisions);
        report.revision_history_complete = history.complete;
        report.warnings = std::move(history.warnings);

        // Search the objects before getAllPages(): QPDF turns direct page dictionaries into new indirect
        // objects, which the search would otherwise skip as already indexed.
        IndicatorSearch search(report, options);
        search.inspect(pdf.getTrailer(), std::nullopt);
        report.objects.reserve(index.size());
        for (const auto& [ref, location] : index) {
            auto object = pdf.getObject(ref.number, ref.generation);
            auto dictionary = object.isStream() ? object.getDict() : object;
            std::string type;
            std::string subtype;
            if (dictionary.isDictionary()) {
                type = name_of(dictionary.getKey("/Type"));
                subtype = name_of(dictionary.getKey("/Subtype"));
            }
            report.objects.push_back({ref, location, object.getTypeName(), std::move(type), std::move(subtype)});
            read_signature(report, object, ref);
            search.inspect(object, ref);
        }
        const auto& pages = pdf.getAllPages();
        report.pages.reserve(pages.size());
        for (const auto& page : pages) {
            report.pages.push_back(read_page(page, report.pages.size() + 1));
            const auto& added = report.pages.back();
            if (!index.contains(added.object)) {
                report.warnings.emplace_back("Page " + std::to_string(added.number) +
                    " is not an indirect object of the file. Its reference was assigned by the parser.");
            }
        }
        for (const auto& warning : pdf.getWarnings()) {
            report.warnings.emplace_back(warning.what());
        }
        return report;
    } catch (const QPDFExc& error) {
        throw_pdf_error(error);
    } catch (const Error&) {
        throw;
    } catch (const std::bad_alloc&) {
        throw;
    } catch (const std::exception& error) {
        throw Error(ErrorCode::malformed, std::string("Unable to read the PDF: ") + error.what());
    }
}

PdfObjectDetails read_pdf_object(const Document& document, PdfObjectRef ref, const PdfOptions& options,
                                 std::optional<std::size_t> revision) {
    auto bytes = pdf_bytes(document);
    try {
        if (revision) {
            QPDF latest;
            detail::parse_pdf(latest, bytes, options);
            const auto index = detail::object_index(latest, options);
            const auto history = detail::read_history(latest, bytes, options, index);
            if (*revision >= history.revisions.size()) {
                throw Error(ErrorCode::invalid_argument, "PDF revision does not exist");
            }
            bytes = bytes.substr(0, static_cast<std::size_t>(history.revisions[*revision].end_offset));
        }

        QPDF pdf;
        detail::parse_pdf(pdf, bytes, options);
        const auto index = detail::object_index(pdf, options);
        if (!index.contains(ref)) {
            throw Error(ErrorCode::invalid_argument, "PDF object does not exist in the selected revision");
        }
        auto object = pdf.getObject(ref.number, ref.generation);
        auto syntax = (object.isStream() ? object.getDict() : object).unparseResolved();
        const auto truncated = syntax.size() > options.max_object_bytes;
        if (truncated) {
            syntax.resize(options.max_object_bytes);
        }
        return {std::move(syntax), truncated};
    } catch (const QPDFExc& error) {
        throw_pdf_error(error);
    }
}

} // namespace cydoclab

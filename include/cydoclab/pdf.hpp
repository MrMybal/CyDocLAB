#pragma once

#include <compare>
#include <optional>

#include <cydoclab/document.hpp>

namespace cydoclab {

struct PdfObjectRef {
    int number = 0;
    int generation = 0;
    auto operator<=>(const PdfObjectRef&) const = default;
};

struct PdfObjectLocation {
    std::optional<std::uint64_t> offset;
    std::optional<int> object_stream;
    std::optional<int> stream_index;
    bool operator==(const PdfObjectLocation&) const = default;
};

struct PdfObject {
    PdfObjectRef ref;
    PdfObjectLocation location;
    std::string kind;
    std::string type;
    std::string subtype;
};

struct PdfFont {
    std::optional<PdfObjectRef> object;
    std::string resource_name;
    std::string base_font;
    std::string subtype;
    bool embedded = false;
};

struct PdfPage {
    std::size_t number = 0; // One-based.
    PdfObjectRef object;
    std::vector<PdfObjectRef> contents;
    std::vector<PdfFont> fonts; // Page font resources, including inherited resources.
};

enum class PdfIndicatorKind { javascript, launch, uri, external_file, open_action, additional_actions, embedded_file };

struct PdfIndicator {
    PdfIndicatorKind kind;
    std::optional<PdfObjectRef> object;
    std::string path; // Dictionary/array path relative to the object or trailer.
    std::string target; // Static string when available.
};

struct PdfRevision {
    std::uint64_t xref_offset = 0; // Position in the file, including any bytes before the %PDF- header.
    std::uint64_t end_offset = 0; // End of the %%EOF line, exclusive.
    std::vector<PdfObjectRef> added;
    std::vector<PdfObjectRef> replaced;
    std::vector<PdfObjectRef> removed;
};

struct PdfSignature {
    PdfObjectRef object;
    std::vector<std::uint64_t> byte_range; // As declared in the PDF.
};

struct PdfOptions {
    std::string password;
    std::size_t max_objects = 50'000;
    std::size_t max_revisions = 16;
    std::size_t max_indicator_nodes = 250'000;
    std::size_t max_object_bytes = 64 * 1024;
};

struct PdfReport {
    std::string sha256;
    std::string parser_version;
    std::string pdf_version;
    bool encrypted = false;
    bool linearized = false;
    bool revision_history_complete = false;
    bool indicator_search_complete = true;
    std::vector<PdfObject> objects;
    std::vector<PdfPage> pages;
    std::vector<PdfRevision> revisions; // Oldest first.
    std::vector<PdfSignature> signatures;
    std::vector<PdfIndicator> indicators;
    std::vector<std::string> warnings;
};

struct PdfObjectDetails {
    std::string syntax; // For streams, the dictionary is returned.
    bool truncated = false;
};

[[nodiscard]] CYDOCLAB_EXPORT PdfReport inspect_pdf(const Document& document, const PdfOptions& options = {});

// `revision` can identify an entry in PdfReport::revisions from inspection of the same document.
[[nodiscard]] CYDOCLAB_EXPORT PdfObjectDetails read_pdf_object(
    const Document& document, PdfObjectRef ref, const PdfOptions& options = {},
    std::optional<std::size_t> revision = std::nullopt);

} // namespace cydoclab

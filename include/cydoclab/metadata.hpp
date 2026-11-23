#pragma once

#include <chrono>
#include <optional>

#include <cydoclab/document.hpp>

namespace cydoclab {

enum class MetadataSource {
    pdf_info,        // PDF document information dictionary.
    pdf_xmp,         // XMP packet of a PDF or an image.
    pdf_trailer,     // PDF file identifiers.
    office_core,     // Open XML docProps/core.xml.
    office_app,      // Open XML docProps/app.xml.
    office_custom,   // Open XML docProps/custom.xml.
    office_summary,  // OLE SummaryInformation and DocumentSummaryInformation.
    exif,            // TIFF or EXIF tags of an image.
    png_text         // PNG tEXt, zTXt and iTXt chunks.
};

struct MetadataProperty {
    MetadataSource source = MetadataSource::pdf_info;
    std::string name;  // As stored, for example "/ModDate", "xmp:CreateDate" or "Software".
    std::string value; // UTF-8 text. Dates keep their stored form.
};

// One xmpMM:History entry.
struct MetadataEvent {
    std::string action;
    std::string when;
    std::string software;
    std::string changed;
};

enum class MetadataSignalKind {
    modified_before_created,   // A modification date precedes the creation date.
    dates_disagree,            // Two sources give different dates for the same event.
    software_disagrees,        // Two sources name a different producing application.
    editing_software,          // A producing application is a known document or image editor.
    edit_history,              // The XMP history records saves or conversions.
    derived_document,          // The document identifiers show a copy or a derivative.
    file_identifiers_differ,   // The two PDF /ID values differ, as after an update.
    different_last_author,     // The last author differs from the author.
    future_date,               // A date is later than the analysis.
    no_metadata                // No metadata was found.
};

struct MetadataSignal {
    MetadataSignalKind kind;
    std::string detail; // The values involved, in English.
};

struct MetadataOptions {
    std::size_t max_properties = 4'096;
    std::size_t max_value_bytes = 64 * 1024;
    std::size_t max_xmp_bytes = 4 * 1024 * 1024;
    std::size_t max_history = 1'024;
    // The time used to detect future dates. Empty uses the current time.
    std::optional<std::chrono::sys_seconds> reference_time;
};

struct MetadataReport {
    std::string sha256;
    DocumentFormat format = DocumentFormat::unknown;
    std::vector<MetadataProperty> properties;
    std::vector<MetadataEvent> history;
    // A summary chosen from the sources, most authoritative first.
    std::string title;
    std::string author;
    std::string last_author;
    std::string creator_tool;
    std::string producer;
    std::string created;  // "2026-03-02 09:00:00 UTC" when the stored date parses, the stored text otherwise.
    std::string modified;
    std::vector<MetadataSignal> signals;
    std::vector<std::string> warnings;
    bool complete = true; // False when a limit or a damaged structure stopped the inventory.
};

// Reads PDF Info, XMP and identifiers, and JPEG, TIFF and PNG metadata. Other formats are unsupported:
// Office properties come from inspect_office in the office module.
[[nodiscard]] CYDOCLAB_EXPORT MetadataReport inspect_metadata(const Document& document, const MetadataOptions& options = {});

// Fills the summary fields and signals from `report.properties` and `report.history`.
// inspect_metadata calls it. Call it after adding properties from another source.
CYDOCLAB_EXPORT void assess_metadata(MetadataReport& report, const MetadataOptions& options = {});

// Parses PDF, ISO 8601, EXIF and Office dates. The flag tells whether the value carried a time zone.
struct MetadataTime {
    std::chrono::sys_seconds time;
    bool zoned = false;
};
[[nodiscard]] CYDOCLAB_EXPORT std::optional<MetadataTime> parse_metadata_time(std::string_view value);

} // namespace cydoclab

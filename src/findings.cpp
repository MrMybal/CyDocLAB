#include <cydoclab/findings.hpp>

#include <map>

#include <cydoclab/metadata.hpp>
#include <cydoclab/pdf.hpp>

namespace cydoclab {
namespace {

Finding make(FindingSeverity severity, std::string code, std::string title, std::string detail,
             std::vector<std::string> title_values = {}, std::vector<std::string> detail_values = {},
             int view = 0, std::size_t item = 0) {
    return {severity, std::move(code), std::move(title), std::move(detail), std::move(title_values),
            std::move(detail_values), view, item};
}

} // namespace

std::string finding_text(std::string_view pattern, const std::vector<std::string>& values) {
    std::string out;
    out.reserve(pattern.size());
    std::size_t next = 0;
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == '{' && i + 1 < pattern.size() && pattern[i + 1] == '}' && next < values.size()) {
            out += values[next++];
            ++i;
        } else {
            out.push_back(pattern[i]);
        }
    }
    return out;
}

const char* finding_severity_name(FindingSeverity severity) {
    switch (severity) {
    case FindingSeverity::high: return "high";
    case FindingSeverity::medium: return "medium";
    case FindingSeverity::low: return "low";
    case FindingSeverity::info: return "info";
    case FindingSeverity::confirmed: return "confirmed";
    }
    return "info";
}

std::vector<Finding> pdf_findings(const PdfReport& report) {
    std::vector<Finding> out;
    struct Group {
        std::size_t count = 0;
        std::size_t first = 0;
    };
    std::map<PdfIndicatorKind, Group> groups;
    for (std::size_t i = 0; i < report.indicators.size(); ++i) {
        auto& group = groups[report.indicators[i].kind];
        if (group.count++ == 0) group.first = i;
    }
    constexpr const char* codes[]{"pdf.javascript", "pdf.launch", "pdf.uri", "pdf.external_file", "pdf.open_action",
        "pdf.additional_actions", "pdf.embedded_file"};
    constexpr const char* titles[]{"JavaScript", "Launch action", "URI", "External file", "Open action", "Additional actions",
        "Embedded file"};
    constexpr const char* details[]{
        "Code that a PDF reader can run. Found {} time(s).",
        "An action that starts an application or opens a file. Found {} time(s).",
        "Links to external addresses. Found {} time(s).",
        "References to files outside the document. Found {} time(s).",
        "An action that runs when the document opens. Found {} time(s).",
        "Actions triggered by reader events. Found {} time(s).",
        "Files attached inside the PDF. Found {} time(s).",
    };
    for (const auto& [kind, group] : groups) {
        const auto index = static_cast<std::size_t>(kind);
        const auto severity = kind == PdfIndicatorKind::javascript || kind == PdfIndicatorKind::launch ? FindingSeverity::high :
            kind == PdfIndicatorKind::uri ? FindingSeverity::low : FindingSeverity::medium;
        out.push_back(make(severity, codes[index], titles[index], details[index], {}, {std::to_string(group.count)}, 0, group.first));
    }
    if (report.revisions.size() > 1) {
        out.push_back(make(FindingSeverity::medium, "pdf.incremental_updates", "Incremental updates after creation",
            "{} revisions: the file was edited, completed or signed after it was first saved.", {},
            {std::to_string(report.revisions.size())}, 1, report.revisions.size() - 1));
    }
    if (!report.revision_history_complete) {
        out.push_back(make(FindingSeverity::low, "pdf.history_incomplete", "Incomplete revision history",
            "Older revisions could not all be reconstructed.", {}, {}, 1));
    }
    if (!report.indicator_search_complete) {
        out.push_back(make(FindingSeverity::low, "pdf.indicator_search_incomplete", "Incomplete indicator search",
            "The search stopped at its limit before examining every object."));
    }
    if (report.encrypted) out.push_back(make(FindingSeverity::info, "pdf.encrypted", "Encrypted PDF", "The document is encrypted."));
    if (!report.warnings.empty()) {
        out.push_back(make(FindingSeverity::info, "pdf.diagnostics", "Parser diagnostics", "{} message(s) from the PDF parser.", {},
            {std::to_string(report.warnings.size())}, 2));
    }
    if (report.indicators.empty() && report.indicator_search_complete) {
        out.push_back(make(FindingSeverity::confirmed, "pdf.no_active_content", "No active content",
            "No JavaScript, action, link or attachment was found."));
    }
    if (report.revisions.size() == 1 && report.revision_history_complete) {
        out.push_back(make(FindingSeverity::confirmed, "pdf.single_revision", "Single revision",
            "The file has no incremental update.", {}, {}, 1));
    }
    return out;
}

std::vector<Finding> metadata_findings(const MetadataReport& report) {
    std::vector<Finding> out;
    for (std::size_t i = 0; i < report.signals.size(); ++i) {
        const auto& signal = report.signals[i];
        switch (signal.kind) {
        case MetadataSignalKind::modified_before_created:
            out.push_back(make(FindingSeverity::medium, "metadata.modified_before_created", "Modification date before creation date",
                "{}", {}, {signal.detail}, 0, i));
            break;
        case MetadataSignalKind::dates_disagree:
            out.push_back(make(FindingSeverity::medium, "metadata.dates_disagree", "Metadata dates disagree", "{}", {}, {signal.detail}, 0, i));
            break;
        case MetadataSignalKind::software_disagrees:
            out.push_back(make(FindingSeverity::medium, "metadata.software_disagrees", "Producing software disagrees", "{}", {},
                {signal.detail}, 0, i));
            break;
        case MetadataSignalKind::editing_software:
            out.push_back(make(FindingSeverity::medium, "metadata.editing_software", "Editing software: {}",
                "The software name matches a known document or image editor.", {signal.detail}, {}, 0, i));
            break;
        case MetadataSignalKind::edit_history:
            out.push_back(make(FindingSeverity::low, "metadata.edit_history", "Edit history recorded",
                "The XMP history lists: {}.", {}, {signal.detail}, 2, 0));
            break;
        case MetadataSignalKind::derived_document:
            out.push_back(make(FindingSeverity::low, "metadata.derived_document", "Derived from another document", "{}", {},
                {signal.detail}, 0, i));
            break;
        case MetadataSignalKind::file_identifiers_differ:
            out.push_back(make(FindingSeverity::low, "metadata.file_identifiers_differ", "PDF file identifiers differ",
                "The second identifier changes when a PDF is updated after its first save.", {}, {}, 0, i));
            break;
        case MetadataSignalKind::different_last_author:
            out.push_back(make(FindingSeverity::info, "metadata.different_last_author", "Last author differs from the author",
                "{}", {}, {signal.detail}, 0, i));
            break;
        case MetadataSignalKind::future_date:
            out.push_back(make(FindingSeverity::medium, "metadata.future_date", "Date in the future", "{}", {}, {signal.detail}, 0, i));
            break;
        case MetadataSignalKind::no_metadata:
            out.push_back(make(FindingSeverity::info, "metadata.none", "No metadata",
                "The file carries no descriptive metadata. It may have been removed.", {}, {}, 1));
            break;
        }
    }
    if (!report.complete) {
        out.push_back(make(FindingSeverity::low, "metadata.incomplete", "Incomplete metadata inventory",
            "A limit or a damaged structure stopped the reading.", {}, {}, 1));
    }
    if (!report.creator_tool.empty() || !report.producer.empty()) {
        std::string software = report.creator_tool;
        if (!report.producer.empty() && report.producer != report.creator_tool) {
            software += (software.empty() ? "" : " · ") + report.producer;
        }
        out.push_back(make(FindingSeverity::info, "metadata.software", "Producing software", "{}", {}, {software}, 1));
    }
    if (report.signals.empty() && !report.properties.empty()) {
        out.push_back(make(FindingSeverity::confirmed, "metadata.consistent", "Consistent metadata",
            "Dates, software and identifiers raise no inconsistency.", {}, {}, 1));
    }
    return out;
}

} // namespace cydoclab

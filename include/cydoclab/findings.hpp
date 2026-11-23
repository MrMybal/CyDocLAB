#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <cydoclab/export.hpp>

namespace cydoclab {

// The order in which to review a finding. A priority is not a verdict.
enum class FindingSeverity { high, medium, low, info, confirmed };

// A point to examine, derived from a report by the analysis that produced it.
struct Finding {
    FindingSeverity severity = FindingSeverity::info;
    std::string code;   // Stable identifier, for example "pdf.javascript".
    std::string title;  // English text. Each "{}" takes the next value of `title_values`.
    std::string detail; // English text. Each "{}" takes the next value of `detail_values`.
    std::vector<std::string> title_values;
    std::vector<std::string> detail_values;
    int view = 0;          // Panel view that shows the evidence, specific to each report type.
    std::size_t item = 0;  // Index of the first matching item in that view.
};

// Replaces each "{}" in `pattern` with the next value. Hosts translate the pattern first.
[[nodiscard]] CYDOCLAB_EXPORT std::string finding_text(std::string_view pattern, const std::vector<std::string>& values);

[[nodiscard]] CYDOCLAB_EXPORT const char* finding_severity_name(FindingSeverity severity);

struct PdfReport;
struct MetadataReport;

// PDF views: 0 indicators, 1 revisions, 2 diagnostics.
[[nodiscard]] CYDOCLAB_EXPORT std::vector<Finding> pdf_findings(const PdfReport& report);
// Metadata views: 0 signals, 1 properties, 2 history.
[[nodiscard]] CYDOCLAB_EXPORT std::vector<Finding> metadata_findings(const MetadataReport& report);

} // namespace cydoclab

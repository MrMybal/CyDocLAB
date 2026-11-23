#include "workspace.hpp"

#include <algorithm>

namespace app {
namespace {

Severity severity(cydoclab::FindingSeverity value) {
    switch (value) {
    case cydoclab::FindingSeverity::high: return Severity::high;
    case cydoclab::FindingSeverity::medium: return Severity::medium;
    case cydoclab::FindingSeverity::low: return Severity::low;
    case cydoclab::FindingSeverity::confirmed: return Severity::ok;
    default: return Severity::info;
    }
}

// Translates an English pattern and its values, then fills the pattern.
std::string localized(const std::string& pattern, const std::vector<std::string>& values) {
    std::vector<std::string> translated;
    translated.reserve(values.size());
    for (const auto& value : values) translated.push_back(tr(value.c_str()));
    return cydoclab::finding_text(tr(pattern.c_str()), translated);
}

} // namespace

// The core and its modules compute the findings. The desktop translates and ranks them.
std::vector<Finding> collect_findings(const Workspace& workspace) {
    std::vector<Finding> out;
    for (int analysis = 0; analysis < mode_count; ++analysis) {
        for (const auto& [key, result] : workspace.slots[static_cast<std::size_t>(analysis)].results) {
            if (!result.report) continue;
            for (const auto& item : report_findings(*result.report)) {
                out.push_back({severity(item.severity), analysis, key, item.code, localized(item.title, item.title_values),
                               localized(item.detail, item.detail_values), {analysis, item.view, item.item, key}});
            }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Finding& a, const Finding& b) { return a.severity < b.severity; });
    return out;
}

} // namespace app

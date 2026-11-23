#include <cydoclab/office.hpp>

#include <algorithm>
#include <array>
#include <utility>

#include "office_detail.hpp"

namespace cydoclab::detail {
namespace {

bool letter(char value) {
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
}

bool digit(char value) {
    return value >= '0' && value <= '9';
}

std::string_view trimmed(std::string_view value) {
    const auto start = value.find_first_not_of(" \t\r\n");
    return start == std::string_view::npos ? std::string_view{} :
        value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1);
}

bool drive_path(std::string_view target) {
    return target.size() >= 3 && letter(target[0]) && target[1] == ':' && (target[2] == '/' || target[2] == '\\');
}

std::string_view uri_scheme(std::string_view target) {
    const auto colon = target.find(':');
    if (colon == std::string_view::npos || colon == 0 || !letter(target[0]) || drive_path(target)) {
        return {};
    }
    const auto scheme = target.substr(0, colon);
    for (const auto character : scheme.substr(1)) {
        if (!letter(character) && !digit(character) && character != '+' && character != '.' && character != '-') {
            return {};
        }
    }
    return scheme;
}

bool launchable_suffix(std::string_view target) {
    constexpr std::array<std::string_view, 15> suffixes{
        ".exe", ".dll", ".msi", ".scr", ".com", ".lnk", ".cmd", ".bat", ".ps1", ".hta", ".js", ".jse", ".vbs", ".vbe", ".wsf"
    };
    if (!target.starts_with("//") && (target.starts_with("https://") || target.starts_with("http://"))) {
        const auto path = target.find('/', target.find("://") + 3);
        if (path == std::string_view::npos) {
            return false;
        }
        target.remove_prefix(path);
    }
    target = target.substr(0, target.find_first_of("?#"));
    return std::ranges::any_of(suffixes, [&](auto suffix) { return target.ends_with(suffix); });
}

template <typename Finding>
void record_with_budget(OfficeInspection& inspection, std::vector<Finding>& collection, Finding value,
                        OfficeCoverage& coverage) {
    const auto size = inspection.report.macros.size() + inspection.report.embedded_objects.size() +
        inspection.report.external_references.size();
    if (size >= inspection.options.max_findings) {
        inspection.partial(coverage, "Office finding limit reached");
        return;
    }
    collection.push_back(std::move(value));
}

} // namespace

std::string lower_ascii(std::string_view text) {
    std::string result(text);
    for (char& value : result) {
        if (value >= 'A' && value <= 'Z') {
            value = static_cast<char>(value - 'A' + 'a');
        }
    }
    return result;
}

bool has_external_address(std::string_view target) {
    target = trimmed(target);
    return target.starts_with("//") || target.starts_with("\\\\") || drive_path(target) || !uri_scheme(target).empty();
}

bool is_excel4_auto_name(std::string_view text) {
    const auto name = lower_ascii(text);
    const auto suffix = name.starts_with("_xlnm.") ? std::string_view(name).substr(6) : std::string_view(name);
    return suffix == "auto_open" || suffix == "auto_close" || suffix == "auto_activate" || suffix == "auto_deactivate";
}

OfficeExternalReference external_reference(OfficeExternalKind kind, OfficeLocation location, std::string target,
                                           bool mode_mismatch) {
    OfficeExternalReference result{kind, std::move(location), std::move(target), {}};
    auto& signals = result.signals;
    switch (kind) {
    case OfficeExternalKind::template_file: signals.push_back(OfficeLinkSignal::remote_template); break;
    case OfficeExternalKind::linked_object: signals.push_back(OfficeLinkSignal::linked_object); break;
    case OfficeExternalKind::workbook:
    case OfficeExternalKind::data_connection: signals.push_back(OfficeLinkSignal::external_data_source); break;
    default: break;
    }
    const auto text = lower_ascii(trimmed(result.target));
    const auto scheme = uri_scheme(text);
    if (scheme == "file" || drive_path(text) || text.starts_with("\\") || text.starts_with("//")) {
        signals.push_back(OfficeLinkSignal::file_or_network_path);
    }
    if (scheme == "http") {
        signals.push_back(OfficeLinkSignal::unencrypted_web_link);
    }
    if (!scheme.empty() && scheme != "https" && scheme != "http" && scheme != "mailto" && scheme != "tel" && scheme != "file") {
        signals.push_back(OfficeLinkSignal::unusual_scheme);
    }
    std::string_view authority = text;
    if (!scheme.empty()) {
        authority.remove_prefix(scheme.size() + 1);
    }
    if (authority.starts_with("//") && scheme != "file") {
        authority.remove_prefix(2);
        authority = authority.substr(0, authority.find_first_of("/\\?#"));
        const auto at = authority.rfind('@');
        if (at != std::string_view::npos) {
            signals.push_back(OfficeLinkSignal::userinfo_before_host);
            authority.remove_prefix(at + 1);
        }
        const auto host = authority.substr(0, authority.find(':'));
        if (authority.starts_with('[') || (!host.empty() && std::ranges::all_of(host, [](char c) { return digit(c) || c == '.'; }))) {
            signals.push_back(OfficeLinkSignal::numeric_host);
        }
        if (host.starts_with("xn--") || host.find(".xn--") != std::string_view::npos) {
            signals.push_back(OfficeLinkSignal::punycode_host);
        }
    }
    if (launchable_suffix(text)) {
        signals.push_back(OfficeLinkSignal::launchable_extension);
    }
    if (mode_mismatch) {
        signals.push_back(OfficeLinkSignal::relationship_mode_mismatch);
    }
    return result;
}

void OfficeInspection::warn(std::string message) {
    if (report.warnings.size() < 128 && std::ranges::find(report.warnings, message) == report.warnings.end()) {
        report.warnings.push_back(std::move(message));
    }
}

void OfficeInspection::partial(OfficeCoverage& coverage, std::string message) {
    if (coverage == OfficeCoverage::examined) {
        coverage = OfficeCoverage::partial;
    }
    warn(std::move(message));
}

bool OfficeInspection::consume(std::uintmax_t bytes) {
    if (bytes > options.max_part_bytes || bytes > remaining_bytes) {
        return false;
    }
    remaining_bytes -= static_cast<std::size_t>(bytes);
    return true;
}

void OfficeInspection::record(OfficeMacro value) {
    record_with_budget(*this, report.macros, std::move(value), report.macro_coverage);
}

void OfficeInspection::record(OfficeEmbeddedObject value) {
    record_with_budget(*this, report.embedded_objects, std::move(value), report.embedded_coverage);
}

void OfficeInspection::record(OfficeExternalReference value) {
    record_with_budget(*this, report.external_references, std::move(value), report.external_coverage);
}

void OfficeInspection::property(MetadataSource source, std::string name, std::string value) {
    constexpr std::size_t max_properties = 1'024;
    constexpr std::size_t max_value = 16 * 1024;
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos || name.empty()) return;
    value = value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
    if (report.properties.size() >= max_properties) {
        warn("The document property limit was reached");
        return;
    }
    if (value.size() > max_value) value.resize(max_value);
    report.properties.push_back({source, std::move(name), std::move(value)});
}

} // namespace cydoclab::detail

namespace cydoclab {

OfficeReport inspect_office(const Document& document, const OfficeOptions& options) {
    detail::OfficeInspection inspection{{.sha256 = document.digest()}, options, options.max_inspected_bytes};
    switch (document.format()) {
    case DocumentFormat::zip: detail::inspect_package(document.bytes(), inspection); break;
    case DocumentFormat::ole_compound: detail::inspect_compound(document.bytes(), inspection); break;
    default: throw Error(ErrorCode::unsupported, "Office inspection requires an Open XML package or a compound file");
    }
    return std::move(inspection.report);
}

} // namespace cydoclab

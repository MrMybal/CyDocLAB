#pragma once

#include <optional>

#include <cydoclab/document.hpp>
#include <cydoclab/findings.hpp>
#include <cydoclab/metadata.hpp>
#include <cydoclab/office_export.hpp>

namespace cydoclab {

enum class OfficeContainer { open_xml, compound, encrypted_package };
enum class OfficeFamily { unknown, word, excel, powerpoint };
enum class OfficeCoverage { examined, partial, unavailable };
enum class OfficeMacroKind { vba_project, excel4_macro_sheet, excel4_auto_name };
enum class OfficeEmbeddedKind { package, ole_object, active_x, other };
enum class OfficeExternalKind { hyperlink, template_file, workbook, linked_object, data_connection, other };

enum class OfficeLinkSignal {
    remote_template,
    linked_object,
    external_data_source,
    file_or_network_path,
    unencrypted_web_link,
    unusual_scheme,
    userinfo_before_host,
    numeric_host,
    punycode_host,
    launchable_extension,
    relationship_mode_mismatch
};

struct OfficeLocation {
    std::string part; // Package part or compound stream path.
    std::optional<std::uint64_t> offset; // Relative to the stream for binary evidence.
    std::string relationship_id;
    std::string relationship_type;
};

struct OfficeMacro {
    OfficeMacroKind kind;
    OfficeLocation location;
    std::string name;
    std::optional<bool> hidden;
    std::optional<bool> has_vba_directory; // A VBA/dir stream with a recognizable header, when inspected.
    std::string target_part;
    bool present = true;
};

struct OfficeEmbeddedObject {
    OfficeEmbeddedKind kind;
    OfficeLocation location;
    std::string target_part; // Resolved package part or compound storage.
    bool present = true;
};

struct OfficeExternalReference {
    OfficeExternalKind kind;
    OfficeLocation location;
    std::string target; // Inert evidence. May be empty when the target is unavailable.
    std::vector<OfficeLinkSignal> signals;
};

struct OfficeOptions {
    std::size_t max_entries = 16'384;
    std::size_t max_part_bytes = 16 * 1024 * 1024;
    std::size_t max_inspected_bytes = 64 * 1024 * 1024;
    std::size_t max_findings = 16'384;
};

struct OfficeReport {
    std::string sha256;
    OfficeContainer container = OfficeContainer::open_xml;
    OfficeFamily family = OfficeFamily::unknown;
    bool encrypted = false;
    OfficeCoverage macro_coverage = OfficeCoverage::examined;
    OfficeCoverage embedded_coverage = OfficeCoverage::examined;
    OfficeCoverage external_coverage = OfficeCoverage::examined;
    std::vector<OfficeMacro> macros;
    std::vector<OfficeEmbeddedObject> embedded_objects;
    std::vector<OfficeExternalReference> external_references;
    // Document properties: docProps parts of Open XML, SummaryInformation streams of compound files.
    std::vector<MetadataProperty> properties;
    std::vector<std::string> warnings;
};

// Inventories document structures in memory. File names, fields and targets remain inert.
[[nodiscard]] CYDOCLAB_OFFICE_EXPORT OfficeReport inspect_office(const Document& document, const OfficeOptions& options = {});

// Views: 0 macros, 1 embedded objects, 2 external references, 3 diagnostics.
[[nodiscard]] CYDOCLAB_OFFICE_EXPORT std::vector<Finding> office_findings(const OfficeReport& report);

} // namespace cydoclab

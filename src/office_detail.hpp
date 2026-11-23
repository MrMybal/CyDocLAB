#pragma once

#include <string_view>

#include <cydoclab/office.hpp>

namespace cydoclab::detail {

[[nodiscard]] std::string lower_ascii(std::string_view text);
[[nodiscard]] bool has_external_address(std::string_view target);
[[nodiscard]] bool is_excel4_auto_name(std::string_view text);
[[nodiscard]] OfficeExternalReference external_reference(OfficeExternalKind kind, OfficeLocation location,
                                                         std::string target, bool mode_mismatch = false);

struct OfficeInspection {
    OfficeReport report;
    const OfficeOptions& options;
    std::size_t remaining_bytes;

    void warn(std::string message);
    void partial(OfficeCoverage& coverage, std::string message);
    bool consume(std::uintmax_t bytes);
    void record(OfficeMacro value);
    void record(OfficeEmbeddedObject value);
    void record(OfficeExternalReference value);
    void property(MetadataSource source, std::string name, std::string value);
};

void inspect_package(std::span<const std::uint8_t> bytes, OfficeInspection& inspection);
void inspect_compound(std::span<const std::uint8_t> bytes, OfficeInspection& inspection);
[[nodiscard]] bool contains_vba_directory(std::span<const std::uint8_t> bytes, const OfficeOptions& options);

} // namespace cydoclab::detail

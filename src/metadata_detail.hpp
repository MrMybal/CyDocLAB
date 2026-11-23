#pragma once

#include <span>
#include <string_view>

#include <cydoclab/metadata.hpp>

namespace cydoclab::detail {

// Collects properties within the configured limits.
struct MetadataSink {
    MetadataReport& report;
    const MetadataOptions& options;

    void add(MetadataSource source, std::string name, std::string value);
    void warn(std::string message);
};

// Reads an XMP packet: rdf:Description properties and the xmpMM:History events.
void read_xmp(std::string_view xml, MetadataSink& sink);

// Reads TIFF tags from a TIFF file or an EXIF block.
void read_tiff(std::span<const std::uint8_t> bytes, MetadataSink& sink);

void read_jpeg(std::span<const std::uint8_t> bytes, MetadataSink& sink);
void read_png(std::span<const std::uint8_t> bytes, MetadataSink& sink);

// Converts ISO-8859-1 or Windows-1252 text to UTF-8.
[[nodiscard]] std::string latin1_to_utf8(std::string_view text);

} // namespace cydoclab::detail

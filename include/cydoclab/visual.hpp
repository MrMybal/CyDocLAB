#pragma once

#include <cydoclab/findings.hpp>
#include <cydoclab/pdf_view.hpp>
#include <cydoclab/visual_export.hpp>

namespace cydoclab {

struct GrayScanView {
    std::span<const std::uint8_t> pixels;
    std::size_t width = 0;
    std::size_t height = 0;
    std::size_t stride = 0;
};

struct VisualOptions {
    std::size_t max_pixels = 16 * 1024 * 1024;
    std::size_t max_regions = 384;
    std::size_t max_matches = 128;
    std::size_t max_pixel_findings = 256;
    std::size_t tile_size = 64;
    std::uint8_t ink_threshold = 185;
    double min_similarity = 0.92;
};

struct RepeatedScanRegion {
    RasterRectangle first;
    RasterRectangle second;
    double similarity = 0; // Normalized ink-shape similarity, from 0 to 1.
};

struct ScanDuplicates {
    std::vector<RepeatedScanRegion> regions;
    bool complete = true;
};

enum class PixelFindingKind { noise_discontinuity, block_grid_discontinuity };
enum class BlockGridAxis { columns, rows };

struct ScanPixelFinding {
    PixelFindingKind kind;
    RasterRectangle bounds;
    double measured = 0; // Local signal in 8-bit luminance units.
    double neighbor_median = 0;
    std::optional<BlockGridAxis> axis;
    std::optional<int> phase; // Pixel coordinate modulo 8 along the indicated axis.
};

enum class VisualRasterSource { supplied_pixels, decoded_image, embedded_pdf_image, rendered_pdf_page };

struct VisualScanReport {
    std::string sha256; // Source document hash, or packed grayscale pixel hash for a raw view.
    std::optional<std::size_t> page;
    VisualRasterSource source = VisualRasterSource::supplied_pixels;
    std::size_t width = 0;
    std::size_t height = 0;
    bool block_grid_examined = false;
    ScanDuplicates duplicates;
    std::vector<ScanPixelFinding> pixel_findings;
    bool pixel_findings_complete = true;
};

struct PdfScanRaster {
    std::string sha256;
    std::size_t page = 0;
    VisualRasterSource source = VisualRasterSource::rendered_pdf_page;
    std::size_t width = 0;
    std::size_t height = 0;
};

struct PdfScanDuplicateComparison {
    PdfScanRaster reference;
    PdfScanRaster questioned;
    ScanDuplicates duplicates;
};

// All rectangles use top-left raster coordinates with an exclusive right and bottom.
[[nodiscard]] CYDOCLAB_VISUAL_EXPORT VisualScanReport analyze_visual_scan(
    const GrayScanView& scan, const VisualOptions& options = {});

[[nodiscard]] CYDOCLAB_VISUAL_EXPORT VisualScanReport analyze_visual_scan(
    const Document& image, const VisualOptions& options = {});

[[nodiscard]] CYDOCLAB_VISUAL_EXPORT VisualScanReport analyze_pdf_visual_scan(
    const Document& document, std::size_t page, const VisualOptions& options = {}, const PdfRenderOptions& render = {});

// The first rectangle belongs to `reference`, the second to `questioned`.
[[nodiscard]] CYDOCLAB_VISUAL_EXPORT ScanDuplicates compare_visual_scans(
    const GrayScanView& reference, const GrayScanView& questioned, const VisualOptions& options = {});

[[nodiscard]] CYDOCLAB_VISUAL_EXPORT ScanDuplicates compare_visual_scans(
    const Document& reference, const Document& questioned, const VisualOptions& options = {});

[[nodiscard]] CYDOCLAB_VISUAL_EXPORT PdfScanDuplicateComparison compare_pdf_visual_scans(
    const Document& reference, std::size_t reference_page, const Document& questioned, std::size_t questioned_page,
    const VisualOptions& options = {}, const PdfRenderOptions& reference_render = {},
    const PdfRenderOptions& questioned_render = {});

// Views: 0 repeated regions, 1 pixel findings.
[[nodiscard]] CYDOCLAB_VISUAL_EXPORT std::vector<Finding> visual_findings(const VisualScanReport& report);

} // namespace cydoclab

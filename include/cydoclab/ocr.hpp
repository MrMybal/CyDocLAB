#pragma once

#include <cydoclab/findings.hpp>
#include <cydoclab/ocr_export.hpp>
#include <cydoclab/pdf_view.hpp>

#include <map>

namespace cydoclab {

enum class OcrPixelFormat { gray8, rgb24, bgra32 };
enum class OcrLayout { automatic, sparse, single_block };

struct OcrImageView {
    std::span<const std::uint8_t> pixels;
    std::size_t width = 0;
    std::size_t height = 0;
    std::size_t stride = 0; // Bytes per row, including padding.
    OcrPixelFormat format = OcrPixelFormat::gray8;
    int dpi = 0; // Zero allows the engine to estimate it.
};

struct OcrOptions {
    std::filesystem::path model_directory;
    std::string languages = "eng"; // For example, "fra+eng".
    OcrLayout layout = OcrLayout::automatic;
    std::size_t max_pixels = 16 * 1024 * 1024;
    std::size_t max_words = 50'000;
};

struct OcrWord {
    std::string text; // UTF-8.
    RasterRectangle bounds;
    float confidence = 0; // Tesseract scale of 0 to 100.
};

struct OcrResult {
    std::string engine_version;
    std::string languages;
    std::vector<OcrWord> words;
};

[[nodiscard]] CYDOCLAB_OCR_EXPORT OcrResult recognize_text(const OcrImageView& image, const OcrOptions& options);

enum class PdfScanStatus { compared, insufficient_scan_coverage };
enum class PdfScanFinding {
    matches_scan,
    visible_addition,
    visible_replacement,
    hidden_text_mismatch,
    inconclusive
};

struct OcrRegion {
    std::string text;
    std::optional<float> minimum_confidence;
};

struct PdfScanBlock {
    RasterRectangle bounds;
    std::string pdf_text; // UTF-8.
    PdfTextRenderMode render_mode = PdfTextRenderMode::unknown;
    OcrRegion scan;
    OcrRegion rendered;
    double scan_coverage = 0;
    double changed_pixel_fraction = 0; // Fraction of covered pixels with a noticeable change.
    PdfScanFinding finding = PdfScanFinding::inconclusive;
};

struct PdfScanOptions {
    OcrOptions ocr;
    PdfScanLayerOptions view{{.dpi = 216}};
    double min_page_scan_coverage = 0.5;
    double min_block_scan_coverage = 0.75;
    float min_ocr_confidence = 65;
    std::size_t max_blocks = 4'096;
    std::size_t max_compared_pixels = 64 * 1024 * 1024;
};

struct PdfScanComparison {
    std::string sha256;
    std::size_t page = 0;
    std::size_t width = 0;
    std::size_t height = 0;
    double dpi = 0;
    double scan_coverage = 0;
    PdfScanStatus status = PdfScanStatus::insufficient_scan_coverage;
    OcrResult scan;
    OcrResult rendered;
    std::vector<PdfScanBlock> blocks;
};

// Compares native PDF text with OCR of the image objects and the fully rendered page.
[[nodiscard]] CYDOCLAB_OCR_EXPORT PdfScanComparison compare_pdf_scan(
    const Document& document, std::size_t page, const PdfScanOptions& options);

// Explicit read-only paths keyed by Tesseract language name (e.g. "eng"). If supplied,
// these files are used instead of model_directory, even when stored in separate folders.
using OcrModelFiles = std::map<std::string, std::filesystem::path, std::less<>>;
[[nodiscard]] CYDOCLAB_OCR_EXPORT PdfScanComparison compare_pdf_scan_with_models(
    const Document& document, std::size_t page, const PdfScanOptions& options, const OcrModelFiles& models);

// View 0 lists the text blocks; `item` is a block index.
[[nodiscard]] CYDOCLAB_OCR_EXPORT std::vector<Finding> ocr_findings(const PdfScanComparison& report);

} // namespace cydoclab

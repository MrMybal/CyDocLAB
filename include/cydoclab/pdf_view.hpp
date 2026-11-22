#pragma once

#include <optional>

#include <cydoclab/document.hpp>
#include <cydoclab/pdfium_export.hpp>

namespace cydoclab {

struct PdfRectangle {
    double left = 0;
    double bottom = 0;
    double right = 0;
    double top = 0;
};

enum class PdfTextRenderMode {
    unknown = -1, fill, stroke, fill_stroke, invisible, fill_clip, stroke_clip, fill_stroke_clip, clip
};

struct PdfCharacter {
    char32_t code_point = 0; // Zero indicates an unavailable Unicode mapping.
    std::optional<PdfRectangle> bounds; // PDF user-space coordinates.
    std::string font;
    double font_size = 0;
    PdfTextRenderMode render_mode = PdfTextRenderMode::unknown;
    bool generated = false; // Spacing or line breaks synthesized by the text engine.
};

struct PdfPageText {
    std::vector<PdfCharacter> characters;
};

struct PdfBitmap {
    std::size_t width = 0;
    std::size_t height = 0;
    std::size_t stride = 0;
    std::vector<std::uint8_t> bgra; // Top row first, opaque white background.
};

struct RasterRectangle {
    int left = 0;
    int top = 0;
    int right = 0; // Exclusive.
    int bottom = 0; // Exclusive.
};

struct PdfScanCharacter {
    char32_t code_point = 0;
    PdfTextRenderMode render_mode = PdfTextRenderMode::unknown;
    std::optional<RasterRectangle> bounds;
};

struct PdfScanLayers {
    PdfBitmap rendered;
    PdfBitmap scan;
    std::vector<std::uint8_t> image_opacity; // One byte per scan pixel, row-major.
    std::vector<PdfScanCharacter> characters;
    std::size_t image_objects = 0;
};

struct PdfTextOptions {
    std::string password;
    std::size_t max_characters = 200'000;
};

struct PdfRenderOptions {
    std::string password;
    double dpi = 144;
    std::size_t max_pixels = 16 * 1024 * 1024;
};

struct PdfScanLayerOptions {
    PdfRenderOptions render;
    std::size_t max_characters = 200'000;
    std::size_t max_page_objects = 50'000;
};

// The PDFium module numbers pages from 1.
[[nodiscard]] CYDOCLAB_PDFIUM_EXPORT PdfPageText extract_pdf_page_text(
    const Document& document, std::size_t page, const PdfTextOptions& options = {});

[[nodiscard]] CYDOCLAB_PDFIUM_EXPORT PdfBitmap render_pdf_page(
    const Document& document, std::size_t page, const PdfRenderOptions& options = {});

// Returns the original pixel grid for a single, opaque scan image covering almost the entire page.
[[nodiscard]] CYDOCLAB_PDFIUM_EXPORT std::optional<PdfBitmap> read_pdf_scan_image(
    const Document& document, std::size_t page, const PdfRenderOptions& options = {});

// Both images use the same crop, rotation, and device coordinates.
[[nodiscard]] CYDOCLAB_PDFIUM_EXPORT PdfScanLayers read_pdf_scan_layers(
    const Document& document, std::size_t page, const PdfScanLayerOptions& options = {});

} // namespace cydoclab

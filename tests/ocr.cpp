#include <cydoclab/ocr.hpp>

#include <algorithm>
#include <array>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string_view>

using namespace cydoclab;

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

template <typename Callable>
void require_error(ErrorCode code, Callable call) {
    try {
        call();
    } catch (const Error& error) {
        require(error.code() == code, error.what());
        return;
    }
    throw std::runtime_error("Expected an error from the library");
}

std::string stream(std::string_view content, std::string attributes = {}) {
    return "<< /Length " + std::to_string(content.size()) + ' ' + attributes + " >>\nstream\n" +
        std::string(content) + "\nendstream";
}

Document make_pdf(const std::string& content, const PdfBitmap* image = nullptr, bool small_image = false,
                  bool rotated = false) {
    std::vector<std::string> objects{
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 440 330] /Contents 5 0 R /Resources "
        "<< /Font << /F1 4 0 R >>" + std::string(image ? " /XObject << /Scan 6 0 R >> >>" : " >>") +
            (rotated ? " /Rotate 90 >>" : " >>"),
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>",
        stream((image ? "/Scan Do\n" : "") + content)
    };
    if (image) {
        const std::string drawing = small_image ? "q 55 0 0 42 8 8 cm /Image Do Q\n" : "q 440 0 0 330 0 0 cm /Image Do Q\n";
        objects.push_back(stream(drawing, "/Type /XObject /Subtype /Form /BBox [0 0 440 330] "
                                          "/Resources << /XObject << /Image 7 0 R >> >>"));
        std::string pixels(image->width * image->height, '\0');
        for (std::size_t index = 0; index < pixels.size(); ++index) {
            pixels[index] = static_cast<char>(image->bgra[4 * index]);
        }
        objects.push_back(stream(pixels, "/Type /XObject /Subtype /Image /ColorSpace /DeviceGray /BitsPerComponent 8 /Width " +
                                        std::to_string(image->width) + " /Height " + std::to_string(image->height)));
    }

    std::string pdf = "%PDF-1.7\n";
    std::ostringstream xref;
    xref << "xref\n0 " << objects.size() + 1 << "\n0000000000 65535 f \n";
    for (std::size_t index = 0; index < objects.size(); ++index) {
        xref << std::setfill('0') << std::setw(10) << pdf.size() << " 00000 n \n";
        pdf += std::to_string(index + 1) + " 0 obj\n" + objects[index] + "\nendobj\n";
    }
    const auto offset = pdf.size();
    pdf += xref.str() + "trailer\n<< /Size " + std::to_string(objects.size() + 1) +
        " /Root 1 0 R >>\nstartxref\n" + std::to_string(offset) + "\n%%EOF\n";
    return Document({pdf.begin(), pdf.end()}, "ocr-fixture.pdf");
}

const PdfScanBlock& find_block(const PdfScanComparison& result, std::string_view text) {
    const auto block = std::ranges::find(result.blocks, text, &PdfScanBlock::pdf_text);
    if (block == result.blocks.end()) {
        throw std::runtime_error("Missing PDF block " + std::string(text));
    }
    return *block;
}

void require_finding(const PdfScanBlock& block, PdfScanFinding finding) {
    if (block.finding != finding) {
        std::ostringstream failure;
        failure << "Unexpected finding " << static_cast<int>(block.finding) << " for [" << block.pdf_text
                << "] with scan [" << block.scan.text << "] and rendered [" << block.rendered.text
                << "], scan coverage " << block.scan_coverage << ", pixel change " << block.changed_pixel_fraction;
        throw std::runtime_error(failure.str());
    }
}

void test_scan(const std::filesystem::path& model_directory) {
    const auto original = make_pdf("BT /F1 22 Tf 45 274 Td (INVOICE SUMMARY) Tj ET\n"
                                   "BT /F1 18 Tf 45 219 Td (ACCOUNT DETAILS) Tj ET\n"
                                   "BT /F1 20 Tf 45 148 Td (TOTAL 1200) Tj ET\n"
                                   "BT /F1 16 Tf 45 67 Td (REFERENCE FILE) Tj ET\n");
    const auto raster = render_pdf_page(original, 1, {.dpi = 144});
    OcrOptions ocr{.model_directory = model_directory};
    const auto raw_ocr = recognize_text({raster.bgra, raster.width, raster.height, raster.stride, OcrPixelFormat::bgra32, 144}, ocr);
    require(!raw_ocr.engine_version.empty() && std::ranges::any_of(raw_ocr.words, [](const auto& word) {
        return word.text == "1200" && word.confidence >= 65 && word.bounds.right > word.bounds.left;
    }), "Standalone raster OCR did not recover the original amount");

    PdfScanOptions options{.ocr = ocr};
    const auto scan = make_pdf("BT /F1 22 Tf 45 274 Td 3 Tr (INVOICE SUMMARY) Tj ET\n"
                               "BT /F1 20 Tf 45 148 Td 3 Tr (TOTAL 1200) Tj ET\n"
                               "q 1 g 40 140 180 33 re f Q\n"
                               "BT /F1 20 Tf 45 148 Td 0 Tr (TOTAL 1800) Tj ET\n"
                               "BT /F1 19 Tf 45 104 Td (APPROVED) Tj ET\n"
                               "BT /F1 16 Tf 45 67 Td 3 Tr (REFERENCE COPY) Tj ET\n", &raster);
    const auto result = compare_pdf_scan(scan, 1, options);
    require(result.status == PdfScanStatus::compared && result.scan_coverage > 0.99, "Missing full-page scan coverage");
    require(result.sha256 == scan.digest() && result.dpi == options.view.render.dpi, "Missing report provenance");
    require_finding(find_block(result, "INVOICE SUMMARY"), PdfScanFinding::matches_scan);
    require_finding(find_block(result, "TOTAL 1200"), PdfScanFinding::matches_scan);
    const auto& replacement = find_block(result, "TOTAL 1800");
    require_finding(replacement, PdfScanFinding::visible_replacement);
    require(replacement.scan.text == "TOTAL 1200" && replacement.rendered.text == "TOTAL 1800",
            "Comparison should preserve the prior text and the displayed text");
    require(replacement.bounds.top > 400 && replacement.bounds.bottom < 580, "Replacement has the wrong pixel coordinates");
    require_finding(find_block(result, "APPROVED"), PdfScanFinding::visible_addition);
    require_finding(find_block(result, "REFERENCE COPY"), PdfScanFinding::hidden_text_mismatch);

    PdfScanOptions without_models;
    require(compare_pdf_scan(original, 1, without_models).status == PdfScanStatus::insufficient_scan_coverage,
            "An ordinary native PDF should not require OCR models");
    const auto logo = make_pdf("BT /F1 20 Tf 45 148 Td (NATIVE TEXT) Tj ET\n", &raster, true);
    require(compare_pdf_scan(logo, 1, without_models).scan_coverage < 0.05, "A small image is not a full-page scan");
    const auto rotated = make_pdf("BT /F1 22 Tf 45 274 Td (INVOICE SUMMARY) Tj ET\n", &raster, false, true);
    const auto rotated_layers = read_pdf_scan_layers(rotated, 1, {.render = {.dpi = 72}});
    require(rotated_layers.scan.width == 330 && rotated_layers.scan.height == 440 && rotated_layers.image_objects == 1,
            "The isolated scan and the page should share the rotated dimensions");
    require(std::ranges::any_of(rotated_layers.characters, [](const auto& c) {
        return c.code_point == U'I' && c.bounds && c.bounds->left > 255 && c.bounds->top < 80;
    }), "Positioned text should use the same rotated coordinates as the raster");

    options.min_ocr_confidence = 100;
    const auto uncertain = compare_pdf_scan(scan, 1, options);
    require_finding(find_block(uncertain, "TOTAL 1800"), PdfScanFinding::inconclusive);
    require_finding(find_block(uncertain, "APPROVED"), PdfScanFinding::inconclusive);

    const std::array<std::uint8_t, 1> tiny_image{0};
    require_error(ErrorCode::invalid_argument, [&] { (void)recognize_text({tiny_image, 2, 2, 2}, ocr); });
    ocr.languages = "missing_cydoclab_fixture_model";
    require_error(ErrorCode::io, [&] { (void)recognize_text({tiny_image, 1, 1, 1}, ocr); });
}

void test_french(const std::filesystem::path& model_directory) {
    if (!std::filesystem::is_regular_file(model_directory / "fra.traineddata")) {
        return;
    }
    const auto original = make_pdf("BT /F1 24 Tf 45 230 Td (R\\311F\\311RENCE) Tj ET\n");
    const auto raster = render_pdf_page(original, 1, {.dpi = 144});
    const auto scan = make_pdf("BT /F1 24 Tf 45 230 Td 3 Tr (r\\351f\\351rence) Tj ET\n", &raster);
    PdfScanOptions options{.ocr = {.model_directory = model_directory, .languages = "fra", .layout = OcrLayout::single_block}};
    const auto comparison = compare_pdf_scan(scan, 1, options);
    require_finding(find_block(comparison, "r\xc3\xa9" "f\xc3\xa9rence"), PdfScanFinding::matches_scan);
}

} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "Expected the tessdata directory argument");
        const auto model_directory = std::filesystem::path(argv[1]);
        test_scan(model_directory);
        test_french(model_directory);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

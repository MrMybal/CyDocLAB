#include <cydoclab/cydoclab.hpp>
#ifdef CYDOCLAB_TEST_PDFIUM
#include <cydoclab/pdf_view.hpp>
#endif

#include <algorithm>
#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string_view>
#include <vector>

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

std::string entry(std::size_t offset) {
    std::ostringstream line;
    line << std::setfill('0') << std::setw(10) << offset << " 00000 n \n";
    return line.str();
}

std::string example_pdf(bool incremental) {
    const std::string content = "BT /F1 14 Tf 20 30 Td (Visible) Tj 3 Tr 0 30 Td (Hidden) Tj ET\n";
    const std::array<std::string, 7> objects{
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 1 /Kids [3 0 R] /Resources << /Font << /F1 4 0 R >> >> >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Contents 5 0 R /Annots [6 0 R] >>",
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
        "<< /Length " + std::to_string(content.size()) + " /Label (Original) >>\nstream\n" + content + "endstream",
        "<< /Type /Annot /Subtype /Link /Rect [0 0 10 10] /A << /S /URI /URI (https://example.invalid) >> >>",
        "(Original extra object)"
    };
    std::string pdf = "%PDF-1.7\n";
    std::string xref = "xref\n0 8\n0000000000 65535 f \n";
    for (std::size_t index = 0; index < objects.size(); ++index) {
        xref += entry(pdf.size());
        pdf += std::to_string(index + 1) + " 0 obj\n" + objects[index] + "\nendobj\n";
    }
    const auto previous = pdf.size();
    pdf += xref + "trailer\n<< /Size 8 /Root 1 0 R >>\nstartxref\n" + std::to_string(previous) + "\n%%EOF\n";
    if (incremental) {
        const auto object5 = pdf.size();
        pdf += "5 0 obj\n<< /Length 2 /Label (Revised) >>\nstream\nQ\nendstream\n";
        const auto object8 = pdf.size();
        pdf += "8 0 obj\n<< /Type /Sig /ByteRange [0 42 80 12] /Contents <0000> >>\nendobj\n";
        const auto current = pdf.size();
        pdf += "xref\n5 1\n" + entry(object5) + "7 2\n0000000000 00001 f \n" + entry(object8) +
            "trailer\n<< /Size 9 /Root 1 0 R /Prev " + std::to_string(previous) + ">>\nstartxref\n" +
            std::to_string(current) + "\n%%EOF\n";
    }
    return pdf;
}

void test_pdf() {
    const auto base = example_pdf(false);
    const auto bytes = example_pdf(true);
    const Document document({bytes.begin(), bytes.end()}, "sample.pdf");
    const auto report = inspect_pdf(document);
    require(report.sha256 == document.digest(), "Report should identify the analyzed bytes");
    require(report.revision_history_complete && report.revisions.size() == 2, "Expected two PDF revisions");
    require(report.revisions[0].end_offset == base.size(), "Incorrect original revision boundary");
    require(report.revisions[1].end_offset == bytes.size(), "Incorrect latest revision boundary");
    require(report.revisions[0].added.size() == 7, "Expected seven objects in the original xref");
    require(report.revisions[1].added == std::vector<PdfObjectRef>{{8, 0}}, "Expected added object 8");
    require(report.revisions[1].replaced == std::vector<PdfObjectRef>{{5, 0}}, "Expected replaced object 5");
    require(report.revisions[1].removed == std::vector<PdfObjectRef>{{7, 0}}, "Expected removed object 7");
    require(report.pages.size() == 1 && report.pages[0].fonts.size() == 1, "Expected one inherited font");
    require(report.pages[0].fonts[0].base_font == "/Helvetica" && !report.pages[0].fonts[0].embedded,
            "Wrong font information");
    require(report.pages[0].contents == std::vector<PdfObjectRef>{{5, 0}}, "Expected page content object");
    require(report.signatures.size() == 1 && report.signatures[0].byte_range.size() == 4, "Missing signature declaration");
    require(std::ranges::any_of(report.indicators, [](const auto& item) {
        return item.kind == PdfIndicatorKind::uri && item.object == PdfObjectRef{6, 0} &&
            item.path == "/A/URI" && item.target == "https://example.invalid";
    }), "Missing link action evidence");

    require(read_pdf_object(document, {5, 0}, {}, 0).syntax.find("Original") != std::string::npos,
            "Wrong historical object contents");
    require(read_pdf_object(document, {5, 0}).syntax.find("Revised") != std::string::npos,
            "Wrong current object contents");
    require_error(ErrorCode::invalid_argument, [&] { (void)read_pdf_object(document, {7, 0}); });
    require_error(ErrorCode::invalid_argument, [&] { (void)read_pdf_object(document, {5, 0}, {}, 2); });
    PdfOptions limits;
    limits.max_revisions = 1;
    limits.max_indicator_nodes = 1;
    limits.max_object_bytes = 8;
    const auto partial = inspect_pdf(document, limits);
    require(!partial.revision_history_complete && partial.revisions.size() == 1, "Revision limit not reflected");
    require(!partial.indicator_search_complete, "Indicator limit not reflected");
    require(read_pdf_object(document, {5, 0}, limits).truncated, "Object preview limit not reflected");
    limits.max_objects = 1;
    require_error(ErrorCode::limit, [&] { (void)inspect_pdf(document, limits); });
}

std::string single_revision(const std::vector<std::string>& objects) {
    std::string pdf = "%PDF-1.7\n";
    std::string xref = "xref\n0 " + std::to_string(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (std::size_t index = 0; index < objects.size(); ++index) {
        xref += entry(pdf.size());
        pdf += std::to_string(index + 1) + " 0 obj\n" + objects[index] + "\nendobj\n";
    }
    const auto start = pdf.size();
    return pdf + xref + "trailer\n<< /Size " + std::to_string(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n" +
        std::to_string(start) + "\n%%EOF\n";
}

void test_pdf_hardening() {
    // Bytes before %PDF- shift every position written in the file.
    const std::string prefix(600, 'x');
    const auto base = example_pdf(false);
    const auto shifted = prefix + "\n" + example_pdf(true);
    const Document document({shifted.begin(), shifted.end()}, "prefixed.pdf");
    const auto report = inspect_pdf(document);
    require(report.revision_history_complete && report.revisions.size() == 2, "Prefixed PDF should keep two revisions");
    require(report.revisions[0].end_offset == prefix.size() + 1 + base.size(), "Wrong prefixed original boundary");
    require(report.revisions[1].end_offset == shifted.size(), "Wrong prefixed latest boundary");
    require(report.revisions[0].xref_offset < report.revisions[0].end_offset &&
            report.revisions[0].xref_offset > prefix.size(), "Revision xref offsets should be file positions");
    require(read_pdf_object(document, {5, 0}, {}, 0).syntax.find("Original") != std::string::npos,
            "Wrong prefixed historical object");

    // A page written as a direct dictionary must still be searched for active content.
    const auto direct = single_revision({
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 1 /Kids [<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] "
        "/AA << /O << /S /JavaScript /JS (app.alert) >> >> >>] >>",
    });
    const auto page_report = inspect_pdf(Document({direct.begin(), direct.end()}, "direct-page.pdf"));
    require(page_report.indicator_search_complete, "The indicator search should complete");
    require(std::ranges::any_of(page_report.indicators, [](const auto& item) {
        return item.kind == PdfIndicatorKind::javascript;
    }), "JavaScript on a direct page dictionary was missed");
    require(std::ranges::any_of(page_report.warnings, [](const auto& warning) {
        return warning.find("not an indirect object") != std::string::npos;
    }), "A direct page should be reported");
}

#ifdef CYDOCLAB_TEST_PDFIUM
void test_pdf_view() {
    const auto bytes = example_pdf(false);
    const Document document({bytes.begin(), bytes.end()});
    const auto text = extract_pdf_page_text(document, 1);
    require(std::ranges::any_of(text.characters, [](const auto& item) {
        return item.code_point == U'V' && item.bounds && item.font_size == 14 && !item.font.empty()
            && item.render_mode == PdfTextRenderMode::fill;
    }), "Expected positioned visible text");
    require(std::ranges::any_of(text.characters, [](const auto& item) {
        return item.code_point == U'H' && item.render_mode == PdfTextRenderMode::invisible;
    }), "Expected text in invisible rendering mode");
    require_error(ErrorCode::limit, [&] { (void)extract_pdf_page_text(document, 1, {.max_characters = 1}); });
    require_error(ErrorCode::invalid_argument, [&] { (void)render_pdf_page(document, 0); });
    require_error(ErrorCode::limit, [&] { (void)render_pdf_page(document, 1, {.max_pixels = 1}); });
    const auto bitmap = render_pdf_page(document, 1, {.dpi = 72});
    require(bitmap.width == 300 && bitmap.height == 300 && bitmap.stride == 1200, "Unexpected bitmap dimensions");
    require(bitmap.bgra.size() == 360'000 && bitmap.bgra[0] == 255, "Unexpected BGRA output");
    require(std::ranges::any_of(bitmap.bgra, [](auto channel) { return channel < 128; }), "Expected non-white text pixels");
}
#endif

void test_input_and_models() {
    const std::vector<std::uint8_t> abc{'a', 'b', 'c'};
    constexpr std::string_view digest = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    require(sha256(abc) == digest, "Incorrect SHA-256 for abc");
    require(sha256({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
            "Incorrect SHA-256 for empty input");
    require_error(ErrorCode::limit, [&] { (void)Document(abc, "abc", {2}); });
    require_error(ErrorCode::unsupported, [&] { (void)inspect_pdf(Document(abc)); });

    const auto path = std::filesystem::path("cydoclab-model-test.bin");
    {
        std::ofstream output(path, std::ios::binary);
        output << "abc";
        require(static_cast<bool>(output), "Unable to write model fixture");
    }
    require(Document::open(path).digest() == digest, "Unable to open a local file");
    ModelAsset model{"test", "1", "https://example.invalid/test.bin", std::string(digest), "Apache-2.0"};
    verify_model_file(model, path, {3});
    require(read_verified_model(model, path, {3}) == abc, "Verified model bytes differ");
    require_error(ErrorCode::limit, [&] { (void)read_verified_model(model, path, {2}); });
    model.sha256[0] = 'a';
    require_error(ErrorCode::integrity, [&] { (void)read_verified_model(model, path, {3}); });
    require_error(ErrorCode::integrity, [&] { verify_model_file(model, path, {3}); });
    std::filesystem::remove(path);
}

} // namespace

int main() {
    try {
        test_input_and_models();
        test_pdf();
        test_pdf_hardening();
#ifdef CYDOCLAB_TEST_PDFIUM
        test_pdf_view();
#endif
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

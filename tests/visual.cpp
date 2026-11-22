#include <cydoclab/visual.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string_view>

using namespace cydoclab;

namespace {

struct Point { double x; double y; };

struct Image {
    std::size_t width;
    std::size_t height;
    std::vector<std::uint8_t> pixels;

    Image(std::size_t w, std::size_t h, std::uint8_t value = 245) : width(w), height(h), pixels(w * h, value) {}
    [[nodiscard]] GrayScanView view() const { return {pixels, width, height, width}; }
};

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

void line(Image& image, Point start, Point end, int radius = 2, std::uint8_t color = 40) {
    const auto steps = static_cast<int>(std::ceil(std::hypot(end.x - start.x, end.y - start.y))) * 2;
    for (int step = 0; step <= steps; ++step) {
        const auto fraction = steps > 0 ? static_cast<double>(step) / steps : 0.0;
        const auto x = static_cast<int>(std::lround(std::lerp(start.x, end.x, fraction)));
        const auto y = static_cast<int>(std::lround(std::lerp(start.y, end.y, fraction)));
        for (int row = y - radius; row <= y + radius; ++row) {
            for (int column = x - radius; column <= x + radius; ++column) {
                if (row >= 0 && column >= 0 && row < static_cast<int>(image.height) && column < static_cast<int>(image.width) &&
                    (row - y) * (row - y) + (column - x) * (column - x) <= radius * radius) {
                    image.pixels[static_cast<std::size_t>(row) * image.width + column] = color;
                }
            }
        }
    }
}

void signature(Image& image, Point origin, double scale = 1, double angle = 0, std::uint8_t color = 40) {
    constexpr std::array<Point, 23> shape{{
        {0, 27}, {12, 23}, {25, 7}, {30, 2}, {34, 14}, {32, 30}, {26, 40}, {19, 35},
        {23, 25}, {39, 19}, {47, 13}, {54, 17}, {48, 32}, {43, 33}, {54, 25}, {65, 20},
        {70, 31}, {79, 15}, {85, 11}, {89, 23}, {99, 20}, {108, 17}, {123, 12}
    }};
    const auto sine = std::sin(angle);
    const auto cosine = std::cos(angle);
    const auto transform = [&](Point p) -> Point {
        return {origin.x + scale * (cosine * p.x - sine * p.y), origin.y + scale * (sine * p.x + cosine * p.y)};
    };
    for (std::size_t index = 1; index < shape.size(); ++index) {
        line(image, transform(shape[index - 1]), transform(shape[index]), 2, color);
    }
}

void logo(Image& image, Point origin) {
    line(image, origin, {origin.x + 36, origin.y});
    line(image, {origin.x + 36, origin.y}, {origin.x + 18, origin.y + 29});
    line(image, {origin.x + 18, origin.y + 29}, origin);
}

bool near(const RasterRectangle& box, Point location, double error = 9) {
    return std::abs(box.left - location.x) <= error && std::abs(box.top - location.y) <= error;
}

bool has_pair(const ScanDuplicates& report, Point a, Point b, bool oriented = false) {
    return std::ranges::any_of(report.regions, [&](const auto& pair) {
        return (near(pair.first, a) && near(pair.second, b)) || (!oriented && near(pair.first, b) && near(pair.second, a));
    });
}

Document make_pgm(const Image& gray) {
    const auto header = "P5\n" + std::to_string(gray.width) + ' ' + std::to_string(gray.height) + "\n255\n";
    std::vector<std::uint8_t> bytes(header.begin(), header.end());
    bytes.insert(bytes.end(), gray.pixels.begin(), gray.pixels.end());
    return Document(std::move(bytes), "scan.pgm");
}

std::string stream(std::string_view bytes, const std::string& attributes = {}) {
    return "<< /Length " + std::to_string(bytes.size()) + ' ' + attributes + " >>\nstream\n" + std::string(bytes) + "\nendstream";
}

Document make_pdf(const Image& gray, bool native_image = true) {
    const auto width = std::to_string(gray.width);
    const auto height = std::to_string(gray.height);
    const std::string content = "q " + (native_image ? width : std::to_string(gray.width / 2)) + " 0 0 " +
        (native_image ? height : std::to_string(gray.height / 2)) + " 0 0 cm /Scan Do Q\n";
    const std::string_view pixels(reinterpret_cast<const char*>(gray.pixels.data()), gray.pixels.size());
    const std::array<std::string, 5> objects{
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + width + ' ' + height +
            "] /Contents 4 0 R /Resources << /XObject << /Scan 5 0 R >> >> >>",
        stream(content),
        stream(pixels, "/Type /XObject /Subtype /Image /ColorSpace /DeviceGray /BitsPerComponent 8 /Width " + width + " /Height " + height)
    };
    std::string pdf = "%PDF-1.7\n";
    std::ostringstream xref;
    xref << "xref\n0 6\n0000000000 65535 f \n";
    for (std::size_t index = 0; index < objects.size(); ++index) {
        xref << std::setfill('0') << std::setw(10) << pdf.size() << " 00000 n \n";
        pdf += std::to_string(index + 1) + " 0 obj\n" + objects[index] + "\nendobj\n";
    }
    const auto trailer = "trailer\n<< /Size 6 /Root 1 0 R >>\nstartxref\n" + std::to_string(pdf.size()) + "\n%%EOF\n";
    pdf += xref.str() + trailer;
    return Document({pdf.begin(), pdf.end()}, "flattened.pdf");
}

void test_duplicates() {
    Image scan(520, 416);
    signature(scan, {27, 45});
    signature(scan, {287, 144}, 1, 0, 95);
    logo(scan, {36, 294});
    logo(scan, {347, 306});
    line(scan, {34, 255}, {482, 255}, 1);
    line(scan, {34, 272}, {482, 272}, 1);

    const auto report = analyze_visual_scan(scan.view());
    require(report.duplicates.complete && report.width == scan.width && report.height == scan.height &&
            report.sha256 == sha256(scan.pixels), "The report should identify its input raster");
    require(has_pair(report.duplicates, {27, 45}, {287, 144}), "Failed to localize the repeated signature");
    require(has_pair(report.duplicates, {36, 294}, {347, 306}), "Repeated logos should remain recognizable as neutral duplicates");
    require(report.duplicates.regions.size() == 2, "Repeated straight rules should not be reported as ink-shape duplicates");

    const auto image = make_pgm(scan);
    const auto standalone = analyze_visual_scan(image);
    require(standalone.source == VisualRasterSource::decoded_image && standalone.sha256 == image.digest() &&
            has_pair(standalone.duplicates, {27, 45}, {287, 144}), "The file decoder should preserve region coordinates");

    Image questioned(495, 380, 238);
    signature(questioned, {183, 103}, 1.12, 0.08, 70);
    const auto comparison = compare_visual_scans(image, make_pgm(questioned));
    require(has_pair(comparison, {27, 45}, {180, 108}, true), "Failed to match the resized and rotated signature across scans");
    require(std::ranges::none_of(comparison.regions, [](const auto& pair) { return pair.first.top > 250; }),
            "An unrelated logo should not match the signature");

    const auto limited = analyze_visual_scan(scan.view(), {.max_matches = 1});
    require(!limited.duplicates.complete && limited.duplicates.regions.size() == 1, "The duplicate limit should be reported");
    require_error(ErrorCode::limit, [&] { (void)analyze_visual_scan(scan.view(), {.max_pixels = 32}); });
    require_error(ErrorCode::invalid_argument, [&] { (void)analyze_visual_scan({scan.pixels, 520, 416, 12}); });

    const auto pdf = make_pdf(scan);
    const auto embedded = analyze_pdf_visual_scan(pdf, 1, {}, {.dpi = 144});
    require(embedded.source == VisualRasterSource::embedded_pdf_image && embedded.page == 1 &&
            embedded.width == scan.width && embedded.height == scan.height && embedded.block_grid_examined &&
            has_pair(embedded.duplicates, {27, 45}, {287, 144}), "Flattened PDF analysis should use the native image grid");
    const auto questioned_pdf = make_pdf(questioned);
    const auto pdf_comparison = compare_pdf_visual_scans(pdf, 1, questioned_pdf, 1);
    require(pdf_comparison.reference.sha256 == pdf.digest() && pdf_comparison.questioned.sha256 == questioned_pdf.digest() &&
            pdf_comparison.reference.width == scan.width && pdf_comparison.questioned.width == questioned.width &&
            has_pair(pdf_comparison.duplicates, {27, 45}, {180, 108}, true), "Expected localized signature evidence across two PDFs");
    const auto fallback = analyze_pdf_visual_scan(make_pdf(scan, false), 1, {}, {.dpi = 72});
    require(fallback.source == VisualRasterSource::rendered_pdf_page && !fallback.block_grid_examined,
            "A page render should suppress native block-grid measurements");
}

void test_pixels() {
    Image grain(384, 384);
    std::uint32_t random = 74231;
    for (std::size_t y = 0; y < grain.height; ++y) {
        for (std::size_t x = 0; x < grain.width; ++x) {
            random = random * 1664525u + 1013904223u;
            const bool different = x >= 128 && x < 192 && y >= 128 && y < 192;
            const int amplitude = different ? 12 : 2;
            grain.pixels[y * grain.width + x] = static_cast<std::uint8_t>(234 +
                static_cast<int>((random >> 16) % (2 * amplitude + 1)) - amplitude);
        }
    }
    const auto grain_report = analyze_visual_scan(grain.view());
    require(std::ranges::any_of(grain_report.pixel_findings, [](const auto& finding) {
        return finding.kind == PixelFindingKind::noise_discontinuity && finding.bounds.left == 128 &&
            finding.bounds.top == 128 && finding.measured > finding.neighbor_median;
    }), "Expected a localized discontinuity in paper grain");

    Image grid(384, 384);
    for (std::size_t y = 0; y < grid.height; ++y) {
        for (std::size_t x = 0; x < grid.width; ++x) {
            const bool different = x >= 128 && x < 192 && y >= 128 && y < 192;
            const auto coordinate = different ? x + 5 : x;
            grid.pixels[y * grid.width + x] = (coordinate / 8) % 2 == 0 ? 243 : 229;
        }
    }
    const auto grid_report = analyze_visual_scan(grid.view());
    require(std::ranges::any_of(grid_report.pixel_findings, [](const auto& finding) {
        return finding.kind == PixelFindingKind::block_grid_discontinuity && finding.bounds.left == 128 &&
            finding.bounds.top == 128 && finding.axis == BlockGridAxis::columns && finding.phase == 3;
    }), "Expected a localized shift in the 8-pixel block pattern");

    for (std::size_t y = 0; y < grid.height; ++y) {
        for (std::size_t x = 0; x < grid.width; ++x) {
            grid.pixels[y * grid.width + x] = (x / 8) % 2 == 0 ? 243 : 229;
        }
    }
    const auto uniform = analyze_visual_scan(grid.view());
    require(uniform.block_grid_examined && uniform.pixel_findings.empty() && uniform.duplicates.regions.empty(),
            "A consistent block grid should not imply a localized edit");
}

} // namespace

int main() {
    try {
        test_duplicates();
        test_pixels();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

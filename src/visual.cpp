#include <cydoclab/visual.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>

#include "visual_detail.hpp"

namespace cydoclab {
namespace {

void validate(const VisualOptions& options) {
    if (options.tile_size < 32 || options.tile_size > 512 || options.ink_threshold == 0 ||
        !(options.min_similarity >= 0 && options.min_similarity <= 1)) {
        throw Error(ErrorCode::invalid_argument, "Scan tile size, ink threshold, or similarity is out of range");
    }
}

std::size_t pixel_limit(const VisualOptions& options) {
    return std::min(options.max_pixels, cyimagelab::Limits{}.max_pixels);
}

void check_size(std::size_t width, std::size_t height, const VisualOptions& options) {
    if (width == 0 || height == 0) {
        throw Error(ErrorCode::invalid_argument, "Scan dimensions must be positive");
    }
    if (width > pixel_limit(options) / height) {
        throw Error(ErrorCode::limit, "Scan exceeds the configured pixel limit");
    }
}

void check_view(const GrayScanView& scan, const VisualOptions& options) {
    check_size(scan.width, scan.height, options);
    if (scan.stride < scan.width || scan.pixels.size() < scan.width ||
        scan.height - 1 > (scan.pixels.size() - scan.width) / scan.stride) {
        throw Error(ErrorCode::invalid_argument, "Scan buffer is smaller than its dimensions");
    }
}

cyimagelab::Pixels gray_pixels(std::size_t width, std::size_t height, std::vector<std::uint8_t> pixels) {
    return {width, height, 1, std::move(pixels), {"Y"}, 0, {}, {}};
}

GrayScanView view_of(const cyimagelab::Pixels& gray) {
    return {std::get<std::vector<std::uint8_t>>(gray.samples), gray.width, gray.height, gray.width};
}

ErrorCode error_code(cyimagelab::ErrorCode code) {
    switch (code) {
    case cyimagelab::ErrorCode::invalid_argument: return ErrorCode::invalid_argument;
    case cyimagelab::ErrorCode::io: return ErrorCode::io;
    case cyimagelab::ErrorCode::unsupported:
    case cyimagelab::ErrorCode::unavailable: return ErrorCode::unsupported;
    case cyimagelab::ErrorCode::malformed: return ErrorCode::malformed;
    case cyimagelab::ErrorCode::limit: return ErrorCode::limit;
    case cyimagelab::ErrorCode::integrity: return ErrorCode::integrity;
    }
    return ErrorCode::malformed;
}

template <typename Sample>
unsigned sample8(Sample value) {
    if constexpr (std::is_same_v<Sample, std::uint16_t>) {
        return (static_cast<unsigned>(value) + 128) / 257;
    } else if constexpr (std::is_same_v<Sample, float>) {
        return std::isfinite(value) ? static_cast<unsigned>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)) : 255u;
    } else {
        return value;
    }
}

unsigned gray_value(unsigned red, unsigned green, unsigned blue) {
    return (77 * red + 150 * green + 29 * blue + 128) / 256;
}

cyimagelab::Pixels decode_gray(const Document& document, const VisualOptions& options) {
    try {
        cyimagelab::Limits limits;
        limits.max_pixels = pixel_limit(options);
        const auto bytes = document.bytes();
        const cyimagelab::Image image({bytes.begin(), bytes.end()}, document.name(), limits);
        auto decoded = cyimagelab::Engine{}.decode(image, {.limits = limits});
        check_size(decoded.width, decoded.height, options);
        if (decoded.channels < 1 || decoded.channels > 4) {
            throw Error(ErrorCode::unsupported, "Unsupported scan channel layout");
        }
        if (decoded.channels == 1 && std::holds_alternative<std::vector<std::uint8_t>>(decoded.samples)) {
            return decoded;
        }
        std::vector<std::uint8_t> gray(decoded.width * decoded.height);
        std::visit([&](const auto& samples) {
            for (std::size_t index = 0; index < gray.size(); ++index) {
                const auto offset = index * decoded.channels;
                const auto value = decoded.channels < 3 ? sample8(samples[offset]) :
                    gray_value(sample8(samples[offset]), sample8(samples[offset + 1]), sample8(samples[offset + 2]));
                const auto alpha = decoded.channels % 2 == 0 ? sample8(samples[offset + decoded.channels - 1]) : 255u;
                gray[index] = static_cast<std::uint8_t>((value * alpha + 255 * (255 - alpha) + 127) / 255);
            }
        }, decoded.samples);
        return gray_pixels(decoded.width, decoded.height, std::move(gray));
    } catch (const cyimagelab::Error& error) {
        throw Error(error_code(error.code()), error.what());
    }
}

cyimagelab::Pixels bitmap_gray(const PdfBitmap& bitmap, const VisualOptions& options) {
    check_size(bitmap.width, bitmap.height, options);
    std::vector<std::uint8_t> gray(bitmap.width * bitmap.height);
    for (std::size_t y = 0; y < bitmap.height; ++y) {
        for (std::size_t x = 0; x < bitmap.width; ++x) {
            const auto* source = bitmap.bgra.data() + y * bitmap.stride + x * 4;
            gray[y * bitmap.width + x] = static_cast<std::uint8_t>(gray_value(source[2], source[1], source[0]));
        }
    }
    return gray_pixels(bitmap.width, bitmap.height, std::move(gray));
}

struct PdfScanInput {
    cyimagelab::Pixels gray;
    PdfScanRaster raster;
};

PdfScanInput read_pdf_gray(const Document& document, std::size_t page, const VisualOptions& options,
                           const PdfRenderOptions& render) {
    auto bounded = render;
    bounded.max_pixels = std::min(bounded.max_pixels, pixel_limit(options));
    auto bitmap = read_pdf_scan_image(document, page, bounded);
    const auto source = bitmap ? VisualRasterSource::embedded_pdf_image : VisualRasterSource::rendered_pdf_page;
    if (!bitmap) {
        bitmap = render_pdf_page(document, page, bounded);
    }
    return {bitmap_gray(*bitmap, options), {document.digest(), page, source, bitmap->width, bitmap->height}};
}

VisualScanReport inspect_gray(const cyimagelab::Pixels& gray, std::string digest, VisualRasterSource source,
                              const VisualOptions& options) {
    const auto scan = view_of(gray);
    VisualScanReport report;
    report.sha256 = std::move(digest);
    report.source = source;
    report.width = scan.width;
    report.height = scan.height;
    report.duplicates = detail::find_scan_duplicates(scan, nullptr, options);
    detail::find_pixel_discontinuities(gray, options, report);
    return report;
}

} // namespace

VisualScanReport analyze_visual_scan(const GrayScanView& scan, const VisualOptions& options) {
    validate(options);
    check_view(scan, options);
    std::vector<std::uint8_t> packed(scan.width * scan.height);
    for (std::size_t y = 0; y < scan.height; ++y) {
        std::copy_n(scan.pixels.data() + y * scan.stride, scan.width, packed.data() + y * scan.width);
    }
    auto digest = sha256(packed);
    return inspect_gray(gray_pixels(scan.width, scan.height, std::move(packed)), std::move(digest),
                        VisualRasterSource::supplied_pixels, options);
}

VisualScanReport analyze_visual_scan(const Document& image, const VisualOptions& options) {
    validate(options);
    return inspect_gray(decode_gray(image, options), image.digest(), VisualRasterSource::decoded_image, options);
}

VisualScanReport analyze_pdf_visual_scan(const Document& document, std::size_t page, const VisualOptions& options,
                                         const PdfRenderOptions& render) {
    validate(options);
    const auto input = read_pdf_gray(document, page, options, render);
    auto report = inspect_gray(input.gray, input.raster.sha256, input.raster.source, options);
    report.page = page;
    return report;
}

ScanDuplicates compare_visual_scans(const GrayScanView& reference, const GrayScanView& questioned,
                                    const VisualOptions& options) {
    validate(options);
    check_view(reference, options);
    check_view(questioned, options);
    return detail::find_scan_duplicates(reference, &questioned, options);
}

ScanDuplicates compare_visual_scans(const Document& reference, const Document& questioned, const VisualOptions& options) {
    validate(options);
    const auto first = decode_gray(reference, options);
    const auto second = decode_gray(questioned, options);
    const auto second_view = view_of(second);
    return detail::find_scan_duplicates(view_of(first), &second_view, options);
}

PdfScanDuplicateComparison compare_pdf_visual_scans(const Document& reference, std::size_t reference_page,
                                                    const Document& questioned, std::size_t questioned_page,
                                                    const VisualOptions& options, const PdfRenderOptions& reference_render,
                                                    const PdfRenderOptions& questioned_render) {
    validate(options);
    auto first = read_pdf_gray(reference, reference_page, options, reference_render);
    auto second = read_pdf_gray(questioned, questioned_page, options, questioned_render);
    const auto second_view = view_of(second.gray);
    auto duplicates = detail::find_scan_duplicates(view_of(first.gray), &second_view, options);
    return {std::move(first.raster), std::move(second.raster), std::move(duplicates)};
}

} // namespace cydoclab

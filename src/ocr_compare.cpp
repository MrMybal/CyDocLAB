#include <cydoclab/ocr.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <numeric>
#include <string_view>
#include <utility>

#include <utf8proc.h>

#include "ocr_detail.hpp"

namespace cydoclab {
namespace {

bool whitespace(utf8proc_int32_t code_point) {
    const auto category = utf8proc_category(code_point);
    return (code_point >= '\t' && code_point <= '\r') ||
        category == UTF8PROC_CATEGORY_ZS || category == UTF8PROC_CATEGORY_ZL || category == UTF8PROC_CATEGORY_ZP;
}

std::string normalized(std::string_view input) {
    utf8proc_uint8_t* output = nullptr;
    const auto size = utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(input.data()),
        static_cast<utf8proc_ssize_t>(input.size()), &output,
        static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_COMPAT | UTF8PROC_COMPOSE | UTF8PROC_CASEFOLD));
    const std::unique_ptr<utf8proc_uint8_t, decltype(&std::free)> owner(output, std::free);
    std::string result;
    for (utf8proc_ssize_t offset = 0; offset < size;) {
        utf8proc_int32_t code_point = 0;
        const auto length = utf8proc_iterate(output + offset, size - offset, &code_point);
        if (length <= 0) {
            return {};
        }
        if (!whitespace(code_point)) {
            result.append(reinterpret_cast<const char*>(output + offset), static_cast<std::size_t>(length));
        }
        offset += length;
    }
    return result;
}

int overlap(int start_a, int end_a, int start_b, int end_b) {
    return std::max(0, std::min(end_a, end_b) - std::max(start_a, start_b));
}

bool near_character(const RasterRectangle& previous, const RasterRectangle& next) {
    const auto min_height = std::min(previous.bottom - previous.top, next.bottom - next.top);
    const auto min_width = std::min(previous.right - previous.left, next.right - next.left);
    const auto horizontal_gap = std::max(previous.left, next.left) - std::min(previous.right, next.right);
    const auto vertical_gap = std::max(previous.top, next.top) - std::min(previous.bottom, next.bottom);
    return (overlap(previous.top, previous.bottom, next.top, next.bottom) >= (min_height + 1) / 2 &&
            horizontal_gap <= 3.0 * min_height) ||
        (overlap(previous.left, previous.right, next.left, next.right) >= (min_width + 1) / 2 &&
         vertical_gap <= 3.0 * min_width);
}

std::vector<PdfScanBlock> group_characters(std::span<const PdfScanCharacter> characters, std::size_t max_blocks) {
    std::vector<PdfScanBlock> blocks;
    PdfScanBlock block;
    RasterRectangle previous;
    bool space = false;
    const auto finish = [&] {
        if (!block.pdf_text.empty()) {
            if (blocks.size() >= max_blocks) {
                throw Error(ErrorCode::limit, "PDF scan comparison exceeds the configured text block limit");
            }
            blocks.push_back(std::move(block));
            block = {};
        }
        space = false;
    };
    for (const auto& character : characters) {
        const auto value = static_cast<utf8proc_int32_t>(character.code_point);
        if (value == '\n' || value == '\r' || value == 0x2028 || value == 0x2029) {
            finish();
            continue;
        }
        if (whitespace(value)) {
            space = true;
            continue;
        }
        std::array<utf8proc_uint8_t, 4> utf8{};
        const auto length = utf8proc_encode_char(value, utf8.data());
        if (!character.bounds || value == 0 || length <= 0 || !utf8proc_codepoint_valid(value)) {
            finish();
            continue;
        }
        const auto box = *character.bounds;
        if (!block.pdf_text.empty() && (block.render_mode != character.render_mode || !near_character(previous, box))) {
            finish();
        }
        if (block.pdf_text.empty()) {
            block.bounds = box;
            block.render_mode = character.render_mode;
        } else {
            block.bounds = {std::min(block.bounds.left, box.left), std::min(block.bounds.top, box.top),
                            std::max(block.bounds.right, box.right), std::max(block.bounds.bottom, box.bottom)};
            if (space) {
                block.pdf_text.push_back(' ');
            }
        }
        block.pdf_text.append(reinterpret_cast<const char*>(utf8.data()), static_cast<std::size_t>(length));
        previous = box;
        space = false;
    }
    finish();
    return blocks;
}

class WordIndex {
public:
    explicit WordIndex(const std::vector<OcrWord>& words) : words_(words), by_top_(words.size()) {
        std::iota(by_top_.begin(), by_top_.end(), std::size_t{0});
        std::ranges::sort(by_top_, {}, [&](std::size_t index) { return words_[index].bounds.top; });
        for (const auto& word : words_) {
            max_height_ = std::max(max_height_, word.bounds.bottom - word.bounds.top);
        }
    }

    OcrRegion read(RasterRectangle bounds) const {
        const auto margin = (bounds.bottom - bounds.top) / 6;
        bounds.top = std::max(0, bounds.top - margin);
        bounds.bottom += margin;
        bounds.left = std::max(0, bounds.left - margin);
        bounds.right += margin;
        const auto first = std::ranges::lower_bound(by_top_, bounds.top - max_height_, {},
            [&](std::size_t index) { return words_[index].bounds.top; });
        std::vector<std::size_t> hits;
        for (auto candidate = first; candidate != by_top_.end(); ++candidate) {
            const auto& box = words_[*candidate].bounds;
            if (box.top >= bounds.bottom) {
                break;
            }
            const auto x_center = std::midpoint(box.left, box.right);
            const auto y_center = std::midpoint(box.top, box.bottom);
            if (x_center >= bounds.left && x_center < bounds.right && y_center >= bounds.top && y_center < bounds.bottom &&
                overlap(bounds.left, bounds.right, box.left, box.right) >= (box.right - box.left + 1) / 2 &&
                overlap(bounds.top, bounds.bottom, box.top, box.bottom) >= (box.bottom - box.top + 1) / 2) {
                hits.push_back(*candidate);
            }
        }

        std::ranges::sort(hits); // Tesseract provides reading order, independent of the spatial index.
        OcrRegion result;
        for (const auto index : hits) {
            const auto& word = words_[index];
            if (!result.text.empty()) {
                result.text.push_back(' ');
            }
            result.text += word.text;
            result.minimum_confidence = std::min(word.confidence, result.minimum_confidence.value_or(100));
        }
        return result;
    }

private:
    const std::vector<OcrWord>& words_;
    std::vector<std::size_t> by_top_;
    int max_height_ = 0;
};

double compare_pixels(PdfScanBlock& block, const PdfScanLayers& layers, std::size_t& remaining) {
    const auto area = static_cast<std::size_t>(block.bounds.right - block.bounds.left) *
        static_cast<std::size_t>(block.bounds.bottom - block.bounds.top);
    if (area > remaining) {
        throw Error(ErrorCode::limit, "PDF scan comparison exceeds the configured pixel comparison budget");
    }
    remaining -= area;
    std::size_t covered = 0;
    std::size_t changed = 0;
    double sum = 0;
    double squares = 0;
    for (int y = block.bounds.top; y < block.bounds.bottom; ++y) {
        for (int x = block.bounds.left; x < block.bounds.right; ++x) {
            const auto pixel = static_cast<std::size_t>(y) * layers.scan.width + static_cast<std::size_t>(x);
            if (layers.image_opacity[pixel] < 128) {
                continue;
            }
            ++covered;
            const auto* scan = layers.scan.bgra.data() + pixel * 4;
            const auto* rendered = layers.rendered.bgra.data() + pixel * 4;
            const auto luma = (29 * scan[0] + 150 * scan[1] + 77 * scan[2]) / 256.0;
            sum += luma;
            squares += luma * luma;
            const auto change = std::max({std::abs(scan[0] - rendered[0]), std::abs(scan[1] - rendered[1]),
                                          std::abs(scan[2] - rendered[2])});
            changed += change >= 24;
        }
    }
    block.scan_coverage = static_cast<double>(covered) / static_cast<double>(area);
    if (covered == 0) {
        return 0;
    }
    const auto count = static_cast<double>(covered);
    block.changed_pixel_fraction = static_cast<double>(changed) / count;
    const auto mean = sum / count;
    return std::sqrt(std::max(0.0, squares / count - mean * mean));
}

PdfScanFinding classify(const PdfScanBlock& block, double base_deviation, const PdfScanOptions& options) {
    if (block.scan_coverage < options.min_block_scan_coverage) {
        return PdfScanFinding::inconclusive;
    }
    const auto native = normalized(block.pdf_text);
    const auto scan = normalized(block.scan.text);
    const bool scan_confident = !scan.empty() && block.scan.minimum_confidence.value_or(-1) >= options.min_ocr_confidence;
    if (native.empty()) {
        return PdfScanFinding::inconclusive;
    }
    if (scan_confident && scan == native) {
        return PdfScanFinding::matches_scan;
    }
    if (block.render_mode == PdfTextRenderMode::invisible || block.render_mode == PdfTextRenderMode::clip) {
        return scan_confident ? PdfScanFinding::hidden_text_mismatch : PdfScanFinding::inconclusive;
    }
    if (block.render_mode == PdfTextRenderMode::unknown || block.changed_pixel_fraction < 0.01 ||
        block.rendered.minimum_confidence.value_or(-1) < options.min_ocr_confidence || normalized(block.rendered.text) != native) {
        return PdfScanFinding::inconclusive;
    }
    if (scan_confident) {
        return PdfScanFinding::visible_replacement;
    }
    if (block.scan.text.empty() && base_deviation <= 12.0) {
        return PdfScanFinding::visible_addition;
    }
    return PdfScanFinding::inconclusive;
}

OcrImageView image_view(const PdfBitmap& image, int dpi) {
    return {image.bgra, image.width, image.height, image.stride, OcrPixelFormat::bgra32, dpi};
}

bool valid_fraction(double value) {
    return value >= 0 && value <= 1;
}

} // namespace

PdfScanComparison compare_pdf_scan(const Document& document, std::size_t page, const PdfScanOptions& options) {
    return compare_pdf_scan_with_models(document, page, options, {});
}

PdfScanComparison compare_pdf_scan_with_models(
    const Document& document, std::size_t page, const PdfScanOptions& options, const OcrModelFiles& models) {
    if (!valid_fraction(options.min_page_scan_coverage) || !valid_fraction(options.min_block_scan_coverage) ||
        !(options.min_ocr_confidence >= 0 && options.min_ocr_confidence <= 100) ||
        !(options.view.render.dpi >= 1 && options.view.render.dpi <= 2400)) {
        throw Error(ErrorCode::invalid_argument, "PDF scan comparison thresholds or resolution are out of range");
    }
    auto view = options.view;
    view.render.max_pixels = std::min(view.render.max_pixels, options.ocr.max_pixels);
    const auto layers = read_pdf_scan_layers(document, page, view);
    PdfScanComparison report;
    report.sha256 = document.digest();
    report.page = page;
    report.width = layers.rendered.width;
    report.height = layers.rendered.height;
    report.dpi = view.render.dpi;
    if (layers.image_opacity.empty()) {
        return report;
    }
    const auto covered = std::ranges::count_if(layers.image_opacity, [](auto opacity) { return opacity >= 128; });
    report.scan_coverage = static_cast<double>(covered) / static_cast<double>(layers.image_opacity.size());
    if (covered == 0 || report.scan_coverage < options.min_page_scan_coverage) {
        return report;
    }

    report.blocks = group_characters(layers.characters, options.max_blocks);
    detail::OcrEngine reader(options.ocr, models);
    const auto dpi = static_cast<int>(std::lround(view.render.dpi));
    report.scan = reader.recognize(image_view(layers.scan, dpi));
    report.rendered = reader.recognize(image_view(layers.rendered, dpi));
    const WordIndex scan_words(report.scan.words);
    const WordIndex rendered_words(report.rendered.words);
    auto pixels_remaining = options.max_compared_pixels;
    for (auto& block : report.blocks) {
        block.scan = scan_words.read(block.bounds);
        block.rendered = rendered_words.read(block.bounds);
        const auto base_deviation = compare_pixels(block, layers, pixels_remaining);
        block.finding = classify(block, base_deviation, options);
    }
    report.status = PdfScanStatus::compared;
    return report;
}

} // namespace cydoclab

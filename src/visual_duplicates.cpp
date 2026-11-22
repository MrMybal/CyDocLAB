#include "visual_detail.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace cydoclab::detail {
namespace {

struct InkGrid {
    int width;
    int height;
    int step;
    std::vector<std::uint8_t> ink;
};

InkGrid sample_ink(const GrayScanView& scan, std::uint8_t threshold) {
    constexpr std::size_t maximum_side = 1600;
    const auto step = (std::max(scan.width, scan.height) + maximum_side - 1) / maximum_side;
    InkGrid grid{static_cast<int>((scan.width + step - 1) / step),
                 static_cast<int>((scan.height + step - 1) / step), static_cast<int>(step), {}};
    grid.ink.resize(static_cast<std::size_t>(grid.width) * grid.height);
    for (int y = 0; y < grid.height; ++y) {
        for (int x = 0; x < grid.width; ++x) {
            const auto left = static_cast<std::size_t>(x) * step;
            const auto top = static_cast<std::size_t>(y) * step;
            const auto right = std::min(left + step, scan.width);
            const auto bottom = std::min(top + step, scan.height);
            std::size_t sum = 0;
            for (auto row = top; row < bottom; ++row) {
                for (auto column = left; column < right; ++column) {
                    sum += scan.pixels[row * scan.stride + column];
                }
            }
            grid.ink[y * grid.width + x] = sum < (right - left) * (bottom - top) * threshold;
        }
    }
    return grid;
}

std::vector<std::uint8_t> dilate(const InkGrid& grid) {
    std::vector<std::uint8_t> mask(grid.ink.size());
    for (int y = 0; y < grid.height; ++y) {
        for (int x = 0; x < grid.width; ++x) {
            if (!grid.ink[y * grid.width + x]) {
                continue;
            }
            for (int row = std::max(0, y - 1); row < std::min(grid.height, y + 2); ++row) {
                auto first = mask.begin() + row * grid.width + std::max(0, x - 2);
                auto last = mask.begin() + row * grid.width + std::min(grid.width, x + 3);
                std::fill(first, last, std::uint8_t{1});
            }
        }
    }
    return mask;
}

struct InkRegion {
    RasterRectangle bounds;
    std::vector<int> points;
};

std::vector<InkRegion> ink_regions(const InkGrid& grid) {
    auto mask = dilate(grid);
    std::vector<InkRegion> regions;
    std::vector<int> queue;
    for (int start = 0; start < static_cast<int>(mask.size()); ++start) {
        if (!mask[start]) {
            continue;
        }
        mask[start] = 0;
        queue.clear();
        queue.push_back(start);
        InkRegion region{{grid.width, grid.height, 0, 0}, {}};
        for (std::size_t current = 0; current < queue.size(); ++current) {
            const int index = queue[current];
            const int x = index % grid.width;
            const int y = index / grid.width;
            if (grid.ink[index]) {
                region.points.push_back(index);
                region.bounds.left = std::min(region.bounds.left, x);
                region.bounds.right = std::max(region.bounds.right, x + 1);
                region.bounds.top = std::min(region.bounds.top, y);
                region.bounds.bottom = std::max(region.bounds.bottom, y + 1);
            }
            for (int row = std::max(0, y - 1); row < std::min(grid.height, y + 2); ++row) {
                for (int column = std::max(0, x - 1); column < std::min(grid.width, x + 2); ++column) {
                    const auto adjacent = row * grid.width + column;
                    if (mask[adjacent]) {
                        mask[adjacent] = 0;
                        queue.push_back(adjacent);
                    }
                }
            }
        }
        const int width = region.bounds.right - region.bounds.left;
        const int height = region.bounds.bottom - region.bounds.top;
        if (width >= 20 && height >= 10 && width <= 16 * height && height <= 8 * width &&
            region.points.size() >= 40 && static_cast<double>(region.points.size()) <= 0.72 * width * height) {
            regions.push_back(std::move(region));
        }
    }
    return regions;
}

struct Point { double x; double y; };

double orientation(const std::vector<int>& indices, int width) {
    double x_sum = 0;
    double y_sum = 0;
    double xx = 0;
    double yy = 0;
    double xy = 0;
    for (const int index : indices) {
        const double x = index % width;
        const double y = index / width;
        x_sum += x;
        y_sum += y;
        xx += x * x;
        yy += y * y;
        xy += x * y;
    }
    const auto count = static_cast<double>(indices.size());
    xx -= x_sum * x_sum / count;
    yy -= y_sum * y_sum / count;
    xy -= x_sum * y_sum / count;
    const auto axis_strength = std::hypot(xx - yy, 2 * xy);
    const auto angle = 0.5 * std::atan2(2 * xy, xx - yy);
    return axis_strength > 0.35 * (xx + yy) && std::abs(angle) <= 0.40 ? angle : 0;
}

constexpr int shape_width = 48;
constexpr int shape_height = 24;
constexpr int coarse_width = 8;
constexpr int coarse_height = 4;

struct Shape {
    RasterRectangle bounds;
    double aspect = 0;
    double ink_density = 0;
    std::array<float, shape_width * shape_height> mask{};
    std::array<float, coarse_width * coarse_height> coarse{};
};

template <std::size_t Size>
void normalize(std::array<float, Size>& shape) {
    const auto length = std::sqrt(std::inner_product(shape.begin(), shape.end(), shape.begin(), 0.0f));
    if (length > 0) {
        for (auto& component : shape) {
            component /= length;
        }
    }
}

std::optional<Shape> describe(const InkRegion& region, const InkGrid& grid, const GrayScanView& scan) {
    Shape shape;
    shape.bounds = {region.bounds.left * grid.step, region.bounds.top * grid.step,
                    std::min(static_cast<int>(scan.width), region.bounds.right * grid.step),
                    std::min(static_cast<int>(scan.height), region.bounds.bottom * grid.step)};
    const auto angle = orientation(region.points, grid.width);
    const auto cosine = std::cos(angle);
    const auto sine = std::sin(angle);
    Point minimum{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    Point maximum{-minimum.x, -minimum.y};
    const auto rotate = [&](int index) -> Point {
        const double x = index % grid.width;
        const double y = index / grid.width;
        return {cosine * x + sine * y, -sine * x + cosine * y};
    };
    for (const int index : region.points) {
        const auto point = rotate(index);
        minimum = {std::min(minimum.x, point.x), std::min(minimum.y, point.y)};
        maximum = {std::max(maximum.x, point.x), std::max(maximum.y, point.y)};
    }
    const auto width = maximum.x - minimum.x + 1;
    const auto height = maximum.y - minimum.y + 1;
    if (height < 7 || width < 10) {
        return std::nullopt;
    }
    shape.aspect = width / height;
    shape.ink_density = static_cast<double>(region.points.size()) / (width * height);
    for (const int index : region.points) {
        const auto point = rotate(index);
        const auto x = (point.x - minimum.x + 0.5) * (shape_width - 1) / width;
        const auto y = (point.y - minimum.y + 0.5) * (shape_height - 1) / height;
        const auto column = static_cast<int>(x);
        const auto row = static_cast<int>(y);
        const auto dx = static_cast<float>(x - column);
        const auto dy = static_cast<float>(y - row);
        shape.mask[row * shape_width + column] += (1 - dx) * (1 - dy);
        shape.mask[row * shape_width + column + 1] += dx * (1 - dy);
        shape.mask[(row + 1) * shape_width + column] += (1 - dx) * dy;
        shape.mask[(row + 1) * shape_width + column + 1] += dx * dy;
    }
    for (int y = 0; y < shape_height; ++y) {
        for (int x = 0; x < shape_width; ++x) {
            shape.coarse[(y * coarse_height / shape_height) * coarse_width + x * coarse_width / shape_width] +=
                shape.mask[y * shape_width + x];
        }
    }
    normalize(shape.mask);
    normalize(shape.coarse);
    return shape;
}

std::vector<Shape> scan_shapes(const GrayScanView& scan, const VisualOptions& options, bool& complete) {
    const auto grid = sample_ink(scan, options.ink_threshold);
    auto regions = ink_regions(grid);
    std::ranges::sort(regions, [](const auto& first, const auto& second) {
        if (first.points.size() != second.points.size()) {
            return first.points.size() > second.points.size();
        }
        if (first.bounds.top != second.bounds.top) {
            return first.bounds.top < second.bounds.top;
        }
        return first.bounds.left < second.bounds.left;
    });
    // Deskewing each region and matching all pairs are both bounded by the candidate cap.
    constexpr std::size_t maximum_regions = 512;
    const auto limit = std::min(options.max_regions, maximum_regions);
    if (regions.size() > limit) {
        complete = false;
        regions.resize(limit);
    }
    std::vector<Shape> shapes;
    shapes.reserve(regions.size());
    for (const auto& region : regions) {
        if (auto shape = describe(region, grid, scan)) {
            shapes.push_back(std::move(*shape));
        }
    }
    return shapes;
}

bool overlaps(const RasterRectangle& first, const RasterRectangle& second) {
    return first.left < second.right && first.right > second.left && first.top < second.bottom && first.bottom > second.top;
}

bool similar_scale(double first, double second, double tolerance) {
    return std::max(first, second) <= tolerance * std::min(first, second);
}

double similarity(const Shape& first, const Shape& second, double minimum) {
    if (!similar_scale(first.aspect, second.aspect, 1.32) || !similar_scale(first.ink_density, second.ink_density, 1.7) ||
        std::inner_product(first.coarse.begin(), first.coarse.end(), second.coarse.begin(), 0.0) < std::min(0.84, minimum)) {
        return -1;
    }
    return std::min(1.0, std::inner_product(first.mask.begin(), first.mask.end(), second.mask.begin(), 0.0));
}

} // namespace

ScanDuplicates find_scan_duplicates(const GrayScanView& first, const GrayScanView* second, const VisualOptions& options) {
    ScanDuplicates report;
    const auto left = scan_shapes(first, options, report.complete);
    const auto right = second ? scan_shapes(*second, options, report.complete) : std::vector<Shape>{};
    const auto& candidates = second ? right : left;
    for (std::size_t index = 0; index < left.size(); ++index) {
        for (std::size_t other = second ? 0 : index + 1; other < candidates.size(); ++other) {
            if (!second && overlaps(left[index].bounds, candidates[other].bounds)) {
                continue;
            }
            const auto score = similarity(left[index], candidates[other], options.min_similarity);
            if (score >= options.min_similarity) {
                report.regions.push_back({left[index].bounds, candidates[other].bounds, score});
            }
        }
    }
    std::stable_sort(report.regions.begin(), report.regions.end(), [](const auto& a, const auto& b) {
        return a.similarity > b.similarity;
    });
    if (report.regions.size() > options.max_matches) {
        report.regions.resize(options.max_matches);
        report.complete = false;
    }
    return report;
}

} // namespace cydoclab::detail

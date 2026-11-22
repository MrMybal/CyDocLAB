#include "visual_detail.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace cydoclab::detail {
namespace {

struct GridSignal { double strength; int phase; };

struct Tile {
    RasterRectangle bounds;
    std::optional<double> noise;
    std::array<std::optional<GridSignal>, 2> grid;
};

template <std::size_t Capacity>
double median(std::array<double, Capacity> values, std::size_t count) {
    std::sort(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(count));
    return (values[(count - 1) / 2] + values[count / 2]) / 2;
}

struct PhaseDifferences {
    std::array<double, 8> sums{};
    std::array<std::size_t, 8> counts{};

    void add(int phase, int difference) {
        sums[phase] += difference;
        ++counts[phase];
    }

    [[nodiscard]] std::optional<GridSignal> measure() const {
        std::array<double, 8> means{};
        for (std::size_t phase = 0; phase < means.size(); ++phase) {
            if (counts[phase] < 16) {
                return std::nullopt;
            }
            means[phase] = sums[phase] / static_cast<double>(counts[phase]);
        }
        const auto strongest = std::ranges::max_element(means);
        return GridSignal{*strongest - median(means, means.size()), static_cast<int>(strongest - means.begin())};
    }
};

Tile measure_tile(RasterRectangle bounds, const std::vector<std::uint8_t>& pixels,
                  const cyimagelab::Map& residual, bool native_grid) {
    Tile tile{bounds, std::nullopt, {}};
    std::array<PhaseDifferences, 2> differences;
    std::array<unsigned, 129> noise_histogram{};
    std::size_t count = 0;
    const int width = static_cast<int>(residual.width);
    const int height = static_cast<int>(residual.height);
    for (int y = std::max(1, bounds.top); y < std::min(height - 1, bounds.bottom); ++y) {
        for (int x = std::max(1, bounds.left); x < std::min(width - 1, bounds.right); ++x) {
            const auto index = static_cast<std::size_t>(y) * width + x;
            const auto center = pixels[index];
            const auto left = pixels[index - 1];
            const auto above = pixels[index - width];
            const auto [low, high] = std::minmax({center, left, above, pixels[index + 1], pixels[index + width]});
            // Restrict measurements to the paper background, away from dark strokes and sharp edges.
            if (low < 145 || high - low > 32) {
                continue;
            }
            const auto bin = std::clamp(std::lround(residual.values[index] * 1020), 0L, 128L);
            ++noise_histogram[static_cast<std::size_t>(bin)];
            ++count;
            if (native_grid) {
                differences[0].add(x % 8, std::abs(center - left));
                differences[1].add(y % 8, std::abs(center - above));
            }
        }
    }
    const auto area = static_cast<std::size_t>(bounds.right - bounds.left) * (bounds.bottom - bounds.top);
    if (count < std::max<std::size_t>(80, area / 4)) {
        return tile;
    }
    std::size_t cumulative = 0;
    for (std::size_t bin = 0; bin < noise_histogram.size(); ++bin) {
        cumulative += noise_histogram[bin];
        if (cumulative > count / 2) {
            tile.noise = static_cast<double>(bin) / 4;
            break;
        }
    }
    if (native_grid) {
        tile.grid = {differences[0].measure(), differences[1].measure()};
    }
    return tile;
}

void compare_tile(const Tile& tile, const std::array<const Tile*, 8>& neighbors, std::size_t neighbor_count,
                  std::vector<ScanPixelFinding>& findings) {
    if (tile.noise) {
        std::array<double, 8> values{};
        std::size_t count = 0;
        for (std::size_t index = 0; index < neighbor_count; ++index) {
            if (const auto noise = neighbors[index]->noise) {
                values[count++] = *noise;
            }
        }
        if (count >= 3) {
            const auto baseline = median(values, count);
            const auto [low, high] = std::minmax(*tile.noise, baseline);
            if (high - low >= 1.25 && high >= 2 * std::max(0.25, low)) {
                findings.push_back({PixelFindingKind::noise_discontinuity, tile.bounds, *tile.noise, baseline, {}, {}});
            }
        }
    }

    for (std::size_t axis = 0; axis < tile.grid.size(); ++axis) {
        const auto signal = tile.grid[axis];
        if (!signal || signal->strength < 1.5) {
            continue;
        }
        std::array<double, 8> scores{};
        std::array<unsigned, 8> phases{};
        std::size_t count = 0;
        for (std::size_t index = 0; index < neighbor_count; ++index) {
            if (const auto grid = neighbors[index]->grid[axis]) {
                scores[count++] = grid->strength;
                if (grid->strength >= 1) {
                    ++phases[grid->phase];
                }
            }
        }
        if (count < 3) {
            continue;
        }
        const auto baseline = median(scores, count);
        const auto prevailing = std::ranges::max_element(phases);
        const bool shifted = *prevailing >= 3 && *prevailing > phases[signal->phase] &&
            signal->strength >= 0.75 * baseline;
        const bool stronger = signal->strength - baseline >= 1.8 && signal->strength >= 2 * baseline;
        if (shifted || stronger) {
            findings.push_back({PixelFindingKind::block_grid_discontinuity, tile.bounds, signal->strength, baseline,
                                axis == 0 ? BlockGridAxis::columns : BlockGridAxis::rows, signal->phase});
        }
    }
}

} // namespace

void find_pixel_discontinuities(const cyimagelab::Pixels& gray, const VisualOptions& options, VisualScanReport& report) {
    const int size = static_cast<int>(options.tile_size);
    const int width = static_cast<int>(gray.width);
    const int height = static_cast<int>(gray.height);
    if (width < size || height < size) {
        return;
    }
    const auto residual = cyimagelab::noise_residual(gray);
    const auto& pixels = std::get<std::vector<std::uint8_t>>(gray.samples);
    const bool native_grid = report.source != VisualRasterSource::rendered_pdf_page;
    const int columns = (width + size - 1) / size;
    const int rows = (height + size - 1) / size;
    std::vector<Tile> tiles;
    tiles.reserve(static_cast<std::size_t>(columns) * rows);
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const RasterRectangle bounds{column * size, row * size,
                                         std::min(width, (column + 1) * size), std::min(height, (row + 1) * size)};
            auto tile = measure_tile(bounds, pixels, residual, native_grid);
            report.block_grid_examined |= tile.grid[0].has_value() || tile.grid[1].has_value();
            tiles.push_back(std::move(tile));
        }
    }
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            std::array<const Tile*, 8> neighbors{};
            std::size_t count = 0;
            for (int nearby_row = std::max(0, row - 1); nearby_row < std::min(rows, row + 2); ++nearby_row) {
                for (int nearby_column = std::max(0, column - 1); nearby_column < std::min(columns, column + 2); ++nearby_column) {
                    if (nearby_row != row || nearby_column != column) {
                        neighbors[count++] = &tiles[nearby_row * columns + nearby_column];
                    }
                }
            }
            compare_tile(tiles[row * columns + column], neighbors, count, report.pixel_findings);
        }
    }
    std::stable_sort(report.pixel_findings.begin(), report.pixel_findings.end(), [](const auto& first, const auto& second) {
        return std::abs(first.measured - first.neighbor_median) > std::abs(second.measured - second.neighbor_median);
    });
    if (report.pixel_findings.size() > options.max_pixel_findings) {
        report.pixel_findings.resize(options.max_pixel_findings);
        report.pixel_findings_complete = false;
    }
}

} // namespace cydoclab::detail

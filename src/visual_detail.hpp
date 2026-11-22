#pragma once

#include <cyimagelab/cyimagelab.hpp>
#include <cydoclab/visual.hpp>

namespace cydoclab::detail {

[[nodiscard]] ScanDuplicates find_scan_duplicates(
    const GrayScanView& first, const GrayScanView* second, const VisualOptions& options);

void find_pixel_discontinuities(const cyimagelab::Pixels& gray, const VisualOptions& options, VisualScanReport& report);

} // namespace cydoclab::detail

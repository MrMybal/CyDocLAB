#include "workspace.hpp"

#include <algorithm>
#include <cstdio>

#if defined(CYDOCLAB_APP_PDFIUM) && (defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL))
#define CYDOCLAB_APP_COMPARE 1
#endif

namespace app {
namespace {

#ifdef CYDOCLAB_APP_COMPARE
using Output = Comparison::Output;

Comparison::Raster tight(const cydoclab::PdfBitmap& bitmap) {
    Comparison::Raster raster{static_cast<int>(bitmap.width), static_cast<int>(bitmap.height), {}};
    raster.bgra.resize(bitmap.width * bitmap.height * 4);
    for (std::size_t y = 0; y < bitmap.height; ++y) {
        std::copy_n(bitmap.bgra.data() + y * bitmap.stride, bitmap.width * 4, raster.bgra.data() + y * bitmap.width * 4);
    }
    return raster;
}

// Renders one page of two revisions and marks the pixels that differ.
Output compare(std::vector<std::uint8_t> bytes, std::uint64_t before_end, std::uint64_t after_end, int page) {
    Output out;
    const auto render = [&](std::uint64_t end) {
        const auto size = static_cast<std::size_t>(std::min<std::uint64_t>(end, bytes.size()));
        const cydoclab::Document revision(std::vector<std::uint8_t>(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size)));
        return tight(cydoclab::render_pdf_page(revision, static_cast<std::size_t>(page), {.dpi = 110}));
    };
    try {
        out.before = render(before_end);
    } catch (const std::exception& error) {
        out.failed_side = 1;
        out.error = error.what();
        return out;
    }
    try {
        out.after = render(after_end);
    } catch (const std::exception& error) {
        out.failed_side = 2;
        out.error = error.what();
        return out;
    }
    if (out.before.width != out.after.width || out.before.height != out.after.height) {
        out.size_mismatch = true;
        return out;
    }
    const auto width = out.after.width;
    const auto height = out.after.height;
    constexpr int cell = 12;
    const auto columns = (width + cell - 1) / cell;
    const auto rows = (height + cell - 1) / cell;
    std::vector<int> counts(static_cast<std::size_t>(columns) * rows);
    out.difference = {width, height, std::vector<std::uint8_t>(out.after.bgra.size())};
    std::size_t changed = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto at = (static_cast<std::size_t>(y) * width + x) * 4;
            const auto* a = out.before.bgra.data() + at;
            const auto* b = out.after.bgra.data() + at;
            auto* d = out.difference.bgra.data() + at;
            const auto delta = std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
            if (delta > 40) {
                d[0] = 40; d[1] = 40; d[2] = 230; d[3] = 255;
                ++changed;
                ++counts[static_cast<std::size_t>(y / cell) * columns + x / cell];
            } else {
                const auto luminance = (b[2] * 3 + b[1] * 6 + b[0]) / 10;
                const auto faded = static_cast<std::uint8_t>(255 - (255 - luminance) * 35 / 100);
                d[0] = d[1] = d[2] = faded;
                d[3] = 255;
            }
        }
    }
    out.changed = width && height ? static_cast<double>(changed) / (static_cast<double>(width) * height) : 0;
    // Group changed cells into areas.
    std::vector<char> seen(counts.size());
    std::vector<int> stack;
    for (int start = 0; start < static_cast<int>(counts.size()); ++start) {
        if (seen[static_cast<std::size_t>(start)] || counts[static_cast<std::size_t>(start)] < 2) continue;
        if (out.regions.size() >= 300) {
            out.regions_truncated = true;
            break;
        }
        Output::Box box{width, height, 0, 0};
        stack.assign(1, start);
        seen[static_cast<std::size_t>(start)] = 1;
        while (!stack.empty()) {
            const auto current = stack.back();
            stack.pop_back();
            const auto cx = current % columns;
            const auto cy = current / columns;
            box.left = std::min(box.left, cx * cell);
            box.top = std::min(box.top, cy * cell);
            box.right = std::max(box.right, std::min(width, (cx + 1) * cell));
            box.bottom = std::max(box.bottom, std::min(height, (cy + 1) * cell));
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const auto nx = cx + dx, ny = cy + dy;
                    if (nx < 0 || ny < 0 || nx >= columns || ny >= rows) continue;
                    const auto next = static_cast<std::size_t>(ny) * columns + nx;
                    if (seen[next] || counts[next] < 2) continue;
                    seen[next] = 1;
                    stack.push_back(static_cast<int>(next));
                }
            }
        }
        out.regions.push_back(box);
    }
    std::ranges::sort(out.regions, [](const Output::Box& a, const Output::Box& b) {
        return (a.right - a.left) * (a.bottom - a.top) > (b.right - b.left) * (b.bottom - b.top);
    });
    return out;
}

TexturePtr texture(SDL_Renderer* renderer, const Comparison::Raster& raster) {
    if (raster.width <= 0 || raster.height <= 0) return {nullptr, SDL_DestroyTexture};
    TexturePtr result(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_BGRA32, SDL_TEXTUREACCESS_STATIC, raster.width, raster.height),
                      SDL_DestroyTexture);
    if (result && !SDL_UpdateTexture(result.get(), nullptr, raster.bgra.data(), raster.width * 4)) result.reset();
    if (result) SDL_SetTextureBlendMode(result.get(), SDL_BLENDMODE_NONE);
    return result;
}

cydoclab::ui::ScanPreview preview(const TexturePtr& value) {
    return {ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(value.get())))};
}

cydoclab::RasterRectangle rectangle(const Output::Box& box) { return {box.left, box.top, box.right, box.bottom}; }
#endif

} // namespace

void Workspace::compare_tick() {
#ifdef CYDOCLAB_APP_COMPARE
    if (comparison.pending.valid()) {
        if (comparison.pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        comparison.output = comparison.pending.get();
        comparison.before = texture(platform.renderer, comparison.output->before);
        comparison.after = texture(platform.renderer, comparison.output->after);
        comparison.difference = texture(platform.renderer, comparison.output->difference);
        comparison.selected.reset();
    }
    if (!comparison.active || comparison.wanted == comparison.computed) return;
    const auto* found = report(pdf);
    const auto* structure_report = found ? std::get_if<cydoclab::PdfReport>(&found->payload) : nullptr;
    if (!structure_report) return;
    const auto& wanted = comparison.wanted;
    const auto count = static_cast<int>(structure_report->revisions.size());
    if (wanted.page < 1 || wanted.before < 0 || wanted.after < 0 || wanted.before >= count || wanted.after >= count) return;
    comparison.computed = wanted;
    const auto bytes = found->document.bytes();
    comparison.pending = std::async(std::launch::async, compare, std::vector<std::uint8_t>(bytes.begin(), bytes.end()),
        structure_report->revisions[static_cast<std::size_t>(wanted.before)].end_offset,
        structure_report->revisions[static_cast<std::size_t>(wanted.after)].end_offset, wanted.page);
#endif
}

void Workspace::compare_view() {
#ifdef CYDOCLAB_APP_COMPARE
    const auto* found = report(pdf);
    const auto* structure_report = found ? std::get_if<cydoclab::PdfReport>(&found->payload) : nullptr;
    if (!structure_report) return;
    const auto count = static_cast<int>(structure_report->revisions.size());
    if (count < 2) {
        cyui::emptyState(tr("Only one revision").c_str(), tr("The file has no earlier revision to compare with.").c_str(), cyui::icon::info);
        return;
    }
    auto& wanted = comparison.wanted;
    if (wanted.after < 0 || wanted.after >= count) wanted.after = count - 1;
    if (wanted.before < 0 || wanted.before >= count) wanted.before = count - 2;
    if (wanted.page < 1) wanted.page = 1;
    const auto pages = std::max<int>(1, static_cast<int>(structure_report->pages.size()));

    // Controls.
    ImGui::AlignTextToFramePadding();
    cyui::textDim("%s", tr("Page").c_str());
    ImGui::SameLine();
    if (cyui::iconButton(cyui::icon::chevronLeft, tr("Previous page").c_str()) && wanted.page > 1) --wanted.page;
    ImGui::SameLine(0, cyui::dp(2));
    ImGui::SetNextItemWidth(cyui::dp(56));
    auto typed = wanted.page;
    ImGui::InputInt("##compare-page", &typed, 0, 0);
    if (ImGui::IsItemDeactivatedAfterEdit()) wanted.page = std::clamp(typed, 1, pages);
    ImGui::SameLine(0, cyui::dp(2));
    if (cyui::iconButton(cyui::icon::chevronRight, tr("Next page").c_str()) && wanted.page < pages) ++wanted.page;
    ImGui::SameLine();
    cyui::textFaint("%s", format(tr("of {}"), {std::to_string(pages)}).c_str());
    const auto revision_combo = [&](const char* id, const char* caption, int& value) {
        ImGui::SameLine(0, cyui::dp(18));
        cyui::textDim("%s", tr(caption).c_str());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(cyui::dp(130));
        const auto current = format(tr("Revision {}"), {std::to_string(value + 1)});
        if (ImGui::BeginCombo(id, current.c_str())) {
            for (int i = 0; i < count; ++i) {
                if (ImGui::Selectable(format(tr("Revision {}"), {std::to_string(i + 1)}).c_str(), value == i)) value = i;
            }
            ImGui::EndCombo();
        }
    };
    revision_combo("##before", "Before", wanted.before);
    revision_combo("##after", "After", wanted.after);
    ImGui::SameLine(0, cyui::dp(18));
    const auto side = tr("Side by side");
    const auto differences = tr("Differences");
    const char* labels[]{side.c_str(), differences.c_str()};
    cyui::segmented("##compare-mode", labels, 2, &comparison.mode);
    cyui::space(6);

    if (comparison.pending.valid() || !comparison.output || !(comparison.computed == wanted)) {
        cyui::spinner("##rendering", 7);
        ImGui::SameLine();
        cyui::textDim("%s", tr("Rendering the revisions…").c_str());
        if (!comparison.output) return;
    }
    const auto& output = *comparison.output;
    const auto shown_request = comparison.computed;
    if (output.failed_side) {
        const auto revision = output.failed_side == 1 ? shown_request.before : shown_request.after;
        cyui::callout(cyui::Tone::warning, format(tr("Page {} could not be rendered in revision {}: {}"),
            {std::to_string(shown_request.page), std::to_string(revision + 1), output.error}).c_str());
        return;
    }
    if (output.size_mismatch) {
        cyui::callout(cyui::Tone::warning, tr("The page size differs between the two revisions. Compare them side by side.").c_str());
        comparison.mode = 0;
    } else if (output.regions.empty()) {
        cyui::callout(cyui::Tone::success, tr("The rendered page is identical in both revisions.").c_str());
    } else {
        char share[32];
        std::snprintf(share, sizeof(share), "%.2f %%", output.changed * 100);
        cyui::callout(cyui::Tone::warning, format(tr("{} changed area(s) · {} of the pixels differ. Red marks the pixels that changed."),
            {std::to_string(output.regions.size()), share}).c_str());
    }
    std::vector<cydoclab::ui::RasterOverlay> overlays;
    for (std::size_t i = 0; i < output.regions.size(); ++i) {
        overlays.push_back({rectangle(output.regions[i]), cyui::palette().error, comparison.selected == i});
    }
    const auto before_preview = preview(comparison.before);
    const auto after_preview = preview(comparison.after);
    const auto difference_preview = preview(comparison.difference);
    if (comparison.mode == 0 || output.size_mismatch) {
        cydoclab::ui::split_panes("##compare-sides", 0.5f, [&] {
            cyui::textDim("%s", format(tr("Revision {}"), {std::to_string(shown_request.before + 1)}).c_str());
            if (const auto clicked = cydoclab::ui::draw_raster("##before-view", comparison.before ? &before_preview : nullptr,
                    static_cast<std::size_t>(output.before.width), static_cast<std::size_t>(output.before.height), comparison.view,
                    output.size_mismatch ? std::span<const cydoclab::ui::RasterOverlay>{} : overlays)) comparison.selected = clicked;
        }, [&] {
            cyui::textDim("%s", format(tr("Revision {}"), {std::to_string(shown_request.after + 1)}).c_str());
            if (const auto clicked = cydoclab::ui::draw_raster("##after-view", comparison.after ? &after_preview : nullptr,
                    static_cast<std::size_t>(output.after.width), static_cast<std::size_t>(output.after.height), comparison.view,
                    output.size_mismatch ? std::span<const cydoclab::ui::RasterOverlay>{} : overlays)) comparison.selected = clicked;
        });
        return;
    }
    cydoclab::ui::split_panes("##compare-differences", 0.68f, [&] {
        if (const auto clicked = cydoclab::ui::draw_raster("##difference-view", comparison.difference ? &difference_preview : nullptr,
                static_cast<std::size_t>(output.difference.width), static_cast<std::size_t>(output.difference.height),
                comparison.view, overlays)) comparison.selected = clicked;
    }, [&] {
        cyui::sectionTitle(format(tr("Changed areas ({})"), {std::to_string(output.regions.size())}).c_str());
        if (output.regions_truncated) cyui::textFaint("%s", tr("Only the first 300 areas are listed.").c_str());
        for (std::size_t i = 0; i < output.regions.size(); ++i) {
            const cyui::ScopedID id(static_cast<int>(i));
            const auto& box = output.regions[i];
            const auto size = std::to_string(box.right - box.left) + " × " + std::to_string(box.bottom - box.top) + " px";
            if (cydoclab::ui::list_row(format(tr("Area {}"), {std::to_string(i + 1)}), size, cyui::palette().error,
                                       comparison.selected == i)) {
                comparison.selected = i;
                comparison.view.focus = rectangle(box);
            }
        }
    });
#else
    cyui::emptyState(tr("Not included in this build").c_str(),
        tr("The visual comparison needs the PDFium rendering module.").c_str(), cyui::icon::info);
#endif
}

} // namespace app

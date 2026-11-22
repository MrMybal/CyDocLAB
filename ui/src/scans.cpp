#include "panel_detail.hpp"

#include <algorithm>
#include <cstdio>

namespace cydoclab::ui {
using namespace detail;
namespace {

std::string decimal(double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    return buffer;
}

std::string percent(double fraction) { return decimal(fraction * 100) + " %"; }

std::string bounds_text(RasterRectangle rect) {
    return "(" + std::to_string(rect.left) + ", " + std::to_string(rect.top) + ") – (" +
        std::to_string(rect.right) + ", " + std::to_string(rect.bottom) + ")";
}

void preview_raster(const ScanPreview* preview, std::size_t width, std::size_t height,
                    std::span<const RasterRectangle> rectangles) {
    if (!preview || width == 0 || height == 0 || preview->texture.GetTexID() == ImTextureID_Invalid) return;
    const auto border = ImGui::GetStyle().ImageBorderSize;
    const auto scale = std::min({(ImGui::GetContentRegionAvail().x - 2 * border) / static_cast<float>(width),
        cyui::dp(360) / static_cast<float>(height), 1.0f});
    if (scale <= 0) return;
    const ImVec2 size{static_cast<float>(width) * scale, static_cast<float>(height) * scale};
    ImGui::Image(preview->texture, size, preview->uv_min, preview->uv_max);
    auto at = ImGui::GetItemRectMin();
    at.x += border;
    at.y += border;
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(at, {at.x + size.x, at.y + size.y}, true);
    for (const auto& rect : rectangles) {
        draw->AddRect({at.x + scale * rect.left, at.y + scale * rect.top},
            {at.x + scale * rect.right, at.y + scale * rect.bottom}, cyui::palette().warning, 0, 0, cyui::dp(2));
    }
    draw->PopClipRect();
}

#ifdef CYDOCLAB_UI_OCR
const char* text_finding(PdfScanFinding finding) {
    return name(finding, {"Matches scan", "Visible addition", "Visible replacement", "Hidden text mismatch", "Inconclusive"});
}

void ocr_detail(const PdfScanBlock& block) {
    if (!cyui::beginProperties("##block-detail")) return;
    field("Finding", tr(text_finding(block.finding)));
    field("Bounds (pixels)", bounds_text(block.bounds));
    field("PDF text", block.pdf_text);
    field("Scan OCR", block.scan.text.empty() ? tr("No text recognized") : block.scan.text);
    if (block.scan.minimum_confidence) field("Scan confidence", decimal(*block.scan.minimum_confidence));
    field("Rendered OCR", block.rendered.text.empty() ? tr("No text recognized") : block.rendered.text);
    if (block.rendered.minimum_confidence) field("Rendered confidence", decimal(*block.rendered.minimum_confidence));
    field("Scan coverage", percent(block.scan_coverage));
    field("Changed pixels", percent(block.changed_pixel_fraction));
    cyui::endProperties();
}
#endif

} // namespace

#ifdef CYDOCLAB_UI_OCR
void draw_ocr(const char* id, const PdfScanComparison& report, OcrPanelState& state, const ScanPreview* preview) {
    cyui::ScopedID scope(id);
    cyui::heading(tr("OCR comparison").c_str(), 2);
    if (report.status == PdfScanStatus::insufficient_scan_coverage) notice("There is insufficient scan coverage for this page.");
    if (cyui::beginProperties("##ocr-summary")) {
        number("Page", report.page);
        field("Scan coverage", percent(report.scan_coverage));
        field("Languages", report.scan.languages.empty() ? report.rendered.languages : report.scan.languages);
        cyui::endProperties();
    }
    const auto hint = tr("Filter text blocks");
    cyui::filterBox("##blocks", state.blocks, {.hint = hint.c_str()});
    ImGui::Checkbox(label("Only discrepancies and inconclusive blocks").c_str(), &state.findings_only);
    std::vector<std::size_t> matches;
    for (std::size_t i = 0; i < report.blocks.size(); ++i) {
        const auto& block = report.blocks[i];
        if (state.findings_only && block.finding == PdfScanFinding::matches_scan) continue;
        if (!state.blocks.active() || state.blocks.matches(tr(text_finding(block.finding)),
            block.pdf_text + " " + block.scan.text + " " + block.rendered.text)) matches.push_back(i);
    }
    if (state.selected_block && std::ranges::find(matches, *state.selected_block) == matches.end()) state.selected_block.reset();
    if (matches.empty()) empty("No matching blocks", "Review the filter and the reported coverage.");
    else {
        const auto content_height = static_cast<float>(matches.size()) * ImGui::GetTextLineHeightWithSpacing() +
            2 * ImGui::GetStyle().WindowPadding.y;
        if (ImGui::BeginChild("##blocks-list", {0, std::min(content_height, cyui::dp(148))}, ImGuiChildFlags_Borders)) {
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(matches.size()));
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                    const auto index = matches[static_cast<std::size_t>(i)];
                    cyui::ScopedID row(static_cast<int>(index));
                    const auto caption = indexed("Block", index) + " · " + tr(text_finding(report.blocks[index].finding)) + "###block";
                    if (ImGui::Selectable(caption.c_str(), state.selected_block == index)) state.selected_block = index;
                }
            }
        }
        ImGui::EndChild();
    }
    const auto* selected = state.selected_block ? &report.blocks[*state.selected_block] : nullptr;
    preview_raster(preview, report.width, report.height, selected ? std::span(&selected->bounds, 1) : std::span<const RasterRectangle>{});
    if (selected) ocr_detail(*selected);
}
#endif

#ifdef CYDOCLAB_UI_VISUAL
void draw_visual(const char* id, const VisualScanReport& report, VisualPanelState& state, const ScanPreview* preview) {
    cyui::ScopedID scope(id);
    cyui::heading(tr("Scan inspection").c_str(), 2);
    if (!report.duplicates.complete || !report.pixel_findings_complete) notice("The visual findings list is incomplete.");
    if (cyui::beginProperties("##visual-summary")) {
        if (report.page) number("Page", *report.page);
        field("Raster source", tr(name(report.source, {"Supplied pixels", "Decoded image", "Embedded PDF image", "Rendered PDF page"})));
        field("Dimensions (pixels)", std::to_string(report.width) + " × " + std::to_string(report.height));
        flag("Block grid examined", report.block_grid_examined);
        cyui::endProperties();
    }
    using Finding = VisualPanelState::Finding;
    const auto count = state.selection_kind == Finding::duplicate ? report.duplicates.regions.size() : report.pixel_findings.size();
    if (state.selected_finding && *state.selected_finding >= count) state.selected_finding.reset();
    std::optional<Finding> visible_kind;
    if (ImGui::BeginTabBar("##visual-tabs")) {
        if (ImGui::BeginTabItem(label("Repeated regions").c_str())) {
            visible_kind = Finding::duplicate;
            if (report.duplicates.regions.empty()) empty("No duplicate regions reported", "Review the scan coverage and diagnostics.");
            for (std::size_t i = 0; i < report.duplicates.regions.size(); ++i) {
                cyui::ScopedID row(static_cast<int>(i));
                const auto caption = indexed("Match", i) + " · " + percent(report.duplicates.regions[i].similarity) + "###match";
                if (ImGui::Selectable(caption.c_str(), state.selection_kind == Finding::duplicate && state.selected_finding == i)) {
                    state.selection_kind = Finding::duplicate;
                    state.selected_finding = i;
                }
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(label("Pixel findings").c_str())) {
            visible_kind = Finding::pixel;
            if (report.pixel_findings.empty()) empty("No pixel discontinuities reported", "Review the scan coverage and diagnostics.");
            for (std::size_t i = 0; i < report.pixel_findings.size(); ++i) {
                const auto& finding = report.pixel_findings[i];
                cyui::ScopedID row(static_cast<int>(i));
                const auto caption = indexed(name(finding.kind, {"Noise discontinuity", "Block grid discontinuity"}), i) + "###pixel";
                if (ImGui::Selectable(caption.c_str(), state.selection_kind == Finding::pixel && state.selected_finding == i)) {
                    state.selection_kind = Finding::pixel;
                    state.selected_finding = i;
                }
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    if (!state.selected_finding || visible_kind != state.selection_kind) {
        preview_raster(preview, report.width, report.height, {});
        return;
    }
    if (state.selection_kind == Finding::duplicate) {
        const auto& finding = report.duplicates.regions[*state.selected_finding];
        const RasterRectangle highlights[]{finding.first, finding.second};
        preview_raster(preview, report.width, report.height, highlights);
        if (cyui::beginProperties("##match-detail")) {
            field("Similarity", percent(finding.similarity));
            field("First region", bounds_text(finding.first));
            field("Second region", bounds_text(finding.second));
            cyui::endProperties();
        }
    } else {
        const auto& finding = report.pixel_findings[*state.selected_finding];
        preview_raster(preview, report.width, report.height, std::span(&finding.bounds, 1));
        if (cyui::beginProperties("##pixel-detail")) {
            field("Bounds (pixels)", bounds_text(finding.bounds));
            field("Local signal", decimal(finding.measured));
            field("Neighbor median", decimal(finding.neighbor_median));
            if (finding.axis) field("Axis", tr(name(*finding.axis, {"Columns", "Rows"})));
            if (finding.phase) number("Phase", *finding.phase);
            cyui::endProperties();
        }
    }
}
#endif
} // namespace cydoclab::ui

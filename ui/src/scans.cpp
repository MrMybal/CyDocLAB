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

std::string percent(double fraction) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.1f %%", fraction * 100);
    return buffer;
}

// A list area that keeps room below it for the detail of the selection.
bool begin_list(const char* id, std::size_t rows) {
    const auto wanted = static_cast<float>(rows) * (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y) +
        2 * ImGui::GetStyle().WindowPadding.y;
    const auto height = std::clamp(wanted, cyui::dp(60), std::max(cyui::dp(120), ImGui::GetContentRegionAvail().y * 0.4f));
    return ImGui::BeginChild(id, {0, height}, ImGuiChildFlags_Borders);
}

#ifdef CYDOCLAB_UI_OCR
const char* text_finding(PdfScanFinding finding) {
    return name(finding, {"Matches scan", "Visible addition", "Visible replacement", "Hidden text mismatch", "Inconclusive"});
}

const char* finding_meaning(PdfScanFinding finding) {
    return name(finding, {
        "The PDF text agrees with the text read on the scanned image.",
        "Visible PDF text has no counterpart on the scanned image. It may have been added over the scan.",
        "Visible PDF text differs from the text read on the scanned image underneath.",
        "The invisible text layer differs from the text visible on the scanned image.",
        "The comparison could not conclude, usually because of low OCR confidence or partial scan coverage.",
    });
}

cyui::Tone finding_tone(PdfScanFinding finding) {
    switch (finding) {
    case PdfScanFinding::matches_scan: return cyui::Tone::success;
    case PdfScanFinding::inconclusive: return cyui::Tone::warning;
    default: return cyui::Tone::error;
    }
}

const char* render_mode(PdfTextRenderMode mode) {
    return name(mode, {"Fill", "Stroke", "Fill and stroke", "Invisible", "Fill and clip", "Stroke and clip",
        "Fill, stroke and clip", "Clip"});
}

void ocr_detail(const PdfScanBlock& block) {
    cyui::heading(tr(text_finding(block.finding)).c_str(), 3);
    cyui::callout(finding_tone(block.finding), tr(finding_meaning(block.finding)).c_str());
    compare_text("PDF text", block.pdf_text, "Scan OCR", block.scan.text);
    cyui::space(4);
    if (!cyui::beginProperties("##block-detail", 150)) return;
    field("Rendered OCR", block.rendered.text.empty() ? tr("No text recognized") : block.rendered.text);
    if (block.scan.minimum_confidence) field("Scan confidence", decimal(*block.scan.minimum_confidence));
    if (block.rendered.minimum_confidence) field("Rendered confidence", decimal(*block.rendered.minimum_confidence));
    field("Scan coverage", percent(block.scan_coverage));
    field("Changed pixels", percent(block.changed_pixel_fraction));
    field("Text render mode", tr(render_mode(block.render_mode)));
    field("Bounds (pixels)", bounds_text(block.bounds));
    cyui::endProperties();
}
#endif

#ifdef CYDOCLAB_UI_VISUAL
const char* pixel_kind(PixelFindingKind kind) {
    return name(kind, {"Noise discontinuity", "Block grid discontinuity"});
}

const char* pixel_meaning(PixelFindingKind kind) {
    return name(kind, {
        "Local noise differs from its surroundings, which can reveal an area pasted from another image.",
        "The JPEG compression grid is shifted in this area, which can reveal content compressed separately.",
    });
}
#endif

} // namespace

#ifdef CYDOCLAB_UI_OCR
void draw_ocr(const char* id, const PdfScanComparison& report, OcrPanelState& state, const ScanPreview* preview) {
    const cyui::ScopedID scope(id);
    std::string subtitle = tr("Page") + " " + std::to_string(report.page) + " · " +
        std::to_string(static_cast<int>(report.dpi)) + " dpi";
    const auto& languages = report.scan.languages.empty() ? report.rendered.languages : report.scan.languages;
    if (!languages.empty()) subtitle += " · " + languages;
    if (!report.scan.engine_version.empty()) subtitle += " · Tesseract " + report.scan.engine_version;
    header("OCR comparison", subtitle);
    std::size_t discrepancies = 0, inconclusive = 0;
    for (const auto& block : report.blocks) {
        discrepancies += finding_tone(block.finding) == cyui::Tone::error;
        inconclusive += block.finding == PdfScanFinding::inconclusive;
    }
    const auto low_coverage = report.status == PdfScanStatus::insufficient_scan_coverage;
    stats({
        {"Compared blocks", std::to_string(report.blocks.size())},
        {"Discrepancies", std::to_string(discrepancies), discrepancies ? cyui::Tone::error : cyui::Tone::success},
        {"Inconclusive", std::to_string(inconclusive), inconclusive ? cyui::Tone::warning : cyui::Tone::neutral},
        {"Scan coverage", percent(report.scan_coverage), low_coverage ? cyui::Tone::warning : cyui::Tone::neutral},
    });
    if (low_coverage) notice("There is insufficient scan coverage for this page.");

    std::vector<std::size_t> matches;
    for (std::size_t i = 0; i < report.blocks.size(); ++i) {
        const auto& block = report.blocks[i];
        if (state.findings_only && block.finding == PdfScanFinding::matches_scan) continue;
        if (!state.blocks.active() || state.blocks.matches(tr(text_finding(block.finding)),
            block.pdf_text + " " + block.scan.text + " " + block.rendered.text)) matches.push_back(i);
    }
    if (state.selected_block && *state.selected_block >= report.blocks.size()) state.selected_block.reset();
    std::vector<Overlay> overlays;
    overlays.reserve(matches.size() + 1);
    for (const auto index : matches) {
        const auto& block = report.blocks[index];
        overlays.push_back({block.bounds, tone_colour(finding_tone(block.finding)), state.selected_block == index});
    }
    // A selection made elsewhere stays outlined even when the filter hides it.
    if (state.selected_block && std::ranges::find(matches, *state.selected_block) == matches.end()) {
        const auto& block = report.blocks[*state.selected_block];
        overlays.push_back({block.bounds, tone_colour(finding_tone(block.finding)), true});
    }

    split("##ocr", 0.58f, [&] {
        const auto result = scan_viewer("##viewer", preview, report.width, report.height, state.view, overlays);
        if (result.clicked && *result.clicked < matches.size()) state.selected_block = matches[*result.clicked];
    }, [&] {
        const auto hint_text = tr("Filter text blocks");
        cyui::filterBox("##blocks", state.blocks, {.hint = hint_text.c_str()});
        cyui::toggleSwitch(label("Only discrepancies and inconclusive blocks").c_str(), &state.findings_only);
        cyui::space(4);
        if (matches.empty()) {
            if (report.blocks.empty()) empty("No text blocks", "The page has no PDF text to compare with the scan.");
            else empty("No matching blocks", "Every compared block matches the scan, or the filter hides them.");
        } else {
            if (begin_list("##blocks-list", matches.size())) {
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(matches.size()));
                while (clipper.Step()) {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                        const auto index = matches[static_cast<std::size_t>(i)];
                        const auto& block = report.blocks[index];
                        const cyui::ScopedID row_id(static_cast<int>(index));
                        auto preview_text = block.pdf_text.empty() ? block.scan.text : block.pdf_text;
                        if (preview_text.size() > 48) preview_text = preview_text.substr(0, 45) + "…";
                        if (row(indexed("Block", index) + "  " + preview_text, tr(text_finding(block.finding)),
                                tone_colour(finding_tone(block.finding)), state.selected_block == index)) {
                            state.selected_block = index;
                            state.view.focus = block.bounds;
                        }
                    }
                }
            }
            ImGui::EndChild();
        }
        cyui::space(6);
        if (state.selected_block) ocr_detail(report.blocks[*state.selected_block]);
        else hint("Select a block in the list or on the page.");
    });
}
#endif

#ifdef CYDOCLAB_UI_VISUAL
void draw_visual(const char* id, const VisualScanReport& report, VisualPanelState& state, const ScanPreview* preview) {
    const cyui::ScopedID scope(id);
    std::string subtitle;
    if (report.page) subtitle = tr("Page") + " " + std::to_string(*report.page) + " · ";
    subtitle += tr(name(report.source, {"Supplied pixels", "Decoded image", "Embedded PDF image", "Rendered PDF page"})) + " · " +
        std::to_string(report.width) + " × " + std::to_string(report.height) + " px";
    header("Scan inspection", subtitle);
    stats({
        {"Repeated regions", std::to_string(report.duplicates.regions.size()),
            report.duplicates.regions.empty() ? cyui::Tone::success : cyui::Tone::warning},
        {"Pixel findings", std::to_string(report.pixel_findings.size()),
            report.pixel_findings.empty() ? cyui::Tone::success : cyui::Tone::warning},
        {"Block grid examined", tr(report.block_grid_examined ? "Yes" : "No")},
    });
    if (!report.duplicates.complete || !report.pixel_findings_complete) notice("The visual findings list is incomplete.");

    using Finding = VisualPanelState::Finding;
    const auto count = state.selection_kind == Finding::duplicate ? report.duplicates.regions.size() : report.pixel_findings.size();
    if (state.selected_finding && *state.selected_finding >= count) state.selected_finding.reset();
    std::vector<Overlay> overlays;
    if (state.selection_kind == Finding::duplicate) {
        for (std::size_t i = 0; i < report.duplicates.regions.size(); ++i) {
            const auto& match = report.duplicates.regions[i];
            const auto colour = cyui::categorical(static_cast<int>(i));
            overlays.push_back({match.first, colour, state.selected_finding == i});
            overlays.push_back({match.second, colour, state.selected_finding == i});
        }
    } else {
        for (std::size_t i = 0; i < report.pixel_findings.size(); ++i) {
            overlays.push_back({report.pixel_findings[i].bounds, cyui::palette().warning, state.selected_finding == i});
        }
    }

    split("##visual", 0.58f, [&] {
        const auto result = scan_viewer("##viewer", preview, report.width, report.height, state.view, overlays);
        if (result.clicked) {
            state.selected_finding = state.selection_kind == Finding::duplicate ? *result.clicked / 2 : *result.clicked;
        }
    }, [&] {
        auto current = static_cast<int>(state.selection_kind);
        if (views("##visual-view", {counted("Repeated regions", report.duplicates.regions.size()),
                                    counted("Pixel findings", report.pixel_findings.size())}, current)) {
            state.selection_kind = static_cast<Finding>(current);
            state.selected_finding.reset();
        }
        if (state.selection_kind == Finding::duplicate) {
            if (report.duplicates.regions.empty()) {
                empty("No duplicate regions reported", "No pair of areas with the same ink shape was found.");
                return;
            }
            if (begin_list("##matches", report.duplicates.regions.size())) {
                for (std::size_t i = 0; i < report.duplicates.regions.size(); ++i) {
                    const cyui::ScopedID row_id(static_cast<int>(i));
                    const auto& match = report.duplicates.regions[i];
                    if (row(indexed("Match", i), percent(match.similarity), cyui::categorical(static_cast<int>(i)),
                            state.selected_finding == i)) {
                        state.selected_finding = i;
                        state.view.focus = match.first;
                    }
                }
            }
            ImGui::EndChild();
            cyui::space(6);
            if (!state.selected_finding) {
                hint("Select a match in the list or on the image.");
                return;
            }
            const auto& finding = report.duplicates.regions[*state.selected_finding];
            cyui::heading(indexed("Match", *state.selected_finding).c_str(), 3);
            cyui::callout(cyui::Tone::warning, tr("Two areas of the scan share almost the same ink shape. A pasted copy of a "
                "signature, stamp or figure produces this pattern, and so do elements printed several times.").c_str());
            if (cyui::beginProperties("##match-detail", 130)) {
                field("Similarity", percent(finding.similarity));
                field("First region", bounds_text(finding.first));
                field("Second region", bounds_text(finding.second));
                cyui::endProperties();
            }
            if (cyui::button(label("Show first region").c_str())) state.view.focus = finding.first;
            ImGui::SameLine();
            if (cyui::button(label("Show second region").c_str())) state.view.focus = finding.second;
            return;
        }
        if (report.pixel_findings.empty()) {
            empty("No pixel discontinuities reported", "Noise and compression grids are consistent across the examined area.");
            return;
        }
        if (begin_list("##pixels", report.pixel_findings.size())) {
            for (std::size_t i = 0; i < report.pixel_findings.size(); ++i) {
                const auto& finding = report.pixel_findings[i];
                const cyui::ScopedID row_id(static_cast<int>(i));
                if (row(indexed(pixel_kind(finding.kind), i), decimal(finding.measured), cyui::palette().warning,
                        state.selected_finding == i)) {
                    state.selected_finding = i;
                    state.view.focus = finding.bounds;
                }
            }
        }
        ImGui::EndChild();
        cyui::space(6);
        if (!state.selected_finding) {
            hint("Select a finding in the list or on the image.");
            return;
        }
        const auto& finding = report.pixel_findings[*state.selected_finding];
        cyui::heading(tr(pixel_kind(finding.kind)).c_str(), 3);
        cyui::callout(cyui::Tone::warning, tr(pixel_meaning(finding.kind)).c_str());
        if (cyui::beginProperties("##pixel-detail", 130)) {
            field("Bounds (pixels)", bounds_text(finding.bounds));
            field("Local signal", decimal(finding.measured));
            field("Neighbor median", decimal(finding.neighbor_median));
            if (finding.axis) field("Axis", tr(name(*finding.axis, {"Columns", "Rows"})));
            if (finding.phase) number("Phase", *finding.phase);
            cyui::endProperties();
        }
    });
}
#endif
} // namespace cydoclab::ui

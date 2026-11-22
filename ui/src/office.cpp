#include "panel_detail.hpp"

namespace cydoclab::ui {
using namespace detail;
namespace {

const char* link_kind(OfficeExternalKind kind) {
    return name(kind, {"Hyperlink", "Template file", "Workbook", "Linked object", "Data connection", "Other"});
}

const char* link_signal(OfficeLinkSignal kind) {
    return name(kind, {"Remote template", "Linked object", "External data source", "File or network path", "Unencrypted web link",
        "Unusual scheme", "User info before host", "Numeric host", "Punycode host", "Launchable extension", "Relationship mode mismatch"});
}

const char* coverage(OfficeCoverage value) {
    return name(value, {"Examined", "Partial", "Unavailable"});
}

void location(const OfficeLocation& value) {
    field("Part or stream", value.part);
    if (value.offset) number("Stream offset", *value.offset);
    field("Relationship ID", value.relationship_id);
    field("Relationship type", value.relationship_type);
}

void macros(const OfficeReport& report) {
    if (report.macros.empty()) empty("No macros reported", "Review the scan coverage and diagnostics.");
    for (std::size_t i = 0; i < report.macros.size(); ++i) {
        const auto& item = report.macros[i];
        cyui::ScopedID scope(static_cast<int>(i));
        const auto caption = indexed(name(item.kind, {"VBA project", "Excel 4.0 macro sheet", "Excel 4.0 auto-run name"}), i) + "###macro";
        if (!cyui::beginSection(caption.c_str(), i == 0)) continue;
        if (cyui::beginProperties("##macro")) {
            field("Name", item.name);
            flag("Present", item.present);
            if (item.hidden) flag("Hidden", *item.hidden);
            if (item.has_vba_directory) flag("VBA directory", *item.has_vba_directory);
            field("Target", item.target_part);
            location(item.location);
            cyui::endProperties();
        }
        cyui::endSection();
    }
}

void embedded(const OfficeReport& report) {
    if (report.embedded_objects.empty()) empty("No embedded objects reported", "Review the scan coverage and diagnostics.");
    for (std::size_t i = 0; i < report.embedded_objects.size(); ++i) {
        const auto& item = report.embedded_objects[i];
        cyui::ScopedID scope(static_cast<int>(i));
        const auto caption = indexed(name(item.kind, {"Package", "OLE object", "ActiveX", "Other"}), i) + "###embedded";
        if (!cyui::beginSection(caption.c_str(), i == 0)) continue;
        if (cyui::beginProperties("##embedded")) {
            flag("Present", item.present);
            field("Target", item.target_part);
            location(item.location);
            cyui::endProperties();
        }
        cyui::endSection();
    }
}

void external(const OfficeReport& report, OfficePanelState& state) {
    const auto hint = tr("Filter external references");
    cyui::filterBox("##references", state.references, {.hint = hint.c_str()});
    ImGui::Checkbox(label("Only references with indicators").c_str(), &state.signals_only);
    bool any = false;
    for (std::size_t i = 0; i < report.external_references.size(); ++i) {
        const auto& item = report.external_references[i];
        if (state.signals_only && item.signals.empty()) continue;
        const auto kind = tr(link_kind(item.kind));
        if (state.references.active() && !state.references.matches(kind, item.target + " " + item.location.part)) continue;
        any = true;
        cyui::ScopedID scope(static_cast<int>(i));
        const auto caption = kind + " " + std::to_string(i + 1) + "###external";
        if (!cyui::beginSection(caption.c_str(), i == 0)) continue;
        if (cyui::beginProperties("##external")) {
            field("Target", item.target);
            location(item.location);
            cyui::endProperties();
        }
        for (const auto signal : item.signals) status_badge(link_signal(signal), cyui::Tone::warning);
        cyui::endSection();
    }
    if (!any) empty("No matching references", "Review the filter and the reported coverage.");
}

} // namespace

void draw_office(const char* id, const OfficeReport& report, OfficePanelState& state) {
    cyui::ScopedID scope(id);
    cyui::heading(tr("Office inspection").c_str(), 2);
    if (cyui::beginProperties("##office-summary")) {
        field("Format", tr(name(report.family, {"Unknown", "Word", "Excel", "PowerPoint"})));
        field("Container", tr(name(report.container, {"Open XML", "OLE compound", "Encrypted package"})));
        field("SHA-256", report.sha256);
        flag("Encrypted", report.encrypted);
        field("Macro coverage", tr(coverage(report.macro_coverage)));
        field("Embedded object coverage", tr(coverage(report.embedded_coverage)));
        field("External reference coverage", tr(coverage(report.external_coverage)));
        cyui::endProperties();
    }
    diagnostics(report.warnings);
    if (ImGui::BeginTabBar("##office-tabs")) {
        if (ImGui::BeginTabItem(label("Macros").c_str())) {
            macros(report);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(label("Embedded objects").c_str())) {
            embedded(report);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(label("External references").c_str())) {
            external(report, state);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}
} // namespace cydoclab::ui

#include "panel_detail.hpp"

#include <algorithm>

namespace cydoclab::ui {
using namespace detail;
namespace {

using View = OfficePanelState::View;

const char* link_kind(OfficeExternalKind kind) {
    return name(kind, {"Hyperlink", "Template file", "Workbook", "Linked object", "Data connection", "Other"});
}

const char* link_signal(OfficeLinkSignal kind) {
    return name(kind, {"Remote template", "Linked object", "External data source", "File or network path", "Unencrypted web link",
        "Unusual scheme", "User info before host", "Numeric host", "Punycode host", "Launchable extension", "Relationship mode mismatch"});
}

const char* signal_meaning(OfficeLinkSignal kind) {
    return name(kind, {
        "The document loads its template from another location when it is opened.",
        "Content is linked to an object stored outside the document.",
        "The document can refresh data from an external source.",
        "The target is a local file or a network share.",
        "The web link does not use an encrypted connection.",
        "The link uses an uncommon protocol.",
        "Text before the host name can disguise the real destination.",
        "The host is a numeric address instead of a name.",
        "The host name uses Punycode, which can imitate another name.",
        "The target has the extension of a file that can be executed.",
        "The relationship mode does not match the kind of target.",
    });
}

cyui::Tone signal_tone(OfficeLinkSignal kind) {
    switch (kind) {
    case OfficeLinkSignal::remote_template:
    case OfficeLinkSignal::launchable_extension:
    case OfficeLinkSignal::userinfo_before_host: return cyui::Tone::error;
    default: return cyui::Tone::warning;
    }
}

const char* coverage(OfficeCoverage value) {
    return name(value, {"Examined", "Partial", "Unavailable"});
}

cyui::Tone coverage_tone(OfficeCoverage value) {
    return value == OfficeCoverage::examined ? cyui::Tone::success :
        value == OfficeCoverage::partial ? cyui::Tone::warning : cyui::Tone::error;
}

const char* macro_kind(OfficeMacroKind kind) {
    return name(kind, {"VBA project", "Excel 4.0 macro sheet", "Excel 4.0 auto-run name"});
}

const char* embedded_kind(OfficeEmbeddedKind kind) {
    return name(kind, {"Package", "OLE object", "ActiveX", "Other"});
}

void location(const OfficeLocation& value) {
    field("Part or stream", value.part);
    if (value.offset) number("Stream offset", *value.offset);
    field("Relationship ID", value.relationship_id);
    field("Relationship type", value.relationship_type);
}

void select_first(OfficePanelState& state, std::size_t count) {
    if (state.selected && *state.selected >= count) state.selected.reset();
    if (!state.selected && count) state.selected = 0;
}

void macros(const OfficeReport& report, OfficePanelState& state) {
    if (report.macros.empty()) {
        empty("No macros reported", "No VBA project or Excel 4.0 macro was found in the examined parts.");
        return;
    }
    select_first(state, report.macros.size());
    split("##macros", 0.42f, [&] {
        for (std::size_t i = 0; i < report.macros.size(); ++i) {
            const cyui::ScopedID id(static_cast<int>(i));
            const auto& item = report.macros[i];
            const auto title = tr(macro_kind(item.kind)) + (item.name.empty() ? "" : " · " + item.name);
            if (row(title, item.location.part, cyui::palette().error, state.selected == i)) state.selected = i;
        }
    }, [&] {
        const auto& item = report.macros[*state.selected];
        cyui::heading(tr(macro_kind(item.kind)).c_str(), 3);
        cyui::callout(cyui::Tone::error, tr(item.kind == OfficeMacroKind::excel4_auto_name ?
            "An Excel 4.0 name that runs a macro automatically when the workbook opens." :
            "Macro code can run actions on the computer when the document is opened with macros enabled.").c_str());
        if (cyui::beginProperties("##macro")) {
            field("Name", item.name);
            flag("Present", item.present);
            if (item.hidden) flag("Hidden", *item.hidden);
            if (item.has_vba_directory) flag("VBA directory", *item.has_vba_directory);
            field("Target", item.target_part);
            location(item.location);
            cyui::endProperties();
        }
    });
}

void embedded(const OfficeReport& report, OfficePanelState& state) {
    if (report.embedded_objects.empty()) {
        empty("No embedded objects reported", "No package, OLE object or ActiveX control was found in the examined parts.");
        return;
    }
    select_first(state, report.embedded_objects.size());
    split("##embedded", 0.42f, [&] {
        for (std::size_t i = 0; i < report.embedded_objects.size(); ++i) {
            const cyui::ScopedID id(static_cast<int>(i));
            const auto& item = report.embedded_objects[i];
            const auto dot = item.kind == OfficeEmbeddedKind::active_x ? cyui::palette().error : cyui::palette().warning;
            if (row(indexed(embedded_kind(item.kind), i), item.target_part, dot, state.selected == i)) state.selected = i;
        }
    }, [&] {
        const auto& item = report.embedded_objects[*state.selected];
        cyui::heading(tr(embedded_kind(item.kind)).c_str(), 3);
        cyui::callout(item.kind == OfficeEmbeddedKind::active_x ? cyui::Tone::error : cyui::Tone::warning,
            tr(item.kind == OfficeEmbeddedKind::active_x ? "ActiveX controls can run code inside the Office application." :
               "Embedded content can carry another file. Extract it from a copy to examine it separately.").c_str());
        if (cyui::beginProperties("##embedded")) {
            flag("Present", item.present);
            field("Target", item.target_part);
            location(item.location);
            cyui::endProperties();
        }
    });
}

void external(const OfficeReport& report, OfficePanelState& state) {
    std::vector<std::size_t> matches;
    for (std::size_t i = 0; i < report.external_references.size(); ++i) {
        const auto& item = report.external_references[i];
        if (state.signals_only && item.signals.empty()) continue;
        if (state.references.active() && !state.references.matches(tr(link_kind(item.kind)), item.target + " " + item.location.part)) continue;
        matches.push_back(i);
    }
    if (state.selected && std::ranges::find(matches, *state.selected) == matches.end()) state.selected.reset();
    if (!state.selected && !matches.empty()) state.selected = matches.front();
    split("##external", 0.5f, [&] {
        const auto hint_text = tr("Filter external references");
        cyui::filterBox("##references", state.references, {.hint = hint_text.c_str()});
        cyui::toggleSwitch(label("Only references with indicators").c_str(), &state.signals_only);
        cyui::space(4);
        if (matches.empty()) {
            empty("No matching references", "Review the filter and the reported coverage.");
            return;
        }
        if (!table("##references-table", {"Kind", "Target", "Indicators"})) return;
        for (const auto i : matches) {
            const auto& item = report.external_references[i];
            const cyui::ScopedID id(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable(tr(link_kind(item.kind)).c_str(), state.selected == i, ImGuiSelectableFlags_SpanAllColumns)) {
                state.selected = i;
            }
            cell(item.target);
            ImGui::TableNextColumn();
            if (!item.signals.empty()) {
                auto tone = cyui::Tone::warning;
                for (const auto signal : item.signals) if (signal_tone(signal) == cyui::Tone::error) tone = cyui::Tone::error;
                cyui::badge(std::to_string(item.signals.size()).c_str(), tone);
            }
        }
        ImGui::EndTable();
    }, [&] {
        if (!state.selected) return;
        const auto& item = report.external_references[*state.selected];
        cyui::heading(tr(link_kind(item.kind)).c_str(), 3);
        if (cyui::beginProperties("##external")) {
            hash_field("Target", item.target);
            location(item.location);
            cyui::endProperties();
        }
        if (item.signals.empty()) {
            cyui::callout(cyui::Tone::info, tr("No indicator was raised for this reference.").c_str());
            return;
        }
        cyui::sectionTitle(counted("Indicators", item.signals.size()).c_str());
        for (const auto signal : item.signals) {
            const cyui::ScopedID id(static_cast<int>(signal));
            status_badge(link_signal(signal), signal_tone(signal));
            ImGui::SameLine();
            dim_wrapped(tr(signal_meaning(signal)));
        }
    });
}

} // namespace

void draw_office(const char* id, const OfficeReport& report, OfficePanelState& state) {
    const cyui::ScopedID scope(id);
    std::string subtitle = tr(name(report.family, {"Unknown", "Word", "Excel", "PowerPoint"})) + " · " +
        tr(name(report.container, {"Open XML", "OLE compound", "Encrypted package"}));
    if (report.encrypted) subtitle += " · " + tr("Encrypted");
    header("Office inspection", subtitle);
    std::size_t signals = 0;
    for (const auto& item : report.external_references) signals += !item.signals.empty();
    stats({
        {"Macros", std::to_string(report.macros.size()), report.macros.empty() ? cyui::Tone::success : cyui::Tone::error},
        {"Embedded objects", std::to_string(report.embedded_objects.size()),
            report.embedded_objects.empty() ? cyui::Tone::success : cyui::Tone::warning},
        {"External references", std::to_string(report.external_references.size()),
            signals ? cyui::Tone::warning : cyui::Tone::neutral},
        {"References with indicators", std::to_string(signals), signals ? cyui::Tone::warning : cyui::Tone::success},
    });
    if (cyui::beginProperties("##coverage", 190)) {
        status_field("Macro coverage", coverage(report.macro_coverage), coverage_tone(report.macro_coverage));
        status_field("Embedded object coverage", coverage(report.embedded_coverage), coverage_tone(report.embedded_coverage));
        status_field("External reference coverage", coverage(report.external_coverage), coverage_tone(report.external_coverage));
        cyui::endProperties();
    }
    if (report.encrypted) notice("The package is encrypted. Its content could not be examined without the password.");
    cyui::space(4);
    if (!state.view) {
        state.view = !report.macros.empty() ? View::macros : !report.embedded_objects.empty() ? View::embedded :
            !report.external_references.empty() ? View::external : View::macros;
    }
    auto current = static_cast<int>(*state.view);
    if (views("##office-view", {counted("Macros", report.macros.size()), counted("Embedded objects", report.embedded_objects.size()),
                                counted("External references", report.external_references.size()),
                                counted("Diagnostics", report.warnings.size())}, current)) {
        state.view = static_cast<View>(current);
        state.selected.reset();
    }
    switch (*state.view) {
    case View::macros: macros(report, state); break;
    case View::embedded: embedded(report, state); break;
    case View::external: external(report, state); break;
    case View::diagnostics: diagnostic_list(report.warnings); break;
    }
}
} // namespace cydoclab::ui

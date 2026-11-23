#include "panel_detail.hpp"

#include <algorithm>

namespace cydoclab::ui {
using namespace detail;
namespace {

using View = MetadataPanelState::View;

const char* source_name(MetadataSource source) {
    return name(source, {"PDF Info", "XMP", "PDF trailer", "core.xml", "app.xml", "custom.xml", "SummaryInformation", "EXIF", "PNG"});
}

const char* signal_name(MetadataSignalKind kind) {
    return name(kind, {"Modification before creation", "Dates disagree", "Software disagrees", "Editing software", "Edit history",
        "Derived document", "File identifiers differ", "Different last author", "Date in the future", "No metadata"});
}

const char* signal_meaning(MetadataSignalKind kind) {
    return name(kind, {
        "A modification date precedes the creation date. A wrong clock can explain it, and so can an edited date.",
        "The Info dictionary and the XMP packet record different dates for the same event. Editors often update only one of them.",
        "The Info dictionary and the XMP packet name different applications. Another tool probably processed the file after its creation.",
        "The application name matches a known document or image editor.",
        "The XMP history records the saves and conversions made by Adobe applications.",
        "The document identifiers show that this file was derived from another document.",
        "The second PDF identifier changes when a file is updated after its first save.",
        "The person who last saved the document differs from its author.",
        "A date is later than the analysis. The producing computer had a wrong clock or the date was edited.",
        "The file carries no descriptive metadata. It may have been removed on purpose.",
    });
}

cyui::Tone signal_tone(MetadataSignalKind kind) {
    switch (kind) {
    case MetadataSignalKind::modified_before_created:
    case MetadataSignalKind::dates_disagree:
    case MetadataSignalKind::software_disagrees:
    case MetadataSignalKind::editing_software:
    case MetadataSignalKind::future_date: return cyui::Tone::warning;
    case MetadataSignalKind::edit_history:
    case MetadataSignalKind::derived_document:
    case MetadataSignalKind::file_identifiers_differ: return cyui::Tone::info;
    default: return cyui::Tone::neutral;
    }
}

const char* format_name(DocumentFormat format) {
    return name(format, {"Unknown", "PDF", "ZIP", "OLE compound", "PNG", "JPEG", "TIFF"});
}

std::string or_dash(const std::string& value) { return value.empty() ? "—" : value; }

void signals(const MetadataReport& report, MetadataPanelState& state) {
    if (report.signals.empty()) {
        empty("No inconsistency", "Dates, software and identifiers raise no inconsistency.");
        return;
    }
    if (!state.selected_signal || *state.selected_signal >= report.signals.size()) state.selected_signal = 0;
    split("##signals", 0.4f, [&] {
        for (std::size_t i = 0; i < report.signals.size(); ++i) {
            const cyui::ScopedID id(static_cast<int>(i));
            const auto& signal = report.signals[i];
            if (row(tr(signal_name(signal.kind)), "", tone_colour(signal_tone(signal.kind)), state.selected_signal == i)) {
                state.selected_signal = i;
            }
        }
    }, [&] {
        const auto& signal = report.signals[*state.selected_signal];
        cyui::heading(tr(signal_name(signal.kind)).c_str(), 3);
        cyui::callout(signal_tone(signal.kind), tr(signal_meaning(signal.kind)).c_str());
        if (!signal.detail.empty()) {
            cyui::sectionTitle(tr("Values").c_str());
            copy_button("##copy-signal", signal.detail);
            ImGui::SameLine();
            mono_wrapped(signal.detail);
        }
    });
}

void properties(const MetadataReport& report, MetadataPanelState& state) {
    if (report.properties.empty()) {
        empty("No metadata", "The file carries no descriptive metadata. It may have been removed on purpose.");
        return;
    }
    const auto hint_text = tr("Filter properties");
    cyui::filterBox("##property-filter", state.properties, {.hint = hint_text.c_str()});
    cyui::space(2);
    if (!table("##properties", {"Source", "Name", "Value"})) return;
    for (std::size_t i = 0; i < report.properties.size(); ++i) {
        const auto& item = report.properties[i];
        const auto source = source_name(item.source);
        if (state.properties.active() && !state.properties.matches(item.name, item.value + " " + source)) continue;
        const cyui::ScopedID id(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        cyui::textDim("%s", source);
        ImGui::TableNextColumn();
        text(item.name);
        ImGui::TableNextColumn();
        wrapped(item.value);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            ImGui::SetClipboardText(item.value.c_str());
            cyui::notify(tr("Copied to the clipboard.").c_str(), cyui::Tone::success, 2.0f);
        }
    }
    ImGui::EndTable();
}

void history(const MetadataReport& report) {
    if (report.history.empty()) {
        empty("No history", "The XMP packet records no save or conversion.");
        return;
    }
    if (!table("##history", {"When", "Action", "Software", "Changed"})) return;
    for (std::size_t i = 0; i < report.history.size(); ++i) {
        const auto& event = report.history[i];
        const cyui::ScopedID id(static_cast<int>(i));
        ImGui::TableNextRow();
        cell(event.when);
        cell(event.action);
        cell(event.software);
        cell(event.changed);
    }
    ImGui::EndTable();
}

} // namespace

void draw_metadata(const char* id, const MetadataReport& report, MetadataPanelState& state) {
    const cyui::ScopedID scope(id);
    header("Metadata", tr(format_name(report.format)) + " · " + format(tr("{} properties"), {std::to_string(report.properties.size())}));
    std::size_t warnings = 0;
    for (const auto& signal : report.signals) warnings += signal_tone(signal.kind) == cyui::Tone::warning;
    stats({
        {"Author", or_dash(report.author)},
        {"Software", or_dash(report.creator_tool.empty() ? report.producer : report.creator_tool)},
        {"Created", or_dash(report.created)},
        {"Modified", or_dash(report.modified)},
        {"Inconsistencies", std::to_string(warnings), warnings ? cyui::Tone::warning : cyui::Tone::success},
    });
    if (!report.complete) notice("The metadata inventory is incomplete.");
    if (!report.producer.empty() && report.producer != report.creator_tool && !report.creator_tool.empty()) {
        cyui::textDim("%s", (tr("Producer") + " : " + report.producer).c_str());
    }
    if (!report.last_author.empty()) cyui::textDim("%s", (tr("Last author") + " : " + report.last_author).c_str());
    if (!state.view) state.view = report.signals.empty() ? View::properties : View::signals;
    auto current = static_cast<int>(*state.view);
    if (views("##metadata-view", {counted("Signals", report.signals.size()), counted("Properties", report.properties.size()),
                                  counted("History", report.history.size()), counted("Diagnostics", report.warnings.size())}, current)) {
        state.view = static_cast<View>(current);
    }
    switch (*state.view) {
    case View::signals: signals(report, state); break;
    case View::properties: properties(report, state); break;
    case View::history: history(report); break;
    case View::diagnostics: diagnostic_list(report.warnings); break;
    }
}

} // namespace cydoclab::ui

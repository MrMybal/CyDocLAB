#include "panel_detail.hpp"

#include <algorithm>

namespace cydoclab::ui {
using namespace detail;
namespace {

using View = PdfPanelState::View;

const char* format_name(DocumentFormat format) {
    return name(format, {"Unknown", "PDF", "ZIP", "OLE compound", "PNG", "JPEG", "TIFF"});
}

const char* indicator_name(PdfIndicatorKind kind) {
    return name(kind, {"JavaScript", "Launch action", "URI", "External file", "Open action", "Additional actions", "Embedded file"});
}

const char* indicator_meaning(PdfIndicatorKind kind) {
    return name(kind, {
        "JavaScript code that a PDF reader can run when the document is opened or used.",
        "An action that asks the reader to start an application or to open a file.",
        "A link to an external address. Check where it leads before following it.",
        "A reference to a file stored outside the document.",
        "An action that runs automatically when the document is opened.",
        "Actions triggered by events such as page display, focus or form changes.",
        "A file stored inside the PDF as an attachment.",
    });
}

cyui::Tone indicator_tone(PdfIndicatorKind kind) {
    switch (kind) {
    case PdfIndicatorKind::javascript:
    case PdfIndicatorKind::launch: return cyui::Tone::error;
    case PdfIndicatorKind::uri: return cyui::Tone::info;
    default: return cyui::Tone::warning;
    }
}

bool same(const std::optional<PdfObjectRequest>& selected, PdfObjectRef ref, std::optional<std::size_t> revision) {
    return selected && selected->object == ref && selected->revision == revision;
}

void select(PdfPanelState& state, std::optional<PdfObjectRequest>& request, PdfObjectRef ref,
            std::optional<std::size_t> revision) {
    if (same(state.selected_object, ref, revision)) return;
    state.selected_object = PdfObjectRequest{ref, revision};
    request = state.selected_object;
}

// A wrapped flow of object references that can be selected.
void object_chips(const char* caption, const std::vector<PdfObjectRef>& objects, std::size_t revision,
                  PdfPanelState& state, std::optional<PdfObjectRequest>& request) {
    if (objects.empty()) return;
    const cyui::ScopedID group(caption);
    cyui::sectionTitle(counted(caption, objects.size()).c_str());
    const auto right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const auto spacing = ImGui::GetStyle().ItemSpacing.x;
    constexpr std::size_t limit = 600;
    for (std::size_t i = 0; i < objects.size() && i < limit; ++i) {
        const cyui::ScopedID id(static_cast<int>(i));
        const auto caption_text = object_ref(objects[i]);
        const auto width = ImGui::CalcTextSize(caption_text.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
        if (i > 0) {
            ImGui::SameLine(0, spacing);
            if (ImGui::GetCursorScreenPos().x + width > right) ImGui::NewLine();
        }
        const auto selected = same(state.selected_object, objects[i], revision);
        if (cyui::button(caption_text.c_str(), selected ? cyui::Variant::primary : cyui::Variant::secondary)) {
            select(state, request, objects[i], revision);
        }
    }
    if (objects.size() > limit) cyui::textFaint("%s", format(tr("{} more objects"), {std::to_string(objects.size() - limit)}).c_str());
    cyui::space(6);
}

void object_syntax(const PdfPanelState& state, const PdfObjectDetails* details) {
    if (!state.selected_object) return;
    if (!details) {
        hint("Loading the object syntax…");
        return;
    }
    cyui::divider(6);
    draw_pdf_object("syntax", *state.selected_object, *details);
}

void revision_history(const PdfReport& report, PdfPanelState& state, const PdfObjectDetails* details,
                      std::optional<PdfObjectRequest>& request) {
    if (report.revisions.empty()) {
        empty("No revisions available", "The report contains no revision entries.");
        return;
    }
    if (!state.selected_revision || *state.selected_revision >= report.revisions.size()) {
        state.selected_revision = report.revisions.size() - 1;
    }
    split("##revisions", 0.36f, [&] {
        for (std::size_t i = 0; i < report.revisions.size(); ++i) {
            const cyui::ScopedID id(static_cast<int>(i));
            const auto& revision = report.revisions[i];
            const auto note = "+" + std::to_string(revision.added.size()) + "  ~" + std::to_string(revision.replaced.size()) +
                "  −" + std::to_string(revision.removed.size());
            const auto dot = i == 0 ? cyui::palette().textFaint : cyui::palette().warning;
            if (row(indexed("Revision", i), note, dot, state.selected_revision == i)) state.selected_revision = i;
            if (ImGui::IsItemHovered()) {
                cyui::tooltip(tr(i == 0 ? "First recorded revision." : "Incremental update appended after the previous revision.").c_str());
            }
        }
        cyui::space(8);
        dim_wrapped(tr("Each incremental update appends objects to the file. Several revisions mean that the document was edited or signed after its creation."));
    }, [&] {
        const auto index = *state.selected_revision;
        const auto& revision = report.revisions[index];
        const auto start = index == 0 ? std::uint64_t{0} : report.revisions[index - 1].end_offset;
        cyui::heading(indexed("Revision", index).c_str(), 3);
        if (index > 0) cyui::callout(cyui::Tone::warning, tr("This revision was appended after the first version of the file.").c_str());
        if (cyui::beginProperties("##revision")) {
            field("Byte range", std::to_string(start) + " – " + std::to_string(revision.end_offset));
            field("Size", size_text(revision.end_offset > start ? revision.end_offset - start : 0));
            number("Xref offset", revision.xref_offset);
            number("Added objects", revision.added.size());
            number("Replaced objects", revision.replaced.size());
            number("Removed objects", revision.removed.size());
            cyui::endProperties();
        }
        cyui::space(4);
        object_chips("Added objects", revision.added, index, state, request);
        object_chips("Replaced objects", revision.replaced, index, state, request);
        if (index > 0) object_chips("Removed objects", revision.removed, index - 1, state, request);
        object_syntax(state, details);
    });
}

void current_objects(const PdfReport& report, PdfPanelState& state, const PdfObjectDetails* details,
                     std::optional<PdfObjectRequest>& request) {
    split("##objects", 0.55f, [&] {
        const auto hint_text = tr("Filter objects");
        cyui::filterBox("##object-filter", state.objects, {.hint = hint_text.c_str()});
        std::vector<std::size_t> matches;
        if (state.objects.active()) {
            for (std::size_t i = 0; i < report.objects.size(); ++i) {
                const auto& object = report.objects[i];
                if (state.objects.matches(object_ref(object.ref), object.kind + " " + object.type + " " + object.subtype)) {
                    matches.push_back(i);
                }
            }
        }
        const auto count = state.objects.active() ? matches.size() : report.objects.size();
        if (count == 0) {
            empty("No matching objects", "The current PDF has no objects that match this filter.");
            return;
        }
        if (!table("##objects", {"Object", "Kind", "Type", "Subtype", "Location"})) return;
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(count));
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const auto row_index = static_cast<std::size_t>(i);
                const auto index = state.objects.active() ? matches[row_index] : row_index;
                const auto& object = report.objects[index];
                const cyui::ScopedID scope(static_cast<int>(index));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable(object_ref(object.ref).c_str(), same(state.selected_object, object.ref, {}),
                                      ImGuiSelectableFlags_SpanAllColumns)) {
                    select(state, request, object.ref, {});
                }
                ImGui::TableNextColumn();
                text(object.kind);
                ImGui::TableNextColumn();
                text(object.type);
                ImGui::TableNextColumn();
                text(object.subtype);
                ImGui::TableNextColumn();
                if (object.location.offset) text(std::to_string(*object.location.offset));
                else if (object.location.object_stream && object.location.stream_index) {
                    text(tr("Stream") + " " + std::to_string(*object.location.object_stream) + " / " +
                         std::to_string(*object.location.stream_index));
                }
            }
        }
        ImGui::EndTable();
    }, [&] {
        if (!state.selected_object) {
            hint("Select an object to view its syntax.");
            return;
        }
        object_syntax(state, details);
    });
}

void page_fonts(const PdfReport& report, PdfPanelState& state, const PdfObjectDetails* details,
                std::optional<PdfObjectRequest>& request) {
    std::size_t total = 0;
    for (const auto& page : report.pages) total += page.fonts.size();
    if (total == 0) {
        empty("No font resources", "No font resources were recorded for the pages of this PDF.");
        return;
    }
    split("##fonts", 0.6f, [&] {
        if (!table("##fonts", {"Page", "Resource", "Font", "Subtype", "Embedded"})) return;
        for (std::size_t i = 0; i < report.pages.size(); ++i) {
            const auto& page = report.pages[i];
            for (std::size_t j = 0; j < page.fonts.size(); ++j) {
                const cyui::ScopedID scope(static_cast<int>(i * 4096 + j));
                const auto& font = page.fonts[j];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const auto selected = font.object && same(state.selected_object, *font.object, {});
                if (ImGui::Selectable(std::to_string(page.number).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns) &&
                    font.object) {
                    select(state, request, *font.object, {});
                }
                cell(font.resource_name);
                cell(font.base_font);
                cell(font.subtype);
                ImGui::TableNextColumn();
                if (font.embedded) status_badge("Yes", cyui::Tone::success);
                else status_badge("No", cyui::Tone::warning);
            }
        }
        ImGui::EndTable();
    }, [&] {
        if (!state.selected_object) {
            hint("Select a font to view its dictionary.");
            dim_wrapped(tr("Fonts that are not embedded are rendered with a substitute font. A mix of embedded and substituted fonts on one page can reveal edited text."));
            return;
        }
        object_syntax(state, details);
    });
}

void indicators(const PdfReport& report, PdfPanelState& state, const PdfObjectDetails* details,
                std::optional<PdfObjectRequest>& request) {
    if (report.indicators.empty()) {
        empty("No indicators reported", "No active content or external reference was found in the examined objects.");
        return;
    }
    if (state.selected_indicator && *state.selected_indicator >= report.indicators.size()) state.selected_indicator.reset();
    if (!state.selected_indicator) state.selected_indicator = 0;
    split("##indicators", 0.5f, [&] {
        if (!table("##indicators", {"Kind", "Object", "Target"})) return;
        for (std::size_t i = 0; i < report.indicators.size(); ++i) {
            const auto& indicator = report.indicators[i];
            const cyui::ScopedID id(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable("##indicator", state.selected_indicator == i, ImGuiSelectableFlags_SpanAllColumns |
                                  ImGuiSelectableFlags_AllowOverlap)) {
                state.selected_indicator = i;
                if (indicator.object) select(state, request, *indicator.object, {});
            }
            ImGui::SameLine(0, 0);
            status_badge(indicator_name(indicator.kind), indicator_tone(indicator.kind));
            cell(indicator.object ? object_ref(*indicator.object) : tr("Trailer"));
            cell(indicator.target.empty() ? indicator.path : indicator.target);
        }
        ImGui::EndTable();
    }, [&] {
        const auto& indicator = report.indicators[*state.selected_indicator];
        cyui::heading(tr(indicator_name(indicator.kind)).c_str(), 3);
        cyui::callout(indicator_tone(indicator.kind), tr(indicator_meaning(indicator.kind)).c_str());
        if (cyui::beginProperties("##indicator")) {
            field("Object", indicator.object ? object_ref(*indicator.object) : tr("Trailer"));
            field("Path", indicator.path);
            field("Target", indicator.target);
            cyui::endProperties();
        }
        if (indicator.object && !same(state.selected_object, *indicator.object, {})) {
            if (cyui::button(label("Show object syntax").c_str())) select(state, request, *indicator.object, {});
        }
        if (indicator.object && same(state.selected_object, *indicator.object, {})) object_syntax(state, details);
    });
}

} // namespace

void register_translations() {
    cyui::TranslationCatalog french;
#define CYDOCLAB_MESSAGE(english, localized) french.emplace(translation_key(english), localized);
#include "translations.inc"
#undef CYDOCLAB_MESSAGE
    cyui::registerTranslations("fr", french);
}

void draw_document(const char* id, const Document& document) {
    const cyui::ScopedID scope(id);
    if (cyui::beginProperties("##document", 110)) {
        field("Name", document.name());
        cyui::property(tr("Format").c_str());
        status_badge(format_name(document.format()), document.format() == DocumentFormat::unknown ?
            cyui::Tone::warning : cyui::Tone::accent);
        field("Size", size_text(document.bytes().size()) + " (" + std::to_string(document.bytes().size()) + " " + tr("bytes") + ")");
        hash_field("SHA-256", document.digest());
        cyui::endProperties();
    }
}

std::optional<PdfObjectRequest> draw_pdf(const char* id, const PdfReport& report, PdfPanelState& state,
                                         const PdfObjectDetails* details) {
    const cyui::ScopedID scope(id);
    std::optional<PdfObjectRequest> request;
    std::string subtitle = "PDF " + report.pdf_version + " · qpdf " + report.parser_version;
    if (report.encrypted) subtitle += " · " + tr("Encrypted");
    if (report.linearized) subtitle += " · " + tr("Linearized");
    header("PDF structure", subtitle);

    std::size_t risky = 0;
    for (const auto& item : report.indicators) risky += indicator_tone(item.kind) == cyui::Tone::error;
    const auto edits = report.revisions.size() > 1;
    stats({
        {"Pages", std::to_string(report.pages.size())},
        {"Objects", std::to_string(report.objects.size())},
        {"Revisions", std::to_string(report.revisions.size()), edits ? cyui::Tone::warning : cyui::Tone::success},
        {"Indicators", std::to_string(report.indicators.size()),
            risky ? cyui::Tone::error : report.indicators.empty() ? cyui::Tone::success : cyui::Tone::warning},
        {"Signature dictionaries", std::to_string(report.signatures.size()),
            report.signatures.empty() ? cyui::Tone::neutral : cyui::Tone::info},
    });
    if (!report.revision_history_complete) notice("The revision history is incomplete.");
    if (!report.indicator_search_complete) notice("The indicator search is incomplete.");

    if (!state.view) state.view = report.indicators.empty() ? View::revisions : View::indicators;
    auto current = static_cast<int>(*state.view);
    std::size_t fonts = 0;
    for (const auto& page : report.pages) fonts += page.fonts.size();
    if (views("##pdf-view", {counted("Indicators", report.indicators.size()), counted("Revisions", report.revisions.size()),
                             counted("Objects", report.objects.size()), counted("Fonts", fonts),
                             counted("Diagnostics", report.warnings.size())}, current)) {
        state.view = static_cast<View>(current);
    }
    switch (*state.view) {
    case View::indicators: indicators(report, state, details, request); break;
    case View::revisions: revision_history(report, state, details, request); break;
    case View::objects: current_objects(report, state, details, request); break;
    case View::fonts: page_fonts(report, state, details, request); break;
    case View::diagnostics: diagnostic_list(report.warnings); break;
    }
    return request;
}

void draw_pdf_object(const char* id, const PdfObjectRequest& request, const PdfObjectDetails& details) {
    const cyui::ScopedID scope(id);
    cyui::sectionTitle(tr("Object syntax").c_str());
    if (cyui::beginProperties("##object-source", 110)) {
        field("Object", object_ref(request.object));
        field("Revision", request.revision ? std::to_string(*request.revision + 1) : tr("Current PDF"));
        cyui::endProperties();
    }
    if (details.truncated) notice("The displayed object was truncated by the parser.");
    copy_button("##copy-syntax", details.syntax);
    ImGui::SameLine();
    cyui::textFaint("%s", tr("Copy the syntax").c_str());
    const auto lines = std::ranges::count(details.syntax, '\n') + 1;
    const auto wanted = static_cast<float>(std::clamp<std::ptrdiff_t>(lines, 3, 400)) * ImGui::GetTextLineHeight() +
        2 * ImGui::GetStyle().WindowPadding.y;
    const auto height = std::max(cyui::dp(120), std::min(wanted, ImGui::GetContentRegionAvail().y));
    const cyui::ScopedColor ground(ImGuiCol_ChildBg, cyui::palette().bg0);
    if (ImGui::BeginChild("##syntax", {0, height}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        const cyui::ScopedFont fixed(cyui::monoFont());
        text(details.syntax);
    }
    ImGui::EndChild();
}

} // namespace cydoclab::ui

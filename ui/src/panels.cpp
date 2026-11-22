#include "panel_detail.hpp"

#include <algorithm>

namespace cydoclab::ui {
using namespace detail;
namespace {

const char* format_name(DocumentFormat format) {
    return name(format, {"Unknown", "PDF", "ZIP", "OLE compound", "PNG", "JPEG", "TIFF"});
}

const char* indicator_name(PdfIndicatorKind kind) {
    return name(kind, {"JavaScript", "Launch action", "URI", "External file", "Open action", "Additional actions", "Embedded file"});
}

void object_list(const char* caption, const std::vector<PdfObjectRef>& objects, std::size_t revision,
                 std::optional<PdfObjectRequest>& request) {
    cyui::ScopedID group(caption);
    if (objects.empty() || !section(caption)) return;
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(objects.size()));
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const auto ref = objects[static_cast<std::size_t>(i)];
            cyui::ScopedID row(i);
            if (ImGui::Selectable(object_ref(ref).c_str())) request = PdfObjectRequest{ref, revision};
        }
    }
    cyui::endSection();
}

void revision_history(const PdfReport& report, std::optional<PdfObjectRequest>& request) {
    if (!report.revision_history_complete) notice("The revision history is incomplete.");
    if (report.revisions.empty()) empty("No revisions available", "The report contains no revision entries.");
    for (std::size_t i = 0; i < report.revisions.size(); ++i) {
        cyui::ScopedID scope(static_cast<int>(i));
        const auto caption = indexed("Revision", i) + "###revision";
        if (!cyui::beginSection(caption.c_str(), i + 1 == report.revisions.size())) continue;
        const auto& revision = report.revisions[i];
        if (cyui::beginProperties("##revision")) {
            number("Xref offset", revision.xref_offset);
            number("End offset", revision.end_offset);
            number("Added objects", revision.added.size());
            number("Replaced objects", revision.replaced.size());
            number("Removed objects", revision.removed.size());
            cyui::endProperties();
        }
        object_list("Added objects", revision.added, i, request);
        object_list("Replaced objects", revision.replaced, i, request);
        if (i > 0) object_list("Removed objects", revision.removed, i - 1, request);
        cyui::endSection();
    }
}

void current_objects(const PdfReport& report, PdfPanelState& state, std::optional<PdfObjectRequest>& request) {
    const auto hint = tr("Filter objects");
    cyui::filterBox("##object-filter", state.objects, {.hint = hint.c_str()});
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
            const auto row = static_cast<std::size_t>(i);
            const auto index = state.objects.active() ? matches[row] : row;
            const auto& object = report.objects[index];
            cyui::ScopedID scope(static_cast<int>(index));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::Selectable(object_ref(object.ref).c_str())) request = PdfObjectRequest{object.ref, {}};
            ImGui::TableNextColumn();
            text(object.kind);
            ImGui::TableNextColumn();
            text(object.type);
            ImGui::TableNextColumn();
            text(object.subtype);
            ImGui::TableNextColumn();
            if (object.location.offset) text(std::to_string(*object.location.offset));
            else if (object.location.object_stream && object.location.stream_index) {
                text(std::to_string(*object.location.object_stream) + " / " + std::to_string(*object.location.stream_index));
            }
        }
    }
    ImGui::EndTable();
}

void page_fonts(const PdfReport& report, std::optional<PdfObjectRequest>& request) {
    if (report.pages.empty()) empty("No pages available", "The report contains no page entries.");
    for (std::size_t i = 0; i < report.pages.size(); ++i) {
        cyui::ScopedID scope(static_cast<int>(i));
        const auto& page = report.pages[i];
        const auto caption = tr("Page") + " " + std::to_string(page.number) + "###page";
        if (!cyui::beginSection(caption.c_str(), i == 0)) continue;
        if (page.fonts.empty()) text(tr("No font resources were recorded for this page."));
        else if (table("##fonts", {"Resource", "Font", "Subtype", "Embedded", "Object"})) {
            for (std::size_t j = 0; j < page.fonts.size(); ++j) {
                cyui::ScopedID row(static_cast<int>(j));
                const auto& font = page.fonts[j];
                ImGui::TableNextRow();
                cell(font.resource_name);
                cell(font.base_font);
                cell(font.subtype);
                cell(tr(font.embedded ? "Yes" : "No"));
                ImGui::TableNextColumn();
                if (font.object && ImGui::Selectable(object_ref(*font.object).c_str())) {
                    request = PdfObjectRequest{*font.object, {}};
                }
            }
            ImGui::EndTable();
        }
        cyui::endSection();
    }
}

void indicators(const PdfReport& report, std::optional<PdfObjectRequest>& request) {
    if (!report.indicator_search_complete) notice("The indicator search is incomplete.");
    if (report.indicators.empty()) {
        empty("No indicators reported", "Review the scan coverage and diagnostics.");
        return;
    }
    if (!table("##indicators", {"Kind", "Object", "Path", "Target"})) return;
    for (std::size_t i = 0; i < report.indicators.size(); ++i) {
        const auto& indicator = report.indicators[i];
        cyui::ScopedID row(static_cast<int>(i));
        ImGui::TableNextRow();
        cell(tr(indicator_name(indicator.kind)));
        ImGui::TableNextColumn();
        if (indicator.object && ImGui::Selectable(object_ref(*indicator.object).c_str())) {
            request = PdfObjectRequest{*indicator.object, {}};
        }
        cell(indicator.path);
        cell(indicator.target);
    }
    ImGui::EndTable();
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
    cyui::ScopedID scope(id);
    cyui::heading(tr("Document").c_str(), 2);
    if (cyui::beginProperties("##document")) {
        field("Name", document.name());
        field("Format", tr(format_name(document.format())));
        number("Bytes", document.bytes().size());
        field("SHA-256", document.digest());
        cyui::endProperties();
    }
}

std::optional<PdfObjectRequest> draw_pdf(const char* id, const PdfReport& report, PdfPanelState& state) {
    cyui::ScopedID scope(id);
    std::optional<PdfObjectRequest> request;
    cyui::heading(tr("PDF structure").c_str(), 2);
    if (cyui::beginProperties("##pdf-summary")) {
        field("PDF version", report.pdf_version);
        field("Parser version", report.parser_version);
        field("SHA-256", report.sha256);
        number("Pages", report.pages.size());
        number("Signature dictionaries", report.signatures.size());
        flag("Encrypted", report.encrypted);
        flag("Linearized", report.linearized);
        cyui::endProperties();
    }
    diagnostics(report.warnings);
    if (ImGui::BeginTabBar("##pdf-tabs")) {
        if (ImGui::BeginTabItem(label("Revisions").c_str())) {
            revision_history(report, request);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(label("Objects").c_str())) {
            current_objects(report, state, request);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(label("Fonts").c_str())) {
            page_fonts(report, request);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(label("Indicators").c_str())) {
            indicators(report, request);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    return request;
}

void draw_pdf_object(const char* id, const PdfObjectRequest& request, const PdfObjectDetails& details) {
    cyui::ScopedID scope(id);
    cyui::sectionTitle(tr("Object syntax").c_str());
    if (cyui::beginProperties("##object-source")) {
        field("Object", object_ref(request.object));
        field("Revision", request.revision ? std::to_string(*request.revision + 1) : tr("Current PDF"));
        cyui::endProperties();
    }
    if (details.truncated) notice("The displayed object was truncated by the parser.");
    const auto lines = std::clamp<std::ptrdiff_t>(std::ranges::count(details.syntax, '\n') + 1, 3, 13);
    const auto height = static_cast<float>(lines) * ImGui::GetTextLineHeight() + 2 * ImGui::GetStyle().WindowPadding.y;
    if (ImGui::BeginChild("##syntax", {0, height}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        cyui::ScopedFont fixed(cyui::monoFont());
        text(details.syntax);
    }
    ImGui::EndChild();
}

} // namespace cydoclab::ui

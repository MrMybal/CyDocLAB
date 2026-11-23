#pragma once

#include <cydoclab/ui.hpp>
#include <cydoclab/ui_widgets.hpp>

#include <functional>
#include <initializer_list>
#include <span>
#include <string_view>

namespace cydoclab::ui::detail {

inline std::string translation_key(std::string_view english) {
    return "cydoclab.ui." + std::string(english);
}

inline std::string tr(const char* english) { return cyui::tr(translation_key(english).c_str(), english); }
inline std::string label(const char* english) { return cyui::trLabel(translation_key(english).c_str(), english); }

// Replaces each "{}" in a translated pattern with the next argument.
std::string format(std::string pattern, std::initializer_list<std::string_view> values);

inline void text(std::string_view value) {
    if (!value.empty()) ImGui::TextUnformatted(value.data(), value.data() + value.size());
}

inline void wrapped(std::string_view value) {
    ImGui::PushTextWrapPos(0);
    text(value);
    ImGui::PopTextWrapPos();
}

void dim_wrapped(std::string_view value);
void mono_wrapped(std::string_view value);

inline void field(const char* caption, std::string_view value) {
    if (value.empty()) return;
    cyui::property(tr(caption).c_str());
    wrapped(value);
}

// A digest or identifier in the code font, with a copy button.
void hash_field(const char* caption, std::string_view value);
using ui::copy_button;
using ui::tone_colour;

inline void number(const char* caption, auto value) { field(caption, std::to_string(value)); }
inline void flag(const char* caption, bool value) { field(caption, tr(value ? "Yes" : "No")); }

inline std::string object_ref(PdfObjectRef ref) {
    return std::to_string(ref.number) + " " + std::to_string(ref.generation) + " R";
}

template <typename Enum>
const char* name(Enum value, std::initializer_list<const char*> names) {
    const auto index = static_cast<std::size_t>(value);
    return index < names.size() ? names.begin()[index] : "Unknown";
}

inline void status_badge(const char* english, cyui::Tone tone) {
    cyui::badge(tr(english).c_str(), tone);
}

// A property row whose value is a coloured status badge.
void status_field(const char* caption, const char* english, cyui::Tone tone);

inline std::string indexed(const char* english, std::size_t index) {
    return tr(english) + " " + std::to_string(index + 1);
}

inline bool section(const char* english, bool expanded = false) {
    return cyui::beginSection(label(english).c_str(), expanded);
}

inline void empty(const char* title, const char* message) {
    cyui::emptyState(tr(title).c_str(), tr(message).c_str(), cyui::icon::document);
}

inline void notice(const char* message) { cyui::callout(cyui::Tone::warning, tr(message).c_str()); }

inline void diagnostics(const std::vector<std::string>& entries) {
    if (entries.empty() || !section("Diagnostics")) return;
    for (const auto& entry : entries) wrapped(entry);
    cyui::endSection();
}

// Every diagnostic in a flat list, for a dedicated "Diagnostics" view.
void diagnostic_list(const std::vector<std::string>& entries);

inline bool table(const char* id, std::initializer_list<const char*> columns) {
    constexpr auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
        ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY |
        ImGuiTableFlags_NoBordersInBodyUntilResize;
    if (!ImGui::BeginTable(id, static_cast<int>(columns.size()), flags)) return false;
    ImGui::TableSetupScrollFreeze(0, 1);
    for (auto* column : columns) ImGui::TableSetupColumn(tr(column).c_str());
    ImGui::TableHeadersRow();
    return true;
}

// A table that sizes to its rows instead of filling the pane.
inline bool inline_table(const char* id, std::initializer_list<const char*> columns) {
    constexpr auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
        ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable(id, static_cast<int>(columns.size()), flags)) return false;
    for (auto* column : columns) ImGui::TableSetupColumn(tr(column).c_str());
    ImGui::TableHeadersRow();
    return true;
}

inline void cell(std::string_view value) {
    ImGui::TableNextColumn();
    wrapped(value);
}

// ---- Layout -------------------------------------------------------------------

struct Stat {
    const char* caption; // English, translated when drawn.
    std::string value;
    cyui::Tone tone = cyui::Tone::neutral;
};

// A row of summary tiles that wraps on narrow panes.
void stats(std::initializer_list<Stat> tiles);

// A panel title with a dimmed subtitle line.
void header(const char* english_title, std::string_view subtitle);

// Joined view buttons with already translated labels.
bool views(const char* id, std::initializer_list<std::string> labels, int& current);

// "Indicators (3)" from an English caption.
inline std::string counted(const char* english, std::size_t count) {
    return tr(english) + " (" + std::to_string(count) + ")";
}

inline std::string size_text(std::uint64_t bytes) { return format_size(bytes); }

inline void split(const char* id, float weight, const std::function<void()>& first, const std::function<void()>& second) {
    split_panes(id, weight, first, second);
}

inline bool row(std::string_view primary, std::string_view note, ImU32 dot, bool selected) {
    return list_row(primary, note, dot, selected);
}

// Shown in a detail pane when nothing is selected.
void hint(const char* english);

// Two blocks of text compared side by side.
void compare_text(const char* left_caption, std::string_view left, const char* right_caption, std::string_view right);

#if defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL)
struct Overlay {
    RasterRectangle bounds;
    ImU32 colour;
    bool selected = false;
};

struct ViewerResult {
    std::optional<std::size_t> clicked; // Index of the clicked overlay.
};

// A zoomable raster view. Overlays use top-left raster coordinates.
ViewerResult scan_viewer(const char* id, const ScanPreview* preview, std::size_t width, std::size_t height,
                         ScanViewState& view, std::span<const Overlay> overlays);

std::string bounds_text(RasterRectangle rect);
#endif

} // namespace cydoclab::ui::detail

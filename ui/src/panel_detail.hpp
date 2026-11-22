#pragma once

#include <cydoclab/ui.hpp>

#include <initializer_list>
#include <string_view>

namespace cydoclab::ui::detail {

inline std::string translation_key(std::string_view english) {
    return "cydoclab.ui." + std::string(english);
}

inline std::string tr(const char* english) { return cyui::tr(translation_key(english).c_str(), english); }
inline std::string label(const char* english) { return cyui::trLabel(translation_key(english).c_str(), english); }

inline void text(std::string_view value) {
    if (!value.empty()) ImGui::TextUnformatted(value.data(), value.data() + value.size());
}

inline void wrapped(std::string_view value) {
    ImGui::PushTextWrapPos(0);
    text(value);
    ImGui::PopTextWrapPos();
}

inline void field(const char* caption, std::string_view value) {
    if (value.empty()) return;
    cyui::property(tr(caption).c_str());
    wrapped(value);
}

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

inline bool table(const char* id, std::initializer_list<const char*> columns) {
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

} // namespace cydoclab::ui::detail

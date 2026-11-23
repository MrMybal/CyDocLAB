#include "panel_detail.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace cydoclab::ui::detail {

std::string format(std::string pattern, std::initializer_list<std::string_view> values) {
    std::size_t at = 0;
    for (const auto value : values) {
        at = pattern.find("{}", at);
        if (at == std::string::npos) break;
        pattern.replace(at, 2, value);
        at += value.size();
    }
    return pattern;
}

void dim_wrapped(std::string_view value) {
    const cyui::ScopedColor colour(ImGuiCol_Text, cyui::palette().textDim);
    wrapped(value);
}

void mono_wrapped(std::string_view value) {
    const cyui::ScopedFont font(cyui::monoFont());
    wrapped(value);
}

void copy_button_impl(const char* id, std::string_view value) {
    const cyui::ScopedID scope(id);
    const auto caption = tr("Copy");
    const auto size = ImGui::GetTextLineHeight() + ImGui::GetStyle().FramePadding.y;
    if (cyui::iconButton(cyui::icon::copy, caption.c_str(), false, 0, {size, size})) {
        ImGui::SetClipboardText(std::string(value).c_str());
        cyui::notify(tr("Copied to the clipboard.").c_str(), cyui::Tone::success, 2.0f);
    }
}

void hash_field(const char* caption, std::string_view value) {
    if (value.empty()) return;
    cyui::property(tr(caption).c_str());
    copy_button(caption, value);
    ImGui::SameLine(0, cyui::dp(4));
    mono_wrapped(value);
}

void status_field(const char* caption, const char* english, cyui::Tone tone) {
    cyui::property(tr(caption).c_str());
    status_badge(english, tone);
}

void diagnostic_list(const std::vector<std::string>& entries) {
    if (entries.empty()) {
        empty("No diagnostics", "The analysis recorded no diagnostic message.");
        return;
    }
    if (!ImGui::BeginChild("##diagnostics", {0, 0})) {
        ImGui::EndChild();
        return;
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const cyui::ScopedID id(static_cast<int>(i));
        cyui::statusDot(cyui::palette().warning);
        ImGui::SameLine();
        wrapped(entries[i]);
        cyui::space(2);
    }
    ImGui::EndChild();
}

void stats(std::initializer_list<Stat> tiles) {
    std::vector<StatTile> items;
    items.reserve(tiles.size());
    for (const auto& tile : tiles) items.push_back({tr(tile.caption), tile.value, tile.tone});
    stat_tiles(items);
}

bool panel_titles = true;

void header(const char* english_title, std::string_view subtitle) {
    const std::string sub(subtitle);
    if (panel_titles) cyui::panelHeader(tr(english_title).c_str(), sub.empty() ? nullptr : sub.c_str());
    else if (!sub.empty()) cyui::textFaint("%s", sub.c_str());
    cyui::space(4);
}

std::string size_text_impl(std::uint64_t bytes) {
    if (bytes < 1024) return std::to_string(bytes) + " " + tr("bytes");
    constexpr const char* units[]{"KB", "MB", "GB"};
    auto value = static_cast<double>(bytes) / 1024;
    std::size_t unit = 0;
    while (value >= 1024 && unit + 1 < std::size(units)) {
        value /= 1024;
        ++unit;
    }
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), value < 10 ? "%.1f %s" : "%.0f %s", value, units[unit]);
    return buffer;
}

bool views(const char* id, std::initializer_list<std::string> labels, int& current) {
    std::vector<const char*> pointers;
    for (const auto& item : labels) pointers.push_back(item.c_str());
    current = std::clamp(current, 0, static_cast<int>(labels.size()) - 1);
    const auto changed = cyui::segmented(id, pointers.data(), static_cast<int>(pointers.size()), &current);
    cyui::space(4);
    return changed;
}

void split_impl(const char* id, float weight, const std::function<void()>& first, const std::function<void()>& second) {
    const auto height = std::max(ImGui::GetContentRegionAvail().y, cyui::dp(260));
    constexpr auto flags = ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp |
        ImGuiTableFlags_NoPadOuterX;
    if (!ImGui::BeginTable(id, 2, flags, {0, height})) return;
    ImGui::TableSetupColumn("##first", ImGuiTableColumnFlags_WidthStretch, weight);
    ImGui::TableSetupColumn("##second", ImGuiTableColumnFlags_WidthStretch, 1 - weight);
    const auto inner = height - 2 * ImGui::GetStyle().CellPadding.y - 1;
    ImGui::TableNextRow(ImGuiTableRowFlags_None, inner);
    ImGui::TableNextColumn();
    {
        // The same top padding as the second pane keeps both panes aligned.
        const cyui::ScopedVar padding(ImGuiStyleVar_WindowPadding, cyui::dp(0, 4));
        if (ImGui::BeginChild("##first", {0, inner}, ImGuiChildFlags_AlwaysUseWindowPadding)) first();
        ImGui::EndChild();
    }
    ImGui::TableNextColumn();
    {
        const cyui::ScopedVar padding(ImGuiStyleVar_WindowPadding, cyui::dp(10, 4));
        if (ImGui::BeginChild("##second", {0, inner}, ImGuiChildFlags_AlwaysUseWindowPadding)) second();
        ImGui::EndChild();
    }
    ImGui::EndTable();
}

bool row_impl(std::string_view primary, std::string_view note, ImU32 dot, bool selected) {
    const auto height = ImGui::GetFrameHeight();
    const auto clicked = ImGui::Selectable("##row", selected, ImGuiSelectableFlags_None, {0, height});
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    auto* draw = ImGui::GetWindowDrawList();
    const auto& p = cyui::palette();
    auto x = min.x + cyui::dp(6);
    const auto middle = (min.y + max.y) * 0.5f;
    if (dot) {
        draw->AddCircleFilled({x + cyui::dp(4), middle}, cyui::dp(4), dot);
        x += cyui::dp(14);
    }
    const std::string first(primary), second(note);
    const auto note_width = second.empty() ? 0.0f : ImGui::CalcTextSize(second.c_str()).x;
    const auto text_y = middle - ImGui::GetFontSize() * 0.5f;
    cyui::clippedText(draw, {x, text_y}, std::max(0.0f, max.x - x - note_width - cyui::dp(14)), p.text, first.c_str());
    if (!second.empty()) draw->AddText({max.x - note_width - cyui::dp(6), text_y}, p.textDim, second.c_str());
    return clicked;
}

void hint(const char* english) {
    cyui::space(16);
    const auto message = tr(english);
    const auto width = ImGui::GetContentRegionAvail().x;
    const auto size = ImGui::CalcTextSize(message.c_str(), nullptr, false, width);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (width - size.x) * 0.5f));
    const cyui::ScopedColor colour(ImGuiCol_Text, cyui::palette().textFaint);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(size.x, width) + 1);
    text(message);
    ImGui::PopTextWrapPos();
}

void compare_text(const char* left_caption, std::string_view left, const char* right_caption, std::string_view right) {
    if (!ImGui::BeginTable("##compare", 2, ImGuiTableFlags_BordersInner | ImGuiTableFlags_SizingStretchSame)) return;
    ImGui::TableSetupColumn(tr(left_caption).c_str());
    ImGui::TableSetupColumn(tr(right_caption).c_str());
    ImGui::TableHeadersRow();
    ImGui::TableNextRow();
    const auto empty_text = tr("No text recognized");
    ImGui::TableNextColumn();
    if (left.empty()) cyui::textFaint("%s", empty_text.c_str());
    else mono_wrapped(left);
    ImGui::TableNextColumn();
    if (right.empty()) cyui::textFaint("%s", empty_text.c_str());
    else mono_wrapped(right);
    ImGui::EndTable();
}

#if defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL)
std::string bounds_text(RasterRectangle rect) {
    return "(" + std::to_string(rect.left) + ", " + std::to_string(rect.top) + ") – (" + std::to_string(rect.right) +
        ", " + std::to_string(rect.bottom) + ") · " + std::to_string(rect.right - rect.left) + " × " +
        std::to_string(rect.bottom - rect.top) + " px";
}

ViewerResult scan_viewer(const char* id, const ScanPreview* preview, std::size_t width, std::size_t height,
                         ScanViewState& view, std::span<const Overlay> overlays) {
    ViewerResult result;
    const cyui::ScopedID scope(id);
    if (width == 0 || height == 0) {
        hint("No raster is available for this report.");
        return result;
    }
    const auto w = static_cast<float>(width);
    const auto h = static_cast<float>(height);
    const auto& p = cyui::palette();

    bool fit = false;
    float factor = 1;
    if (cyui::iconButton(cyui::icon::zoomOut, tr("Zoom out").c_str())) factor = 1 / 1.25f;
    ImGui::SameLine(0, cyui::dp(2));
    if (cyui::iconButton(cyui::icon::zoomIn, tr("Zoom in").c_str())) factor = 1.25f;
    ImGui::SameLine();
    if (cyui::button(label("Fit").c_str(), cyui::Variant::ghost)) fit = true;
    ImGui::SameLine(0, cyui::dp(2));
    if (cyui::button("1:1##actual", cyui::Variant::ghost)) view.zoom = 1;
    ImGui::SameLine();
    cyui::toggleSwitch(label("All findings").c_str(), &view.all_findings);

    const auto footer = ImGui::GetTextLineHeightWithSpacing();
    const ImVec2 size{std::max(ImGui::GetContentRegionAvail().x, cyui::dp(120)),
        std::max(ImGui::GetContentRegionAvail().y - footer, cyui::dp(180))};
    const auto origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    const auto hovered = ImGui::IsItemHovered();
    const auto active = ImGui::IsItemActive();
    const auto wheel = cyui::itemWheel();
    auto& io = ImGui::GetIO();
    const auto fit_zoom = std::min(size.x / w, size.y / h) * 0.96f;
    const auto min_zoom = std::max(0.01f, fit_zoom * 0.25f);
    constexpr float max_zoom = 32;
    if (view.zoom <= 0 || fit || (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))) {
        view.zoom = fit_zoom;
        view.center = {w / 2, h / 2};
    }
    if (view.center.x < 0 || view.center.y < 0) view.center = {w / 2, h / 2};
    if (factor != 1) view.zoom = std::clamp(view.zoom * factor, min_zoom, max_zoom);
    if (view.focus) {
        const auto& rect = *view.focus;
        const auto rw = std::max(1.0f, static_cast<float>(rect.right - rect.left));
        const auto rh = std::max(1.0f, static_cast<float>(rect.bottom - rect.top));
        const auto wanted = std::clamp(std::min(size.x / (rw * 3), size.y / (rh * 3)), fit_zoom, 6.0f);
        if (view.zoom < wanted) view.zoom = wanted;
        view.center = {static_cast<float>(rect.left) + rw / 2, static_cast<float>(rect.top) + rh / 2};
        view.focus.reset();
    }
    const ImVec2 middle{origin.x + size.x / 2, origin.y + size.y / 2};
    const auto to_raster = [&](ImVec2 screen) {
        return ImVec2{view.center.x + (screen.x - middle.x) / view.zoom, view.center.y + (screen.y - middle.y) / view.zoom};
    };
    if (hovered && wheel != 0) {
        const auto anchor = to_raster(io.MousePos);
        view.zoom = std::clamp(view.zoom * std::pow(1.2f, wheel), min_zoom, max_zoom);
        view.center = {anchor.x - (io.MousePos.x - middle.x) / view.zoom, anchor.y - (io.MousePos.y - middle.y) / view.zoom};
    }
    auto* storage = ImGui::GetStateStorage();
    const auto dragged_key = ImGui::GetID("##dragged");
    if (ImGui::IsItemActivated()) storage->SetBool(dragged_key, false);
    const auto threshold = cyui::dp(3);
    if (active && (ImGui::IsMouseDragging(ImGuiMouseButton_Left, threshold) ||
                   ImGui::IsMouseDragging(ImGuiMouseButton_Middle, threshold))) {
        storage->SetBool(dragged_key, true);
        view.center.x -= io.MouseDelta.x / view.zoom;
        view.center.y -= io.MouseDelta.y / view.zoom;
    }
    view.center.x = std::clamp(view.center.x, 0.0f, w);
    view.center.y = std::clamp(view.center.y, 0.0f, h);
    const auto to_screen = [&](float x, float y) {
        return ImVec2{middle.x + (x - view.center.x) * view.zoom, middle.y + (y - view.center.y) * view.zoom};
    };

    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 end{origin.x + size.x, origin.y + size.y};
    draw->PushClipRect(origin, end, true);
    draw->AddRectFilled(origin, end, p.bg0);
    const auto page_min = to_screen(0, 0);
    const auto page_max = to_screen(w, h);
    if (preview && preview->texture.GetTexID() != ImTextureID_Invalid) {
        draw->AddImage(preview->texture, page_min, page_max, preview->uv_min, preview->uv_max);
    } else {
        draw->AddRectFilled(page_min, page_max, cyui::rgb(0xf4f4f4));
    }
    draw->AddRect(page_min, page_max, p.lineStrong);
    const auto minimum = cyui::dp(5);
    const auto draw_overlay = [&](const Overlay& item) {
        auto a = to_screen(static_cast<float>(item.bounds.left), static_cast<float>(item.bounds.top));
        auto b = to_screen(static_cast<float>(item.bounds.right), static_cast<float>(item.bounds.bottom));
        if (b.x - a.x < minimum) { const auto grow = (minimum - (b.x - a.x)) / 2; a.x -= grow; b.x += grow; }
        if (b.y - a.y < minimum) { const auto grow = (minimum - (b.y - a.y)) / 2; a.y -= grow; b.y += grow; }
        if (item.selected) {
            draw->AddRectFilled(a, b, cyui::alpha(item.colour, 0.22f));
            draw->AddRect({a.x - cyui::dp(2), a.y - cyui::dp(2)}, {b.x + cyui::dp(2), b.y + cyui::dp(2)},
                cyui::alpha(item.colour, 0.45f), 0, 0, cyui::dp(1));
            draw->AddRect(a, b, item.colour, 0, 0, cyui::dp(2.5f));
        } else {
            draw->AddRectFilled(a, b, cyui::alpha(item.colour, 0.08f));
            draw->AddRect(a, b, cyui::alpha(item.colour, 0.85f), 0, 0, cyui::dp(1.25f));
        }
    };
    for (const auto& item : overlays) if (!item.selected && view.all_findings) draw_overlay(item);
    for (const auto& item : overlays) if (item.selected) draw_overlay(item);
    draw->PopClipRect();

    const auto pixel = to_raster(io.MousePos);
    const auto inside = hovered && pixel.x >= 0 && pixel.y >= 0 && pixel.x < w && pixel.y < h;
    if (inside && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !storage->GetBool(dragged_key)) {
        float best = 0;
        for (std::size_t i = 0; i < overlays.size(); ++i) {
            const auto& rect = overlays[i].bounds;
            if (!overlays[i].selected && !view.all_findings) continue;
            if (pixel.x < static_cast<float>(rect.left) || pixel.x >= static_cast<float>(rect.right) ||
                pixel.y < static_cast<float>(rect.top) || pixel.y >= static_cast<float>(rect.bottom)) continue;
            const auto area = static_cast<float>(rect.right - rect.left) * static_cast<float>(rect.bottom - rect.top);
            if (!result.clicked || area < best) {
                result.clicked = i;
                best = area;
            }
        }
    }
    std::string status = std::to_string(width) + " × " + std::to_string(height) + " px · " +
        std::to_string(static_cast<int>(std::lround(view.zoom * 100))) + " %";
    if (inside) {
        status += " · x " + std::to_string(static_cast<int>(pixel.x)) + "  y " + std::to_string(static_cast<int>(pixel.y));
    }
    cyui::textFaint("%s", status.c_str());
    if (size.x > cyui::dp(420)) {
        const auto help = tr("Wheel: zoom · drag: move · double-click: fit");
        ImGui::SameLine();
        cyui::alignRight(ImGui::CalcTextSize(help.c_str()).x);
        cyui::textFaint("%s", help.c_str());
    }
    return result;
}
#endif

} // namespace cydoclab::ui::detail

namespace cydoclab::ui {

ImU32 tone_colour(cyui::Tone tone) {
    return tone == cyui::Tone::neutral ? cyui::palette().textFaint : cyui::toneColour(tone);
}

void copy_button(const char* id, std::string_view value) { detail::copy_button_impl(id, value); }
void set_panel_titles(bool visible) { detail::panel_titles = visible; }

#if defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL)
std::optional<std::size_t> draw_raster(const char* id, const ScanPreview* preview, std::size_t width, std::size_t height,
                                       ScanViewState& view, std::span<const RasterOverlay> overlays) {
    return detail::scan_viewer(id, preview, width, height, view, overlays).clicked;
}
#endif
std::string format_size(std::uint64_t bytes) { return detail::size_text_impl(bytes); }

void split_panes(const char* id, float weight, const std::function<void()>& first, const std::function<void()>& second) {
    detail::split_impl(id, weight, first, second);
}

bool list_row(std::string_view primary, std::string_view note, ImU32 dot, bool selected) {
    return detail::row_impl(primary, note, dot, selected);
}

std::optional<std::size_t> stat_tiles(std::span<const StatTile> tiles) {
    std::optional<std::size_t> clicked;
    if (tiles.empty()) return clicked;
    const auto& p = cyui::palette();
    const auto spacing = ImGui::GetStyle().ItemSpacing.x;
    const auto available = ImGui::GetContentRegionAvail().x;
    const auto count = static_cast<int>(tiles.size());
    const auto per_row = std::clamp(static_cast<int>((available + spacing) / (cyui::dp(116) + spacing)), 1, count);
    const auto width = std::floor((available - spacing * static_cast<float>(per_row - 1)) / static_cast<float>(per_row));
    float value_height = 0, caption_height = 0;
    {
        const cyui::ScopedFont bold(cyui::boldFont(), 1.4f);
        value_height = ImGui::GetFontSize();
    }
    {
        const cyui::ScopedFont small(nullptr, 0.85f);
        caption_height = ImGui::GetFontSize();
    }
    const auto pad = cyui::dp(10);
    const auto height = pad * 2 + value_height + cyui::dp(4) + caption_height;
    const auto rounding = cyui::dp(cyui::metrics().roundingLarge);
    for (std::size_t index = 0; index < tiles.size(); ++index) {
        const auto& tile = tiles[index];
        if (index % static_cast<std::size_t>(per_row) != 0) ImGui::SameLine(0, spacing);
        const cyui::ScopedID id(static_cast<int>(index));
        const auto at = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##tile", {width, height})) clicked = index;
        const auto hovered = ImGui::IsItemHovered();
        if (hovered) cyui::tooltip((tile.caption + " : " + tile.value).c_str());
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 end{at.x + width, at.y + height};
        draw->AddRectFilled(at, end, hovered ? p.bg3 : p.bg2, rounding);
        draw->AddRect(at, end, tile.active ? p.accent : p.line, rounding, 0, tile.active ? cyui::dp(1.5f) : 1.0f);
        const auto colour = tile.tone == cyui::Tone::neutral ? p.text : cyui::toneColour(tile.tone);
        if (tile.tone != cyui::Tone::neutral) {
            draw->AddRectFilled({at.x, at.y + rounding}, {at.x + cyui::dp(3), end.y - rounding}, colour);
        }
        {
            const cyui::ScopedFont bold(cyui::boldFont(), 1.4f);
            cyui::clippedText(draw, {at.x + pad + cyui::dp(2), at.y + pad}, width - 2 * pad, colour, tile.value.c_str());
        }
        const cyui::ScopedFont small(nullptr, 0.85f);
        cyui::clippedText(draw, {at.x + pad + cyui::dp(2), at.y + pad + value_height + cyui::dp(4)}, width - 2 * pad,
            p.textDim, tile.caption.c_str());
    }
    cyui::space(4);
    return clicked;
}

} // namespace cydoclab::ui

#pragma once

// Layout pieces shared by the CyDocLab panels, for hosts that build views around them.
// They draw with CyUI's palette and metrics inside the current ImGui window.

#include <cyui/Core.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace cydoclab::ui {

struct StatTile {
    std::string caption; // Displayed as given.
    std::string value;
    cyui::Tone tone = cyui::Tone::neutral;
    bool active = false; // Outlined with the accent, for tiles used as filters.
};

// A row of summary tiles that wraps on narrow panes. Returns the index of a clicked tile.
std::optional<std::size_t> stat_tiles(std::span<const StatTile> tiles);

// Two panes side by side with a draggable divider, filling the remaining height.
// `weight` is the initial share of the first pane.
void split_panes(const char* id, float weight, const std::function<void()>& first, const std::function<void()>& second);

// A full-width selectable row: a status dot, a primary label and a dimmed right-aligned note.
// Push a unique ID around each row.
bool list_row(std::string_view primary, std::string_view note, ImU32 dot, bool selected);

// A small icon button that copies `value` to the clipboard and confirms with a notification.
void copy_button(const char* id, std::string_view value);

// "758 bytes", "12.4 KB", "3 MB" in the current CyUI locale.
std::string format_size(std::uint64_t bytes);

// The palette colour of a tone; neutral is the faint text colour.
ImU32 tone_colour(cyui::Tone tone);

// Hosts that title their views themselves can hide the panel titles. Subtitles and summaries stay.
// Call from the rendering thread.
void set_panel_titles(bool visible);

} // namespace cydoclab::ui

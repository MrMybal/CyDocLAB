#include "workspace.hpp"

#include <algorithm>
#include <fstream>
#include <ranges>

namespace app {
namespace {

using cydoclab::DocumentFormat;

const char* severity_name(Severity value) {
    constexpr const char* names[]{"High", "Medium", "Low", "Info", "Confirmed"};
    return names[static_cast<int>(value)];
}

cyui::Tone severity_tone(Severity value) {
    switch (value) {
    case Severity::high: return cyui::Tone::error;
    case Severity::medium: return cyui::Tone::warning;
    case Severity::low: return cyui::Tone::info;
    case Severity::ok: return cyui::Tone::success;
    default: return cyui::Tone::neutral;
    }
}

const char* state_name(SlotState value) {
    constexpr const char* names[]{"Not run", "Queued", "Running", "Done", "Failed", "Cancelled"};
    return names[static_cast<int>(value)];
}

cyui::Tone state_tone(SlotState value) {
    switch (value) {
    case SlotState::queued:
    case SlotState::running: return cyui::Tone::accent;
    case SlotState::done: return cyui::Tone::success;
    case SlotState::failed: return cyui::Tone::error;
    case SlotState::cancelled: return cyui::Tone::warning;
    default: return cyui::Tone::neutral;
    }
}

std::string format_name(const Identity& identity) {
    if (identity.asic) return "ASiC-E";
    constexpr const char* names[]{"Unknown", "PDF", "ZIP", "OLE compound", "PNG", "JPEG", "TIFF"};
    return tr(names[static_cast<int>(identity.format)]);
}

std::string utf8(const std::filesystem::path& value) {
    const auto text = value.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

void open_location(const std::filesystem::path& location) {
    auto text = utf8(location.lexically_normal());
    std::ranges::replace(text, '\\', '/');
    if (!SDL_OpenURL(("file:///" + text).c_str())) cyui::notify(SDL_GetError(), cyui::Tone::error, 5.0f);
}

void wrapped_dim(const std::string& value) {
    const cyui::ScopedColor colour(ImGuiCol_Text, cyui::palette().textDim);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(value.c_str());
    ImGui::PopTextWrapPos();
}

std::string with_icon(const char* icon, const std::string& text) {
    return cyui::iconsAvailable() ? std::string(icon) + "  " + text : text;
}

// The number of findings that need attention for one analysis.
std::size_t attention(const std::vector<Finding>& findings, int analysis) {
    return static_cast<std::size_t>(std::ranges::count_if(findings, [&](const Finding& item) {
        return item.mode == analysis && item.severity <= Severity::low;
    }));
}

// A scrolling page whose content keeps a readable width, centred in the window.
bool begin_page(const char* id, float max_width) {
    const auto available = ImGui::GetContentRegionAvail().x;
    const auto width = std::min(available, cyui::dp(max_width));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (available - width) * 0.5f));
    return ImGui::BeginChild(id, {width, 0}, ImGuiChildFlags_None);
}

void end_page(float = 0) { ImGui::EndChild(); }

} // namespace

void Workspace::shortcuts() {
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, ImGuiInputFlags_RouteGlobal)) browse(Pick::document);
    if (ImGui::Shortcut(ImGuiKey_F5, ImGuiInputFlags_RouteGlobal) && !document.empty()) {
        if (page == Page::analysis) run(mode);
        else run_planned();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_W, ImGuiInputFlags_RouteGlobal) && !document.empty()) close_document();
}

void Workspace::draw() {
    shortcuts();
    top_bar();
    status_bar();
    sidebar();
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    const cyui::ScopedVar padding(ImGuiStyleVar_WindowPadding, cyui::dp(18, 14));
    if (ImGui::Begin("##main", nullptr, flags)) {
        switch (page) {
        case Page::overview: overview(); break;
        case Page::analysis: analysis_page(); break;
        case Page::settings: settings_page(); break;
        case Page::log: log_page(); break;
        }
    }
    ImGui::End();
}

void Workspace::top_bar() {
    if (cyui::beginTopBar("##top")) {
        ImGui::AlignTextToFramePadding();
        if (document.empty()) {
            cyui::textFaint("%s", tr("No document open").c_str());
        } else {
            if (cyui::iconsAvailable()) {
                cyui::textColoured(cyui::palette().accent, "%s", cyui::icon::document);
                ImGui::SameLine();
            }
            const auto name = identity ? identity->name : utf8(path(document.c_str()).filename());
            {
                const cyui::ScopedFont bold(cyui::boldFont());
                ImGui::TextUnformatted(name.c_str());
            }
            if (ImGui::IsItemHovered()) cyui::tooltip(document.c_str());
            if (identity) {
                ImGui::SameLine();
                if (identity->error.empty()) {
                    cyui::badge(format_name(*identity).c_str(), cyui::Tone::accent);
                    ImGui::SameLine();
                    cyui::textDim("%s", cydoclab::ui::format_size(identity->bytes).c_str());
                } else {
                    cyui::badge(tr("Unreadable").c_str(), cyui::Tone::error);
                }
            } else {
                ImGui::SameLine();
                cyui::spinner("##identifying", 6);
            }
        }
        const auto open_label = with_icon(cyui::icon::openFile, tr("Open…")) + "###open";
        const auto close_label = with_icon(cyui::icon::close, tr("Close")) + "###close";
        const auto run_label = with_icon(cyui::icon::play, tr("Run analyses")) + "###run";
        const auto cancel_label = with_icon(cyui::icon::stop, tr("Cancel")) + "###cancel";
        const auto spacing = ImGui::GetStyle().ItemSpacing.x;
        auto width = cyui::buttonWidth(open_label.c_str());
        if (!document.empty()) {
            width += spacing + cyui::buttonWidth(close_label.c_str());
            width += spacing + cyui::buttonWidth((busy() ? cancel_label : run_label).c_str());
        }
        ImGui::SameLine();
        cyui::alignRight(width);
        if (cyui::button(open_label.c_str(), document.empty() ? cyui::Variant::primary : cyui::Variant::secondary)) {
            browse(Pick::document);
        }
        cyui::tooltip("Ctrl+O");
        if (!document.empty()) {
            ImGui::SameLine();
            if (cyui::button(close_label.c_str(), cyui::Variant::ghost)) close_document();
            cyui::tooltip("Ctrl+W");
            ImGui::SameLine();
            if (busy()) {
                const cyui::ScopedDisabled pending(cancelling && queue.empty());
                if (cyui::button(cancel_label.c_str(), cyui::Variant::danger)) cancel_all();
            } else {
                if (cyui::button(run_label.c_str(), cyui::Variant::primary)) {
                    if (std::ranges::none_of(slots, [](const Slot& slot) { return slot.planned; })) plan_recommended();
                    run_planned();
                    if (!busy()) {
                        cyui::notify(tr("No selected analysis is ready to run. Review the analysis list.").c_str(), cyui::Tone::warning, 5);
                    }
                }
                cyui::tooltip((tr("Runs the analyses selected on the overview.") + " (F5)").c_str());
            }
        }
    }
    cyui::endTopBar();
}

void Workspace::sidebar() {
    if (cyui::beginSidebar("##nav", 228)) {
        cyui::sidebarHeader("CyDocLab", "0.1");
        const auto& items = current_findings();
        cyui::sidebarGroup(tr("CASE").c_str());
        const auto points = std::ranges::count_if(items, [](const Finding& item) { return item.severity <= Severity::medium; });
        const auto overview_badge = points ? std::to_string(points) : std::string{};
        if (cyui::sidebarItem(cyui::icon::home, label("Overview").c_str(), page == Page::overview,
                              overview_badge.empty() ? nullptr : overview_badge.c_str())) page = Page::overview;
        cyui::sidebarGroup(tr("ANALYSES").c_str());
        for (int analysis = 0; analysis < mode_count; ++analysis) {
            if (!available(analysis)) continue;
            const auto& slot = slots[static_cast<std::size_t>(analysis)];
            std::string badge;
            switch (slot.state) {
            case SlotState::queued:
            case SlotState::running: badge = "…"; break;
            case SlotState::failed: badge = "!"; break;
            case SlotState::done: {
                const auto count = attention(items, analysis);
                badge = count ? std::to_string(count) : "OK";
                break;
            }
            default: break;
            }
            const auto& info = mode_info(analysis);
            if (identity && !applicable(analysis) && badge.empty()) badge = "—";
            const auto caption = tr(info.name) + "###nav-" + std::string(info.key);
            if (cyui::sidebarItem(info.icon, caption.c_str(), page == Page::analysis && mode == analysis,
                                  badge.empty() ? nullptr : badge.c_str())) {
                page = Page::analysis;
                mode = analysis;
            }
            if (ImGui::IsItemHovered()) cyui::tooltip(tr(info.description).c_str());
        }
        cyui::sidebarGroup(tr("APPLICATION").c_str());
        if (cyui::sidebarItem(cyui::icon::list, label("Application log").c_str(), page == Page::log)) {
            page = Page::log;
            log_loaded = false;
        }
        if (cyui::sidebarItem(cyui::icon::settings, label("Settings").c_str(), page == Page::settings)) page = Page::settings;
        if (cyui::sidebarItem(cyui::icon::help, label("Manual").c_str(), false)) {
            const auto manual = root() / "Documentation" / "Documentation.html";
            if (std::filesystem::exists(manual)) open_location(manual);
            else cyui::notify(tr("The offline manual is not included in this build.").c_str(), cyui::Tone::warning, 5);
        }
    }
    cyui::endSidebar();
}

void Workspace::status_bar() {
    if (cyui::beginStatusBar("##status")) {
        if (active) {
            cyui::spinner("##busy", 5);
            ImGui::SameLine();
            auto message = format(tr(cancelling ? "Cancelling: {}" : "Analyzing: {}"), {tr(mode_info(*active).name)});
            if (!queue.empty()) message += " · " + format(tr("{} queued"), {std::to_string(queue.size())});
            cyui::statusText(cyui::Tone::accent, "%s", message.c_str());
        } else if (identifying.valid()) {
            cyui::statusText(cyui::Tone::neutral, "%s", tr("Reading and hashing the document…").c_str());
        } else if (!error.empty()) {
            cyui::statusText(cyui::Tone::error, "%s", error.c_str());
        } else {
            cyui::statusText(cyui::Tone::neutral, "%s", tr("Ready").c_str());
        }
        std::string modules;
        for (int analysis = 0; analysis < mode_count; ++analysis) {
            if (!available(analysis)) continue;
            if (!modules.empty()) modules += " · ";
            modules += tr(mode_info(analysis).name);
        }
        const auto right = tr("Modules") + " : " + modules + "   ·   v0.1.0";
        ImGui::SameLine();
        const cyui::ScopedFont small(nullptr, 0.86f);
        cyui::alignRight(ImGui::CalcTextSize(right.c_str()).x);
        cyui::statusText(cyui::Tone::neutral, "%s", right.c_str());
    }
    cyui::endStatusBar();
}

void Workspace::welcome() {
    constexpr float width = 760;
    if (!begin_page("##welcome", width)) {
        end_page(width);
        return;
    }
    const auto& p = cyui::palette();
    const auto column = std::min(ImGui::GetContentRegionAvail().x, cyui::dp(width));
    cyui::space(18);
    cyui::heading(tr("Document forensics").c_str(), 1);
    wrapped_dim(tr("Open a PDF, an Office file, a scanned image or an ASiC-E archive. CyDocLab examines a private copy and never modifies the original."));
    cyui::space(14);

    // Drop zone.
    const auto height = cyui::dp(170);
    const auto at = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##drop", {column, height})) browse(Pick::document);
    const auto hovered = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 end{at.x + column, at.y + height};
    const auto rounding = cyui::dp(cyui::metrics().roundingLarge + 4);
    draw->AddRectFilled(at, end, hovered ? cyui::alpha(p.accent, 0.08f) : p.bg2, rounding);
    // Dashed outline.
    const auto dash = cyui::dp(8), gap = cyui::dp(6);
    const auto outline = hovered ? p.accent : p.lineStrong;
    for (float x = at.x + rounding; x < end.x - rounding; x += dash + gap) {
        const auto stop = std::min(x + dash, end.x - rounding);
        draw->AddLine({x, at.y}, {stop, at.y}, outline, cyui::dp(1.5f));
        draw->AddLine({x, end.y}, {stop, end.y}, outline, cyui::dp(1.5f));
    }
    for (float y = at.y + rounding; y < end.y - rounding; y += dash + gap) {
        const auto stop = std::min(y + dash, end.y - rounding);
        draw->AddLine({at.x, y}, {at.x, stop}, outline, cyui::dp(1.5f));
        draw->AddLine({end.x, y}, {end.x, stop}, outline, cyui::dp(1.5f));
    }
    const auto centre = (at.x + end.x) * 0.5f;
    auto y = at.y + cyui::dp(30);
    if (cyui::iconsAvailable()) {
        const cyui::ScopedFont big(cyui::uiFont(), 2.4f);
        const auto size = ImGui::CalcTextSize(cyui::icon::openFile);
        draw->AddText({centre - size.x / 2, y}, p.accent, cyui::icon::openFile);
        y += size.y + cyui::dp(10);
    }
    {
        const cyui::ScopedFont bold(cyui::boldFont(), 1.15f);
        const auto title = tr("Drop a document here");
        const auto size = ImGui::CalcTextSize(title.c_str());
        draw->AddText({centre - size.x / 2, y}, p.text, title.c_str());
        y += size.y + cyui::dp(6);
    }
    const auto subtitle = tr("or click to choose a file (Ctrl+O)");
    const auto size = ImGui::CalcTextSize(subtitle.c_str());
    draw->AddText({centre - size.x / 2, y}, p.textDim, subtitle.c_str());
    cyui::space(18);

    if (!preferences.recent.empty()) {
        cyui::sectionTitle(tr("Recent documents").c_str());
        for (std::size_t i = 0; i < preferences.recent.size(); ++i) {
            const cyui::ScopedID id(static_cast<int>(i));
            const auto file = path(preferences.recent[i].c_str());
            std::error_code ignored;
            const auto exists = std::filesystem::exists(file, ignored);
            const auto name = utf8(file.filename());
            const auto folder = utf8(file.parent_path());
            if (cydoclab::ui::list_row(name, folder, exists ? p.accent : p.textFaint, false) && exists) {
                open_document(preferences.recent[i]);
                end_page(width);
                return;
            }
            if (ImGui::IsItemHovered()) cyui::tooltip(exists ? preferences.recent[i].c_str() : tr("This file is no longer available.").c_str());
        }
        if (cyui::linkText(tr("Clear the list").c_str())) {
            preferences.recent.clear();
            save_preferences();
        }
        cyui::space(16);
    }

    cyui::sectionTitle(tr("Analyses in this build").c_str());
    if (ImGui::BeginTable("##capabilities", 2, ImGuiTableFlags_SizingStretchSame)) {
        for (int analysis = 0; analysis < mode_count; ++analysis) {
            const auto& info = mode_info(analysis);
            ImGui::TableNextColumn();
            const auto included = available(analysis);
            if (cyui::iconsAvailable()) {
                cyui::textColoured(included ? p.accent : p.textFaint, "%s", info.icon);
                ImGui::SameLine();
            }
            {
                const cyui::ScopedFont bold(cyui::boldFont());
                const cyui::ScopedColor colour(ImGuiCol_Text, included ? p.text : p.textFaint);
                ImGui::TextUnformatted(tr(info.name).c_str());
            }
            if (!included) {
                ImGui::SameLine();
                cyui::badge(tr("Not in this build").c_str(), cyui::Tone::neutral);
            }
            wrapped_dim(tr(info.description));
            cyui::space(6);
        }
        ImGui::EndTable();
    }
    cyui::space(8);
    cyui::callout(cyui::Tone::info, tr("Findings are points to examine, not verdicts. Review each one with its location, coverage and diagnostics against the original file.").c_str());
    end_page(width);
}

void Workspace::analysis_options(int analysis, bool compact) {
    const cyui::ScopedID scope(analysis);
    const auto field_width = -cyui::buttonWidth(tr("Browse…").c_str()) - ImGui::GetStyle().ItemSpacing.x;
    auto& slot = slots[static_cast<std::size_t>(analysis)];
    const auto pdf_document = identity && identity->format == DocumentFormat::pdf;
    if ((analysis == ocr || analysis == visual) && pdf_document && !compact) {
        ImGui::AlignTextToFramePadding();
        cyui::textDim("%s", tr("Page").c_str());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(cyui::dp(110));
        ImGui::InputInt("##page", &slot.page);
        const auto pages = page_count();
        slot.page = std::clamp(slot.page, 1, pages > 0 ? pages : 1'000'000);
        if (pages > 0) {
            ImGui::SameLine();
            cyui::textFaint("%s", format(tr("of {}"), {std::to_string(pages)}).c_str());
        }
    }
    if (analysis == ocr) {
        cyui::textDim("%s", tr("Tesseract data folder").c_str());
        cyui::textField("##tessdata", tessdata.data(), static_cast<int>(tessdata.size()), tr("Folder with .traineddata files").c_str(), field_width);
        if (ImGui::IsItemDeactivatedAfterEdit()) save_preferences();
        ImGui::SameLine();
        if (cyui::button(label("Browse…").c_str())) browse(Pick::data);
        cyui::textDim("%s", tr("OCR languages").c_str());
        cyui::textField("##languages", languages.data(), static_cast<int>(languages.size()), "fra+eng", -1);
        if (ImGui::IsItemDeactivatedAfterEdit()) save_preferences();
    }
    if (analysis == signatures || analysis == archive) {
        cyui::textDim("%s", tr(analysis == archive ? "Timestamp trust anchors (PEM, optional)" : "Trust anchors (PEM, optional)").c_str());
        cyui::textField("##pem", certificate.data(), static_cast<int>(certificate.size()), tr("No trust anchor").c_str(), field_width);
        if (ImGui::IsItemDeactivatedAfterEdit()) save_preferences();
        ImGui::SameLine();
        if (cyui::button(label("Browse…").c_str())) browse(Pick::certificate);
    }
    if (analysis == archive) {
        cyui::textDim("%s", tr("Historical LOTL signer SHA-256").c_str());
        cyui::helpMarker(tr("Obtain this digest independently, for example from the Official Journal of the EU.").c_str());
        cyui::textField("##pin", archive_pin.data(), static_cast<int>(archive_pin.size()), "0123…cdef", -1);
        if (ImGui::IsItemDeactivatedAfterEdit()) save_preferences();
    }
}

void Workspace::case_column() {
    const auto& p = cyui::palette();
    if (cyui::beginCard("##identity", tr("Document").c_str())) {
        if (!identity) {
            cyui::spinner("##reading", 7);
            ImGui::SameLine();
            cyui::textDim("%s", tr("Reading and hashing the document…").c_str());
        } else if (!identity->error.empty()) {
            cyui::callout(cyui::Tone::error, identity->error.c_str());
        } else if (cyui::beginProperties("##identity-properties", 82)) {
            cyui::property(tr("Name").c_str());
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(identity->name.c_str());
            ImGui::PopTextWrapPos();
            cyui::property(tr("Format").c_str());
            cyui::badge(format_name(*identity).c_str(), identity->format == DocumentFormat::unknown ? cyui::Tone::warning : cyui::Tone::accent);
            cyui::property(tr("Size").c_str());
            cyui::textDim("%s (%llu %s)", cydoclab::ui::format_size(identity->bytes).c_str(),
                static_cast<unsigned long long>(identity->bytes), tr("bytes").c_str());
            cyui::property("SHA-256");
            cydoclab::ui::copy_button("##sha", identity->sha256);
            ImGui::SameLine(0, cyui::dp(4));
            {
                const cyui::ScopedFont mono(cyui::monoFont(), 0.92f);
                ImGui::PushTextWrapPos(0);
                ImGui::TextUnformatted(identity->sha256.c_str());
                ImGui::PopTextWrapPos();
            }
            cyui::property(tr("Location").c_str());
            {
                const cyui::ScopedColor colour(ImGuiCol_Text, p.textDim);
                ImGui::PushTextWrapPos(0);
                ImGui::TextUnformatted(utf8(path(document.c_str()).parent_path()).c_str());
                ImGui::PopTextWrapPos();
            }
            if (cyui::linkText(tr("Show in folder").c_str())) open_location(path(document.c_str()).parent_path());
            cyui::endProperties();
        }
        // Reports carry the digest of the snapshot they analysed.
        for (const auto& slot : slots) {
            if (identity && identity->error.empty() && slot.report && slot.report->document.digest() != identity->sha256) {
                cyui::callout(cyui::Tone::error, tr("The file changed after it was opened. Reports and the displayed digest disagree.").c_str());
                break;
            }
        }
    }
    cyui::endCard();
    cyui::space(10);

    if (cyui::beginCard("##plan", tr("Analyses").c_str())) {
        if (identity && identity->error.empty() && identity->format == DocumentFormat::unknown) {
            cyui::callout(cyui::Tone::warning, tr("The format of this file is not recognized. No analysis applies to it.").c_str());
        }
        bool others = false;
        for (int analysis = 0; analysis < mode_count; ++analysis) {
            if (!available(analysis)) continue;
            if (!applicable(analysis)) {
                others = true;
                continue;
            }
            const cyui::ScopedID id(analysis);
            auto& slot = slots[static_cast<std::size_t>(analysis)];
            const auto& info = mode_info(analysis);
            ImGui::Checkbox("##planned", &slot.planned);
            ImGui::SameLine();
            {
                const cyui::ScopedFont bold(cyui::boldFont());
                if (ImGui::Selectable(tr(info.name).c_str(), false, ImGuiSelectableFlags_None,
                                      {ImGui::CalcTextSize(tr(info.name).c_str()).x, 0})) {
                    page = Page::analysis;
                    mode = analysis;
                }
            }
            ImGui::SameLine();
            cyui::badge(tr(state_name(slot.state)).c_str(), state_tone(slot.state));
            if (slot.state == SlotState::done && slot.report_page > 0 && (analysis == ocr || analysis == visual) &&
                identity->format == DocumentFormat::pdf) {
                ImGui::SameLine();
                cyui::textFaint("%s", format(tr("page {}"), {std::to_string(slot.report_page)}).c_str());
            }
            ImGui::Indent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x);
            {
                const cyui::ScopedFont small(nullptr, 0.92f);
                wrapped_dim(tr(info.description));
            }
            if (slot.planned) analysis_options(analysis, false);
            if (const auto missing = missing_requirement(analysis); slot.planned && !missing.empty()) {
                cyui::textColoured(p.warning, "%s", missing.c_str());
            }
            if (slot.state == SlotState::failed) cyui::textColoured(p.error, "%s", slot.error.c_str());
            ImGui::Unindent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x);
            cyui::space(6);
        }
        if (others && identity) {
            cyui::textFaint("%s", format(tr("Other analyses do not apply to {} files."), {format_name(*identity)}).c_str());
        }
        cyui::space(4);
        const auto ready = std::ranges::count_if(std::views::iota(0, static_cast<int>(mode_count)), [&](int analysis) {
            return slots[static_cast<std::size_t>(analysis)].planned && available(analysis) && applicable(analysis) &&
                missing_requirement(analysis).empty();
        });
        {
            const cyui::ScopedDisabled none(ready == 0 || !identity);
            const auto caption = with_icon(cyui::icon::play, format(tr("Run {} selected analyses"), {std::to_string(ready)})) + "###run-selected";
            if (cyui::primaryButton(caption.c_str(), {-1, 0})) run_planned();
        }
        if (cyui::linkText(tr("Select the recommended analyses").c_str())) plan_recommended();
        ImGui::SameLine();
        cyui::textFaint("·");
        ImGui::SameLine();
        if (cyui::toggleSwitch(label("Run automatically on open").c_str(), &preferences.auto_run)) save_preferences();
    }
    cyui::endCard();
}

void Workspace::findings_column() {
    cyui::heading(tr("Findings").c_str(), 2);
    wrapped_dim(tr("Points to examine across the completed analyses, most important first. Select a finding to open it in its analysis."));
    cyui::space(6);
    const auto& items = current_findings();
    std::array<std::size_t, 5> counts{};
    for (const auto& item : items) ++counts[static_cast<std::size_t>(item.severity)];
    std::vector<cydoclab::ui::StatTile> tiles;
    for (int level = 0; level < 5; ++level) {
        const auto severity = static_cast<Severity>(level);
        tiles.push_back({tr(severity_name(severity)), std::to_string(counts[static_cast<std::size_t>(level)]),
            counts[static_cast<std::size_t>(level)] ? severity_tone(severity) : cyui::Tone::neutral, findings_filter == level});
    }
    if (const auto clicked = cydoclab::ui::stat_tiles(tiles)) {
        findings_filter = findings_filter == static_cast<int>(*clicked) ? -1 : static_cast<int>(*clicked);
    }

    for (int analysis = 0; analysis < mode_count; ++analysis) {
        const auto& slot = slots[static_cast<std::size_t>(analysis)];
        if (slot.state != SlotState::failed) continue;
        const cyui::ScopedID id(analysis);
        cyui::callout(cyui::Tone::error, (tr(mode_info(analysis).name) + " : " + slot.error).c_str());
    }
    const auto completed = std::ranges::any_of(slots, [](const Slot& slot) { return slot.report != nullptr; });
    if (!completed) {
        if (busy()) {
            cyui::space(20);
            cyui::spinner("##waiting", 9);
            ImGui::SameLine();
            cyui::textDim("%s", tr("Analyses in progress. Findings appear as each analysis completes.").c_str());
        } else {
            cyui::emptyState(tr("No findings yet").c_str(), tr("Select analyses on the left and run them to collect findings.").c_str(),
                cyui::icon::search);
        }
        return;
    }
    if (counts[0] + counts[1] + counts[2] == 0) {
        cyui::callout(cyui::Tone::success, tr("The completed analyses raised no point that needs attention.").c_str());
    }
    const auto hint = tr("Filter findings");
    cyui::filterBox("##findings-filter", findings_query, {.hint = hint.c_str()});
    cyui::space(2);
    constexpr auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable |
        ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBodyUntilResize;
    if (!ImGui::BeginTable("##findings", 4, flags)) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(tr("Severity").c_str(), ImGuiTableColumnFlags_WidthFixed, cyui::dp(92));
    ImGui::TableSetupColumn(tr("Analysis").c_str(), ImGuiTableColumnFlags_WidthStretch, 0.9f);
    ImGui::TableSetupColumn(tr("Finding").c_str(), ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn(tr("Detail").c_str(), ImGuiTableColumnFlags_WidthStretch, 2.2f);
    ImGui::TableHeadersRow();
    std::optional<Target> selected;
    std::size_t shown = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        if (findings_filter >= 0 && static_cast<int>(item.severity) != findings_filter) continue;
        const auto analysis_name = tr(mode_info(item.mode).name);
        if (findings_query.active() && !findings_query.matches(item.title, item.detail + " " + analysis_name)) continue;
        ++shown;
        const cyui::ScopedID id(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Selectable("##finding", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                              {0, ImGui::GetFrameHeight()})) {
            selected = item.target;
        }
        ImGui::SameLine(0, 0);
        cyui::badge(tr(severity_name(item.severity)).c_str(), severity_tone(item.severity));
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        cyui::textDim("%s", analysis_name.c_str());
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(item.title.c_str());
        ImGui::PopTextWrapPos();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        wrapped_dim(item.detail);
    }
    ImGui::EndTable();
    if (shown == 0 && !items.empty()) cyui::textFaint("%s", tr("No finding matches the filter.").c_str());
    if (selected) reveal(*selected);
}

void Workspace::overview() {
    if (document.empty()) {
        welcome();
        return;
    }
    const auto left = std::clamp(ImGui::GetContentRegionAvail().x * 0.36f, cyui::dp(330), cyui::dp(440));
    if (ImGui::BeginChild("##case", {left, 0})) case_column();
    ImGui::EndChild();
    ImGui::SameLine(0, cyui::dp(18));
    if (ImGui::BeginChild("##findings-column", {0, 0})) findings_column();
    ImGui::EndChild();
}

void Workspace::analysis_page() {
    const auto& p = cyui::palette();
    const auto& info = mode_info(mode);
    auto& slot = slots[static_cast<std::size_t>(mode)];

    // Header: title, state and actions.
    if (cyui::iconsAvailable()) {
        const cyui::ScopedFont big(cyui::uiFont(), 1.5f);
        cyui::textColoured(p.accent, "%s", info.icon);
        ImGui::SameLine();
    }
    cyui::heading(tr(info.name).c_str(), 1);
    ImGui::SameLine();
    cyui::badge(tr(state_name(slot.state)).c_str(), state_tone(slot.state));
    const auto can_run = available(mode) && !document.empty() && applicable(mode) && missing_requirement(mode).empty();
    const auto run_label = with_icon(cyui::icon::refresh, tr(slot.report ? "Run again" : "Run")) + "###run-one";
    const auto copy_label = with_icon(cyui::icon::copy, tr("Copy JSON summary")) + "###copy-json";
    const auto folder_label = with_icon(cyui::icon::folder, tr("Report folder")) + "###report-folder";
    const auto spacing = ImGui::GetStyle().ItemSpacing.x;
    auto width = cyui::buttonWidth(run_label.c_str());
    if (slot.report) width += 2 * spacing + cyui::buttonWidth(copy_label.c_str()) + cyui::buttonWidth(folder_label.c_str());
    ImGui::SameLine();
    cyui::alignRight(width);
    {
        const cyui::ScopedDisabled blocked(!can_run || slot.state == SlotState::queued || slot.state == SlotState::running);
        if (cyui::button(run_label.c_str(), slot.report ? cyui::Variant::secondary : cyui::Variant::primary)) run(mode);
        cyui::tooltip("F5");
    }
    if (slot.report) {
        ImGui::SameLine();
        if (cyui::button(copy_label.c_str())) {
            ImGui::SetClipboardText(slot.report->summary.c_str());
            cyui::notify(tr("JSON summary copied to the clipboard.").c_str(), cyui::Tone::success, 2.5f);
        }
        ImGui::SameLine();
        {
            const cyui::ScopedDisabled no_output(slot.output.empty());
            if (cyui::button(folder_label.c_str())) open_location(path(slot.output.c_str()).parent_path());
            if (!slot.output.empty()) cyui::tooltip(slot.output.c_str());
        }
    }
    wrapped_dim(tr(info.description));
    cyui::space(6);

    if (!available(mode)) {
        cyui::emptyState(tr("Not included in this build").c_str(),
            tr("Rebuild CyDocLab with the matching module to enable this analysis.").c_str(), cyui::icon::info);
        return;
    }
    if (document.empty()) {
        cyui::emptyState(tr("No document open").c_str(), tr("Open a document to run this analysis.").c_str(), cyui::icon::openFile);
        if (cyui::primaryButton(label("Open…").c_str())) browse(Pick::document);
        return;
    }
    if (identity && !applicable(mode)) {
        cyui::emptyState(tr("Not applicable").c_str(),
            format(tr("This analysis does not apply to {} files."), {format_name(*identity)}).c_str(), cyui::icon::info);
        return;
    }
    // Page stepper for page-based analyses of a PDF.
    if ((mode == ocr || mode == visual) && identity && identity->format == DocumentFormat::pdf) {
        const auto pages = page_count();
        auto wanted = slot.page;
        ImGui::AlignTextToFramePadding();
        cyui::textDim("%s", tr("Page").c_str());
        ImGui::SameLine();
        if (cyui::iconButton(cyui::icon::chevronLeft, tr("Previous page").c_str())) --wanted;
        ImGui::SameLine(0, cyui::dp(2));
        ImGui::SetNextItemWidth(cyui::dp(64));
        auto typed = slot.page;
        ImGui::InputInt("##page", &typed, 0, 0);
        if (ImGui::IsItemDeactivatedAfterEdit()) wanted = typed;
        ImGui::SameLine(0, cyui::dp(2));
        if (cyui::iconButton(cyui::icon::chevronRight, tr("Next page").c_str())) ++wanted;
        if (pages > 0) {
            ImGui::SameLine();
            cyui::textFaint("%s", format(tr("of {}"), {std::to_string(pages)}).c_str());
        } else {
            ImGui::SameLine();
            cyui::textFaint("%s", tr("(run the PDF structure analysis to know the page count)").c_str());
        }
        wanted = std::clamp(wanted, 1, pages > 0 ? pages : 1'000'000);
        if (wanted != slot.page) {
            slot.page = wanted;
            if (can_run && slot.report_page != wanted) run(mode);
        }
    }
    const auto missing = missing_requirement(mode);
    if (!missing.empty() || (mode == ocr && !slot.report) || (!slot.report && (mode == signatures || mode == archive))) {
        if (cyui::beginCard("##options", tr("Options").c_str())) {
            analysis_options(mode, true);
            if (!missing.empty()) cyui::textColoured(p.warning, "%s", missing.c_str());
        }
        cyui::endCard();
        cyui::space(6);
    }
    if (slot.state == SlotState::failed) cyui::callout(cyui::Tone::error, slot.error.c_str());
    if (slot.state == SlotState::queued || slot.state == SlotState::running) {
        cyui::progressBar(-1, {-1, cyui::dp(4)});
        cyui::textDim("%s", tr(slot.state == SlotState::queued ? "Waiting for the analyses in progress…" : "Analysis in progress…").c_str());
    }
    if (slot.report) {
        if (slot.state == SlotState::done && slot.report_page > 0 && slot.report_page != slot.page &&
            (mode == ocr || mode == visual)) {
            cyui::callout(cyui::Tone::info, format(tr("The report below shows page {}."), {std::to_string(slot.report_page)}).c_str());
        }
        if (ImGui::BeginChild("##report", {0, 0})) report_view(mode);
        ImGui::EndChild();
    } else if (slot.state == SlotState::idle || slot.state == SlotState::cancelled) {
        cyui::emptyState(tr("Not run yet").c_str(), tr("Run this analysis to see its report here.").c_str(), info.icon);
    }
}

void Workspace::report_view(int analysis) {
    using namespace cydoclab;
    auto& slot = slots[static_cast<std::size_t>(analysis)];
#if defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL)
    ui::ScanPreview picture{ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(slot.texture.get())))};
    const auto* preview = slot.texture ? &picture : nullptr;
#endif
    std::visit([&]<typename T>(const T& value) {
        if constexpr (std::is_same_v<T, PdfReport>) {
            const auto showing = object && structure.selected_object && object->object == structure.selected_object->object &&
                object->revision == structure.selected_object->revision;
            if (const auto request = ui::draw_pdf("structure", value, structure, showing && object_details ? &*object_details : nullptr)) {
                load_object(*request);
            }
        }
#ifdef CYDOCLAB_UI_OFFICE
        else if constexpr (std::is_same_v<T, OfficeReport>) ui::draw_office("office", value, office_state);
#endif
#ifdef CYDOCLAB_UI_OCR
        else if constexpr (std::is_same_v<T, PdfScanComparison>) ui::draw_ocr("ocr", value, ocr_state, preview);
#endif
#ifdef CYDOCLAB_UI_VISUAL
        else if constexpr (std::is_same_v<T, VisualScanReport>) ui::draw_visual("scan", value, visual_state, preview);
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
        else if constexpr (std::is_same_v<T, PdfSignatureReport>) ui::draw_signatures("signatures", value, signature_state);
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
        else if constexpr (std::is_same_v<T, EidasArchiveReport>) ui::draw_archive("archive", value);
#endif
    }, slot.report->payload);
}

void Workspace::settings_page() {
    constexpr float width = 720;
    if (!begin_page("##settings", width)) {
        end_page(width);
        return;
    }
    cyui::heading(tr("Settings").c_str(), 1);
    cyui::space(8);
    bool changed = false;
    if (cyui::beginCard("##appearance", tr("Appearance").c_str())) {
        if (cyui::beginProperties("##appearance-properties", 170)) {
            cyui::property(tr("Language").c_str());
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##language", preferences.locale == "fr" ? "Français" : "English")) {
                if (ImGui::Selectable("English", preferences.locale == "en")) { preferences.locale = "en"; changed = true; }
                if (ImGui::Selectable("Français", preferences.locale == "fr")) { preferences.locale = "fr"; changed = true; }
                ImGui::EndCombo();
            }
            cyui::property(tr("Theme").c_str());
            std::string current = preferences.theme;
            for (const auto& item : cyui::builtInThemes()) if (item.key == preferences.theme) current = item.name;
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##theme", current.c_str())) {
                for (const auto& item : cyui::builtInThemes()) {
                    if (ImGui::Selectable(item.name.c_str(), preferences.theme == item.key)) {
                        preferences.theme = item.key;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            cyui::property(tr("Text size").c_str());
            ImGui::SetNextItemWidth(-1);
            ImGui::SliderFloat("##text-size", &preferences.scale, .8f, 1.6f, "%.2f");
            changed |= ImGui::IsItemDeactivatedAfterEdit();
            if (ImGui::IsItemEdited()) ImGui::GetStyle().FontScaleMain = preferences.scale;
            cyui::endProperties();
        }
    }
    cyui::endCard();
    if (changed) {
        cyui::setLocale(preferences.locale.c_str());
        cyui::setTheme(preferences.theme.c_str());
        ImGui::GetStyle().FontScaleMain = preferences.scale;
        save_preferences();
    }
    cyui::space(10);
    if (cyui::beginCard("##defaults", tr("Analysis defaults").c_str())) {
        if (cyui::toggleSwitch(label("Run the recommended analyses when a document is opened").c_str(), &preferences.auto_run)) save_preferences();
        cyui::space(6);
        cyui::sectionTitle(tr("OCR comparison").c_str());
        analysis_options(ocr, true);
        cyui::space(6);
        cyui::sectionTitle(tr("PDF signatures").c_str());
        analysis_options(signatures, true);
        if (available(archive)) {
            cyui::space(6);
            cyui::sectionTitle(tr("ASiC-E archive").c_str());
            const cyui::ScopedID archive_scope("archive-pin");
            cyui::textDim("%s", tr("Historical LOTL signer SHA-256").c_str());
            cyui::textField("##pin", archive_pin.data(), static_cast<int>(archive_pin.size()), "0123…cdef", -1);
            if (ImGui::IsItemDeactivatedAfterEdit()) save_preferences();
        }
    }
    cyui::endCard();
    cyui::space(10);
    if (cyui::beginCard("##data", tr("Data").c_str())) {
        wrapped_dim(tr("Each analysis works on a private copy of the document. Reports and copies are kept in the job folder."));
        cyui::space(4);
        if (cyui::button(with_icon(cyui::icon::folder, tr("Open the job folder")).c_str())) open_location(root() / "data" / "jobs");
        ImGui::SameLine();
        if (cyui::button(with_icon(cyui::icon::folder, tr("Open the settings folder")).c_str())) open_location(settings);
    }
    cyui::endCard();
    cyui::space(10);
    if (cyui::beginCard("##about", tr("About").c_str())) {
        ImGui::TextUnformatted("CyDocLab 0.1.0");
        wrapped_dim(tr("Static document forensics with the CyDocLab C++20 engine."));
        cyui::space(4);
        cyui::sectionTitle(tr("Licenses").c_str());
        for (const auto* line : {"CyDocLab · Apache-2.0", "CyToolsCore · MIT", "CyUI · MIT", "Dear ImGui · MIT", "SDL · zlib",
                                 "qpdf · Apache-2.0", "PDFium · BSD", "Tesseract · Apache-2.0", "OpenSSL · Apache-2.0"}) {
            cyui::textDim("%s", line);
        }
        cyui::space(4);
        if (cyui::linkText(tr("Open the licenses folder").c_str())) open_location(root() / "LICENCES");
    }
    cyui::endCard();
    end_page(width);
}

void Workspace::log_page() {
    const auto file = settings.parent_path() / "logs" / "standalone.log";
    const auto refresh = with_icon(cyui::icon::refresh, tr("Refresh")) + "###refresh";
    cyui::heading(tr("Application log").c_str(), 1);
    if (cyui::button(refresh.c_str()) || !log_loaded) {
        log.clear();
        std::ifstream input(file, std::ios::binary | std::ios::ate);
        const auto length = static_cast<std::streamoff>(input.tellg());
        const auto count = std::clamp<std::streamoff>(length, 0, 1024 * 1024);
        if (input && count > 0) {
            log.resize(static_cast<std::size_t>(count));
            input.seekg(length - count);
            input.read(log.data(), count);
            log.resize(static_cast<std::size_t>(input.gcount()));
        }
        log_loaded = true;
    }
    ImGui::SameLine();
    {
        const cyui::ScopedDisabled nothing(log.empty());
        if (cyui::button(with_icon(cyui::icon::copy, tr("Copy log")).c_str())) ImGui::SetClipboardText(log.c_str());
    }
    ImGui::SameLine();
    if (cyui::button(with_icon(cyui::icon::folder, tr("Open the log folder")).c_str())) open_location(file.parent_path());
    cyui::space(4);
    if (log.empty()) {
        cyui::emptyState(tr("No log available").c_str(), tr("Errors and analysis events are written here.").c_str(), cyui::icon::list);
        return;
    }
    std::vector<std::string_view> lines;
    for (std::size_t start = 0; start < log.size();) {
        const auto end = log.find('\n', start);
        lines.emplace_back(log.data() + start, (end == std::string::npos ? log.size() : end) - start);
        start = end == std::string::npos ? log.size() : end + 1;
    }
    const auto& p = cyui::palette();
    const cyui::ScopedColor ground(ImGuiCol_ChildBg, p.bg0);
    if (ImGui::BeginChild("##log", {0, 0}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        const cyui::ScopedFont mono(cyui::monoFont(), 0.92f);
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(lines.size()));
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const auto line = lines[static_cast<std::size_t>(i)];
                const auto colour = line.find(" ERROR ") != std::string_view::npos ? p.error :
                    line.find(" WARNING ") != std::string_view::npos ? p.warning : p.textDim;
                const cyui::ScopedColor text(ImGuiCol_Text, colour);
                ImGui::TextUnformatted(line.data(), line.data() + line.size());
            }
        }
        if (ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
}

} // namespace app

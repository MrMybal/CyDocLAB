#pragma once

#include "bridge.hpp"

#include <cydoclab/ui_widgets.hpp>

#include <SDL3/SDL.h>

#include <array>
#include <deque>
#include <future>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string_view>
#include <vector>

namespace app {

std::string tr(const char* english);
std::string label(const char* english);
// Replaces each "{}" in `pattern` with the next value.
std::string format(std::string pattern, std::initializer_list<std::string_view> values);
void register_translations();

struct ModeInfo {
    const char* name;
    const char* key; // Stable identifier for capture and summaries.
    const char* icon;
    const char* description;
};
const ModeInfo& mode_info(int mode);

struct Preferences {
    std::string locale = "en";
    std::string theme = "mid-grey";
    float scale = 1.0f;
    std::string tessdata;
    std::string languages = "eng";
    std::string certificate;
    std::string archive_pin;
    bool auto_run = true;
    std::vector<std::string> recent;

    void load(const std::filesystem::path& file);
    void save(const std::filesystem::path& file) const;
    void remember(const std::string& document);
};

struct Identity {
    std::string path;
    std::string name;
    cydoclab::DocumentFormat format = cydoclab::DocumentFormat::unknown;
    std::uint64_t bytes = 0;
    std::string sha256;
    bool asic = false;
    std::string error;
};

enum class SlotState { idle, queued, running, done, failed, cancelled };

struct Slot {
    SlotState state = SlotState::idle;
    std::unique_ptr<Report, decltype(&cdl_release)> report{nullptr, cdl_release};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};
    std::string output;
    std::string error;
    int page = 1; // Page for the next run.
    int report_page = 0; // Page of the displayed report.
    bool planned = false;
};

enum class Severity { high, medium, low, info, ok };

// Where a finding leads in its analysis view.
struct Target {
    int mode = pdf;
    int kind = 0;
    std::size_t index = 0;
};

struct Finding {
    Severity severity;
    int mode;
    std::string title;
    std::string detail;
    Target target;
};

std::vector<Finding> collect_findings(const std::array<Slot, mode_count>& slots);

enum class Page { overview, analysis, log, settings };

enum class Pick { document, data, certificate };
struct Dialog {
    std::mutex mutex;
    std::string result;
    Pick pick = Pick::document;
    bool active = false;
};

struct Platform {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    ImGuiContext* context = nullptr;
    std::u8string ini_path;
    bool platform_ready = false;
    bool renderer_ready = false;

    void start(bool capture);
    ~Platform();
};

struct Workspace {
    Platform& platform;
    Submit submit;
    Poll poll;
    Cancel cancel;
    std::filesystem::path settings;
    Preferences preferences;

    // The current case.
    std::string document;
    std::optional<Identity> identity;
    std::future<Identity> identifying;
    std::uint64_t generation = 0;
    bool pending_auto_run = false;

    std::array<Slot, mode_count> slots{};
    std::deque<int> queue;
    std::optional<int> active;
    std::uint64_t active_generation = 0;
    bool cancelling = false;
    float progress = 0;
    std::uint64_t next_poll = 0;
    std::string error;

    // Editable analysis options.
    std::array<char, 4097> tessdata{};
    std::array<char, 129> languages{};
    std::array<char, 4097> certificate{};
    std::array<char, 65> archive_pin{};

    // Navigation.
    Page page = Page::overview;
    int mode = pdf;
    int findings_filter = -1; // -1: every severity.
    cyui::TextFilter findings_query;
    std::vector<Finding> findings;
    std::string findings_locale;
    bool findings_dirty = true;
    std::string log;
    bool log_loaded = false;

    std::shared_ptr<Dialog> dialog = std::make_shared<Dialog>();

    // Panel states.
    cydoclab::ui::PdfPanelState structure;
    std::optional<cydoclab::ui::PdfObjectRequest> object;
    std::optional<cydoclab::PdfObjectDetails> object_details;
#ifdef CYDOCLAB_UI_OFFICE
    cydoclab::ui::OfficePanelState office_state;
#endif
#ifdef CYDOCLAB_UI_OCR
    cydoclab::ui::OcrPanelState ocr_state;
#endif
#ifdef CYDOCLAB_UI_VISUAL
    cydoclab::ui::VisualPanelState visual_state;
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
    cydoclab::ui::SignaturePanelState signature_state;
#endif

    // State and jobs (workspace.cpp).
    void load_preferences();
    void save_preferences();
    void open_document(const std::string& path);
    void close_document();
    void browse(Pick target);
    void tick();
    bool available(int analysis) const;
    bool applicable(int analysis) const;
    std::string missing_requirement(int analysis) const;
    void plan_recommended();
    void run(int analysis);
    void run_planned();
    void cancel_all();
    bool busy() const { return active.has_value() || !queue.empty(); }
    int page_count() const;
    void reveal(const Target& target);
    void reset_panel(int analysis);
    void load_object(const cydoclab::ui::PdfObjectRequest& request);
    const std::vector<Finding>& current_findings();
    std::filesystem::path root() const { return settings.parent_path().parent_path(); }

    // Drawing (views.cpp).
    void draw();
    void top_bar();
    void sidebar();
    void status_bar();
    void welcome();
    void overview();
    void case_column();
    void findings_column();
    void analysis_options(int analysis, bool compact);
    void analysis_page();
    void report_view(int analysis);
    void settings_page();
    void log_page();
    void shortcuts();
};

int render(const char* settings, const char* initial, const char* capture, Submit submit, Poll poll, Cancel cancel);

} // namespace app

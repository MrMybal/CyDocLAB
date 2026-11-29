#pragma once

#include "bridge.hpp"

#ifdef CYDOCLAB_UI_OCR
#include "model_hub.hpp"
#endif

#include <cydoclab/ui_widgets.hpp>

#include <SDL3/SDL.h>

#include <array>
#include <deque>
#include <future>
#include <initializer_list>
#include <map>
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
    bool use_model_hub = false;
    std::string model_hub_id;
    std::string certificate;
    std::string archive_pin;
    std::string analyst;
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

// An RGBA image kept for the exported report.
struct Thumbnail {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
    double scale = 1; // Thumbnail pixels per report raster pixel.
};

using ReportPtr = std::unique_ptr<Report, decltype(&cdl_release)>;
using TexturePtr = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;

// One run of an analysis, for one page of page-based analyses.
struct Result {
    SlotState state = SlotState::idle;
    ReportPtr report{nullptr, cdl_release};
    TexturePtr texture{nullptr, SDL_DestroyTexture};
    Thumbnail thumbnail;
    std::string output;
    std::string error;
};

struct Slot {
    std::map<int, Result> results; // Keyed by page for page-based analyses of a PDF, 0 otherwise.
    int page = 1;                  // Displayed page.
    bool planned = false;
    bool all_pages = false;
    bool expand_pages = false;     // Queue every page once the page count is known.
};

struct Job {
    int mode = pdf;
    int key = 0;
};

enum class Severity { high, medium, low, info, ok };

// Where a finding leads in its analysis view.
struct Target {
    int mode = pdf;
    int view = 0;
    std::size_t index = 0;
    int key = 0;
};

struct Finding {
    Severity severity;
    int mode;
    int key;
    std::string code;
    std::string title;
    std::string detail;
    Target target;
};

enum class Page { overview, analysis, log, settings };

enum class Pick { document, data, certificate, report };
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

// Visual comparison of a page between two revisions (compare.cpp).
struct Comparison {
    struct Raster {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> bgra;
    };
    struct Output {
        Raster before, after, difference;
        struct Box {
            int left = 0, top = 0, right = 0, bottom = 0; // Exclusive right and bottom.
        };
        std::vector<Box> regions;
        bool regions_truncated = false;
        double changed = 0; // Fraction of pixels that differ.
        std::string error;
        int failed_side = 0; // 1: the earlier revision could not be rendered, 2: the later one.
        bool size_mismatch = false;
    };
    struct Request {
        int page = 0;
        int before = -1;
        int after = -1;
        bool operator==(const Request&) const = default;
    };

    bool active = false; // The comparison view is shown instead of the report.
    Request wanted;
    Request computed;
    std::future<Output> pending;
    std::optional<Output> output;
    TexturePtr before{nullptr, SDL_DestroyTexture};
    TexturePtr after{nullptr, SDL_DestroyTexture};
    TexturePtr difference{nullptr, SDL_DestroyTexture};
    int mode = 0; // 0 side by side, 1 differences.
    std::optional<std::size_t> selected;
#if defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL)
    cydoclab::ui::ScanViewState view;
#endif
};

struct Workspace {
    Platform& platform;
    Submit submit;
    Poll poll;
    Cancel cancel;
    std::filesystem::path settings;
    std::filesystem::path installation;
    Update update;
    Preferences preferences;

    // The current case.
    std::string document;
    std::optional<Identity> identity;
    std::future<Identity> identifying;
    std::uint64_t generation = 0;
    bool pending_auto_run = false;
    std::array<char, 129> case_reference{};
    std::array<char, 129> analyst{};
    std::array<char, 8192> notes{};
    bool notes_dirty = false;

    std::array<Slot, mode_count> slots{};
    std::deque<Job> queue;
    std::optional<Job> active;
    std::uint64_t active_generation = 0;
    bool cancelling = false;
    float progress = 0;
    std::uint64_t next_poll = 0;
    std::string error;

    // Editable analysis options.
    std::array<char, 4097> tessdata{};
    std::array<char, 129> languages{};
#ifdef CYDOCLAB_UI_OCR
    std::future<std::vector<OcrCatalogModel>> fetching_models;
    std::optional<std::vector<OcrCatalogModel>> ocr_catalog;
    std::string ocr_catalog_error;
#endif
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
    Comparison comparison;

    // Panel states and the report each one shows.
    std::array<const Report*, mode_count> displayed{};
    cydoclab::ui::PdfPanelState structure;
    std::optional<cydoclab::ui::PdfObjectRequest> object;
    std::optional<cydoclab::PdfObjectDetails> object_details;
    cydoclab::ui::MetadataPanelState metadata_state;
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
    void load_case();
    bool save_case();
    void open_document(const std::string& path);
    void close_document();
    void browse(Pick target);
    void tick();
    bool available(int analysis) const;
    bool applicable(int analysis) const;
    bool paged(int analysis) const;
    int key(int analysis) const;
    std::string missing_requirement(int analysis) const;
    void plan_recommended();
    void run(int analysis);
    void run_page(int analysis, int key);
    void run_all_pages(int analysis);
    void run_planned();
    void cancel_all();
    bool busy() const { return active.has_value() || !queue.empty(); }
    int page_count() const;
    Result* shown(int analysis);
    const Result* shown(int analysis) const;
    const Report* report(int analysis) const;
    SlotState state(int analysis) const;
    std::size_t completed_pages(int analysis) const;
    void reveal(const Target& target);
    void reset_panel(int analysis);
    void load_object(const cydoclab::ui::PdfObjectRequest& request);
    const std::vector<Finding>& current_findings();
    const std::filesystem::path& root() const { return installation; }

    // Revision comparison (compare.cpp).
    void compare_tick();
    void compare_view();

    // Exported report (report.cpp).
    std::string report_html();
    void export_report(const std::string& path);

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
    void page_strip(int analysis);
    void analysis_page();
    void report_view(int analysis);
    void settings_page();
    void log_page();
    void shortcuts();
};

std::vector<Finding> collect_findings(const Workspace& workspace);
std::string utf8(const std::filesystem::path& value);

} // namespace app

#include "bridge.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <memory>
#include <mutex>
#include <type_traits>

namespace app {
namespace {

constexpr std::array mode_labels{"PDF structure", "Office inspection", "OCR comparison",
    "Scan inspection", "PDF signatures", "ASiC-E archive"};

std::string tr(const char* english) {
    return cyui::tr((std::string("doclab.app.") + english).c_str(), english);
}

std::string label(const char* english) {
    return cyui::trLabel((std::string("doclab.app.") + english).c_str(), english);
}

void translations() {
    cydoclab::ui::register_translations();
    cyui::TranslationCatalog french;
    for (const auto& [key, value] : std::initializer_list<std::pair<const char*, const char*>>{
        {"Workspace", "Espace de travail"}, {"Options", "Options"}, {"Application log", "Journal de l’application"},
        {"Source document", "Document source"}, {"Choose file…", "Choisir un fichier…"},
        {"Drop a document here or choose a file.", "Déposez un document ici ou choisissez un fichier."},
        {"Analysis", "Analyse"}, {"Mode", "Mode"}, {"Page", "Page"}, {"PDF structure", "Structure PDF"},
        {"Office inspection", "Inspection Office"}, {"OCR comparison", "Comparaison OCR"},
        {"Scan inspection", "Inspection du scan"}, {"PDF signatures", "Signatures PDF"}, {"ASiC-E archive", "Archive ASiC-E"},
        {"Tesseract data folder", "Répertoire de données Tesseract"}, {"Choose folder…", "Choisir un dossier…"},
        {"OCR languages", "Langues OCR"}, {"PEM trust anchors", "Ancres de confiance PEM"},
        {"Choose PEM…", "Choisir un PEM…"}, {"Historical LOTL signer SHA-256", "SHA-256 du signataire LOTL historique"},
        {"Analyze document", "Analyser le document"}, {"Cancel analysis", "Annuler l’analyse"},
        {"Analyzing…", "Analyse en cours…"}, {"Cancellation requested…", "Annulation demandée…"},
        {"Results", "Résultats"}, {"No analysis yet", "Aucune analyse pour le moment"},
        {"Select a document and run an analysis.", "Sélectionnez un document puis lancez l’analyse."},
        {"Analysis cancelled", "Analyse annulée"}, {"Copy summary JSON", "Copier le résumé JSON"},
        {"Report saved to", "Rapport enregistré dans"}, {"Language", "Langue"}, {"Theme", "Thème"},
        {"Text size", "Taille du texte"}, {"Licenses", "Licences"}, {"Refresh", "Actualiser"},
        {"Copy log", "Copier le journal"}, {"No log available", "Aucun journal disponible"},
        {"Choose an analysis to inspect the document in read-only mode.", "Choisissez une analyse pour inspecter le document en lecture seule."},
    }) french.emplace(std::string("doclab.app.") + key, value);
    cyui::registerTranslations("fr", french);
}

void text(std::string_view value) {
    if (value.empty()) return;
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(value.data(), value.data() + value.size());
    ImGui::PopTextWrapPos();
}

template <std::size_t N>
void assign(std::array<char, N>& buffer, std::string_view value) {
    if (value.size() >= N) return;
    std::copy(value.begin(), value.end(), buffer.begin());
    buffer[value.size()] = '\0';
}

struct Preferences {
    std::string locale = "en";
    std::string theme = "mid-grey";
    float scale = 1.0f;

    void load(const std::filesystem::path& file) {
        std::ifstream input(file);
        std::string language, candidate;
        float size = 1;
        if (input >> language >> candidate >> size) {
            locale = language == "fr" ? "fr" : "en";
            for (const auto& item : cyui::builtInThemes()) if (candidate == item.key) theme = candidate;
            scale = std::clamp(size, .8f, 1.6f);
        }
    }

    void save(const std::filesystem::path& file) const {
        std::ofstream output(file, std::ios::trunc);
        if (!(output << locale << '\n' << theme << '\n' << scale << '\n')) {
            throw std::runtime_error("The interface preferences could not be saved.");
        }
    }
};

struct Platform {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    ImGuiContext* context = nullptr;
    std::u8string ini_path;
    bool platform_ready = false;
    bool renderer_ready = false;

    void start(bool capture) {
        SDL_SetMainReady();
        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
            (capture ? SDL_WINDOW_HIDDEN : SDL_WindowFlags{0});
        window = SDL_CreateWindow("CyDocLab", 1340, 860, flags);
        if (!window) throw std::runtime_error(SDL_GetError());
        SDL_SetWindowMinimumSize(window, 700, 520);
        renderer = SDL_CreateRenderer(window, capture ? "software" : nullptr);
        if (!renderer) throw std::runtime_error(SDL_GetError());
        if (!capture) SDL_SetRenderVSync(renderer, 1);
        context = ImGui::CreateContext();
        if (!ImGui_ImplSDL3_InitForSDLRenderer(window, renderer)) throw std::runtime_error("Unable to initialize ImGui for SDL.");
        platform_ready = true;
        if (!ImGui_ImplSDLRenderer3_Init(renderer)) throw std::runtime_error("Unable to initialize the ImGui renderer.");
        renderer_ready = true;
    }

    ~Platform() {
        if (renderer_ready) ImGui_ImplSDLRenderer3_Shutdown();
        if (platform_ready) ImGui_ImplSDL3_Shutdown();
        if (context) ImGui::DestroyContext(context);
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
    }
};

enum class Pick { document, data, certificate };
struct Dialog {
    std::mutex mutex;
    std::string result;
    Pick pick = Pick::document;
    bool active = false;
};

void SDLCALL selected_file(void* userdata, const char* const* files, int) {
    const std::unique_ptr<std::shared_ptr<Dialog>> retained(static_cast<std::shared_ptr<Dialog>*>(userdata));
    auto& dialog = **retained;
    const std::lock_guard lock(dialog.mutex);
    if (files && files[0]) dialog.result = files[0];
    dialog.active = false;
}

struct Workspace {
    Platform& platform;
    Submit submit;
    Poll poll;
    Cancel cancel;
    std::filesystem::path settings;
    Preferences preferences;

    std::array<char, 4097> source{};
    std::array<char, 4097> tessdata{};
    std::array<char, 129> languages{'e', 'n', 'g', '\0'};
    std::array<char, 4097> certificate{};
    std::array<char, 65> archive_pin{};
    int mode = pdf;
    int page = 1;
    bool running = false;
    bool cancelling = false;
    bool cancelled = false;
    float progress = 0;
    std::uint64_t next_poll = 0;
    std::string error;
    std::string output;
    std::string log;
    std::shared_ptr<Dialog> dialog = std::make_shared<Dialog>();

    std::unique_ptr<Report, decltype(&cdl_release)> report{nullptr, cdl_release};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};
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

    void start() {
        error.clear();
        cancelled = false;
        cancelling = false;
        const Request request{source.data(), "", tessdata.data(), languages.data(), certificate.data(),
            archive_pin.data(), mode, page};
        if (const auto* failure = submit(&request)) error = failure;
        else {
            running = true;
            progress = 0;
            next_poll = 0;
        }
    }

    void open(Pick target) {
        {
            const std::lock_guard lock(dialog->mutex);
            if (dialog->active) return;
            dialog->active = true;
            dialog->pick = target;
        }
        auto* retained = new std::shared_ptr<Dialog>(dialog);
        if (target == Pick::data) SDL_ShowOpenFolderDialog(selected_file, retained, platform.window, nullptr, false);
        else SDL_ShowOpenFileDialog(selected_file, retained, platform.window, nullptr, 0, nullptr, false);
    }

    void tick() {
        {
            const std::lock_guard lock(dialog->mutex);
            if (!running && !dialog->result.empty()) {
                if (dialog->pick == Pick::document) assign(source, dialog->result);
                else if (dialog->pick == Pick::data) assign(tessdata, dialog->result);
                else assign(certificate, dialog->result);
                dialog->result.clear();
            }
        }
        const auto now = SDL_GetTicks();
        if (!running || now < next_poll) return;
        next_poll = now + 100;
        JobUpdate update{};
        poll(&update);
        progress = update.progress;
        if (update.state == 0) return;
        running = false;
        cancelling = false;
        cancelled = update.state == 3;
        if (update.message) error = update.message;
        if (update.state != 1) return;

        report.reset(update.report);
        output = update.output ? update.output : "";
        structure = {};
        object.reset();
        object_details.reset();
#ifdef CYDOCLAB_UI_OFFICE
        office_state = {};
#endif
#ifdef CYDOCLAB_UI_OCR
        ocr_state = {};
#endif
#ifdef CYDOCLAB_UI_VISUAL
        visual_state = {};
#endif
        texture.reset();
#ifdef CYDOCLAB_APP_PDFIUM
        if (report && report->preview) {
            const auto& image = *report->preview;
            texture.reset(SDL_CreateTexture(platform.renderer, SDL_PIXELFORMAT_BGRA32, SDL_TEXTUREACCESS_STATIC,
                static_cast<int>(image.width), static_cast<int>(image.height)));
            if (texture && !SDL_UpdateTexture(texture.get(), nullptr, image.bgra.data(), static_cast<int>(image.stride))) texture.reset();
            if (texture) SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_NONE);
            report->preview.reset();
        }
#endif
    }

    void form() {
        cyui::heading(tr("Analysis").c_str(), 2);
        {
            cyui::ScopedDisabled busy(running);
            cyui::sectionTitle(tr("Source document").c_str());
            cyui::textField("##source", source.data(), source.size(), tr("Drop a document here or choose a file.").c_str(), -1);
            if (cyui::button(label("Choose file…").c_str())) open(Pick::document);
            cyui::space(10);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##mode", tr(mode_labels[static_cast<std::size_t>(mode)]).c_str())) {
                const auto features = cdl_features();
                for (int i = 0; i < mode_count; ++i) {
                    if ((features & (1 << i)) && ImGui::Selectable(label(mode_labels[static_cast<std::size_t>(i)]).c_str(), mode == i)) mode = i;
                }
                ImGui::EndCombo();
            }
            if (mode == visual || mode == ocr) {
                ImGui::SetNextItemWidth(cyui::dp(120));
                ImGui::InputInt(label("Page").c_str(), &page);
                page = std::clamp(page, 1, 1000000);
            }
            if (mode == ocr) {
                cyui::sectionTitle(tr("Tesseract data folder").c_str());
                cyui::textField("##data", tessdata.data(), tessdata.size(), nullptr, -1);
                if (cyui::button(label("Choose folder…").c_str())) open(Pick::data);
                ImGui::InputText(label("OCR languages").c_str(), languages.data(), languages.size());
            }
            if (mode == signatures || mode == archive) {
                cyui::sectionTitle(tr("PEM trust anchors").c_str());
                cyui::textField("##pem", certificate.data(), certificate.size(), nullptr, -1);
                if (cyui::button(label("Choose PEM…").c_str())) open(Pick::certificate);
            }
            if (mode == archive) {
                cyui::sectionTitle(tr("Historical LOTL signer SHA-256").c_str());
                cyui::textField("##pin", archive_pin.data(), archive_pin.size(), nullptr, -1);
            }
            cyui::space(12);
            const cyui::ScopedDisabled no_file(source[0] == '\0');
            if (cyui::primaryButton(label("Analyze document").c_str(), {-1, 0})) start();
        }
        if (running) {
            const auto status = tr(cancelling ? "Cancellation requested…" : "Analyzing…");
            cyui::progressBar(progress / 100, {-1, 0}, status.c_str());
            const cyui::ScopedDisabled pending(cancelling);
            if (cyui::button(label("Cancel analysis").c_str())) {
                cancel();
                cancelling = true;
            }
        } else if (cancelled) text(tr("Analysis cancelled"));
        if (!error.empty()) cyui::callout(cyui::Tone::error, error.c_str());
    }

    void results() {
        using namespace cydoclab;
        if (!report) {
            cyui::emptyState(tr("No analysis yet").c_str(), tr("Select a document and run an analysis.").c_str(),
                cyui::icon::document);
            return;
        }
        ui::draw_document("identity", report->document);
        if (cyui::button(label("Copy summary JSON").c_str())) ImGui::SetClipboardText(report->summary.c_str());
        if (!output.empty()) {
            cyui::textDim("%s", tr("Report saved to").c_str());
            text(output);
        }
        cyui::divider();
#if defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL)
        ui::ScanPreview picture{ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture.get())))};
        const auto* preview = texture ? &picture : nullptr;
#endif
        std::visit([&]<typename T>(const T& value) {
            if constexpr (std::is_same_v<T, PdfReport>) {
                if (const auto selected = ui::draw_pdf("structure", value, structure)) {
                    try {
                        object_details = read_pdf_object(report->document, selected->object, {}, selected->revision);
                        object = selected;
                    } catch (const std::exception& failure) {
                        object.reset();
                        error = failure.what();
                    }
                }
                if (object && object_details) ui::draw_pdf_object("object", *object, *object_details);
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
            else if constexpr (std::is_same_v<T, PdfSignatureReport>) ui::draw_signatures("signatures", value);
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
            else if constexpr (std::is_same_v<T, EidasArchiveReport>) ui::draw_archive("archive", value);
#endif
        }, report->payload);
    }

    void options() {
        bool changed = false;
        if (cyui::beginProperties("##preferences", 120)) {
            cyui::property(tr("Language").c_str());
            if (ImGui::BeginCombo("##language", preferences.locale == "fr" ? "Français" : "English")) {
                if (ImGui::Selectable("English", preferences.locale == "en")) { preferences.locale = "en"; changed = true; }
                if (ImGui::Selectable("Français", preferences.locale == "fr")) { preferences.locale = "fr"; changed = true; }
                ImGui::EndCombo();
            }
            cyui::property(tr("Theme").c_str());
            if (ImGui::BeginCombo("##theme", preferences.theme.c_str())) {
                for (const auto& item : cyui::builtInThemes()) {
                    if (ImGui::Selectable(item.name.c_str(), preferences.theme == item.key)) {
                        preferences.theme = item.key;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            cyui::property(tr("Text size").c_str());
            changed |= ImGui::SliderFloat("##text-size", &preferences.scale, .8f, 1.6f, "%.2f");
            cyui::endProperties();
        }
        if (changed) {
            cyui::setLocale(preferences.locale.c_str());
            cyui::setTheme(preferences.theme.c_str());
            ImGui::GetStyle().FontScaleMain = preferences.scale;
            try { preferences.save(settings / "ui-preferences.txt"); }
            catch (const std::exception& failure) { error = failure.what(); }
        }
        cyui::sectionTitle(tr("Licenses").c_str());
        text("CyDocLab · Apache-2.0");
        text("CyToolsCore · MIT");
        text("CyUI · MIT");
        text("Dear ImGui · MIT");
        text("SDL · zlib");
    }

    void logs() {
        if (cyui::button(label("Refresh").c_str()) || log.empty()) {
            std::ifstream input(settings.parent_path() / "logs" / "standalone.log", std::ios::binary | std::ios::ate);
            const auto length = input.tellg();
            const auto count = std::clamp<std::streamoff>(static_cast<std::streamoff>(length), 0, 1024 * 1024);
            log.resize(static_cast<std::size_t>(count));
            if (count > 0) {
                input.seekg(static_cast<std::streamoff>(length) - count);
                input.read(log.data(), count);
                log.resize(static_cast<std::size_t>(input.gcount()));
            }
        }
        if (log.empty()) {
            text(tr("No log available"));
        } else {
            if (cyui::button(label("Copy log").c_str())) ImGui::SetClipboardText(log.c_str());
            ImGui::InputTextMultiline("##log", log.data(), log.size() + 1, {-1, -1}, ImGuiInputTextFlags_ReadOnly);
        }
    }

    void draw() {
        const auto* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        if (ImGui::Begin("CyDocLab", nullptr, flags)) {
            cyui::heading("CyDocLab", 1);
            if (ImGui::BeginTabBar("##app")) {
                if (ImGui::BeginTabItem(label("Workspace").c_str())) {
                    const auto sidebar = std::min(cyui::dp(330), ImGui::GetContentRegionAvail().x * .44f);
                    if (ImGui::BeginChild("##analysis", {sidebar, 0}, ImGuiChildFlags_Borders)) form();
                    ImGui::EndChild();
                    ImGui::SameLine();
                    if (ImGui::BeginChild("##results", {0, 0}, ImGuiChildFlags_Borders)) results();
                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem(label("Options").c_str())) {
                    options();
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem(label("Application log").c_str())) {
                    logs();
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::End();
    }
};

int render(const char* settings, const char* initial, const char* capture, Submit submit, Poll poll, Cancel cancel) {
    const bool smoke = capture && *capture;
    Platform platform;
    platform.start(smoke);
    Workspace workspace{platform, submit, poll, cancel, path(settings)};
    translations();
    const auto ini = workspace.settings / "imgui.ini";
    platform.ini_path = ini.u8string();
    ImGui::GetIO().IniFilename = reinterpret_cast<const char*>(platform.ini_path.c_str());
    workspace.preferences.load(workspace.settings / "ui-preferences.txt");
    cyui::Config config;
    config.themeKey = workspace.preferences.theme.c_str();
    config.dpiScale = SDL_GetWindowDisplayScale(platform.window);
    if (config.dpiScale <= 0) config.dpiScale = 1;
    cyui::apply(config);
    cyui::loadFonts();
    cyui::setLocale(workspace.preferences.locale.c_str());
    ImGui::GetStyle().FontScaleMain = workspace.preferences.scale;
    if (initial && *initial) assign(workspace.source, initial);
    if (smoke && workspace.source[0]) workspace.start();

    const auto deadline = SDL_GetTicks() + 20000;
    int frames = 0;
    while (true) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return 0;
            if (event.type == SDL_EVENT_DROP_FILE && !workspace.running && event.drop.data) assign(workspace.source, event.drop.data);
            if (event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
                const auto scale = SDL_GetWindowDisplayScale(platform.window);
                if (scale > 0) cyui::applyDpi(scale);
                ImGui::GetStyle().FontScaleMain = workspace.preferences.scale;
            }
        }
        workspace.tick();
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        workspace.draw();
        cyui::renderNotifications();
        ImGui::Render();
        const auto color = cyui::vec(cyui::palette().bg0);
        SDL_SetRenderDrawColorFloat(platform.renderer, color.x, color.y, color.z, color.w);
        SDL_RenderClear(platform.renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), platform.renderer);
        if (smoke && ++frames > 5 && !workspace.running) {
            if (workspace.source[0] && !workspace.report) throw std::runtime_error(workspace.error);
            const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
                SDL_RenderReadPixels(platform.renderer, nullptr), SDL_DestroySurface);
            if (!image || !SDL_SaveBMP(image.get(), capture)) throw std::runtime_error(SDL_GetError());
            return 0;
        }
        if (smoke && SDL_GetTicks() > deadline) throw std::runtime_error("The analysis did not finish during the desktop check.");
        SDL_RenderPresent(platform.renderer);
        SDL_Delay(smoke ? 10u : 1u);
    }
}

} // namespace
} // namespace app

int cdl_desktop(const char* settings, const char* initial_path, const char* capture,
    app::Submit submit, app::Poll poll, app::Cancel cancel) {
    try {
        return app::render(settings, initial_path, capture, submit, poll, cancel);
    } catch (const std::exception& error) {
        app::set_error(error.what());
        return 1;
    }
}

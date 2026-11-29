#include "workspace.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>
#include <utility>

namespace app {
namespace {

template <std::size_t N>
void assign(std::array<char, N>& buffer, std::string_view value) {
    const auto size = std::min(value.size(), N - 1);
    std::copy_n(value.begin(), size, buffer.begin());
    buffer[size] = '\0';
}

bool asic_container(std::span<const std::uint8_t> bytes) {
    // ASiC-E stores an uncompressed "mimetype" entry first (ETSI EN 319 162-1).
    if (bytes.size() < 38 || bytes[0] != 'P' || bytes[1] != 'K' || bytes[2] != 3 || bytes[3] != 4) return false;
    const std::size_t name_length = bytes[26] | (bytes[27] << 8);
    const std::size_t extra_length = bytes[28] | (bytes[29] << 8);
    if (name_length != 8 || std::memcmp(bytes.data() + 30, "mimetype", 8) != 0) return false;
    const auto start = 30 + name_length + extra_length;
    if (start >= bytes.size()) return false;
    const std::string_view content(reinterpret_cast<const char*>(bytes.data() + start), std::min<std::size_t>(64, bytes.size() - start));
    return content.starts_with("application/vnd.etsi.asic-e+zip");
}

Identity identify(std::string file) {
    Identity result;
    result.path = file;
    try {
        const auto document = cydoclab::Document::open(path(file.c_str()));
        result.name = document.name().empty() ? utf8(path(file.c_str()).filename()) : document.name();
        result.format = document.format();
        result.bytes = document.bytes().size();
        result.sha256 = document.digest();
        result.asic = result.format == cydoclab::DocumentFormat::zip && asic_container(document.bytes());
    } catch (const std::exception& failure) {
        result.name = utf8(path(file.c_str()).filename());
        result.error = failure.what();
    }
    return result;
}

bool hex_digest(std::string_view value) {
    return value.size() == 64 && std::ranges::all_of(value, [](unsigned char c) { return std::isxdigit(c) != 0; });
}

#ifdef CYDOCLAB_APP_PDFIUM
// A downscaled RGBA copy of a page raster for the exported report.
Thumbnail thumbnail(const cydoclab::PdfBitmap& image) {
    Thumbnail result;
    if (image.width == 0 || image.height == 0) return result;
    const auto step = std::max<std::size_t>(1, (image.width + 899) / 900);
    result.width = static_cast<int>(image.width / step);
    result.height = static_cast<int>(image.height / step);
    if (result.width == 0 || result.height == 0) return {};
    result.scale = 1.0 / static_cast<double>(step);
    result.rgba.resize(static_cast<std::size_t>(result.width) * result.height * 4);
    for (int y = 0; y < result.height; ++y) {
        for (int x = 0; x < result.width; ++x) {
            unsigned sum[3]{};
            for (std::size_t dy = 0; dy < step; ++dy) {
                const auto* row = image.bgra.data() + (y * step + dy) * image.stride + x * step * 4;
                for (std::size_t dx = 0; dx < step; ++dx) {
                    sum[0] += row[dx * 4 + 2];
                    sum[1] += row[dx * 4 + 1];
                    sum[2] += row[dx * 4];
                }
            }
            auto* out = result.rgba.data() + (static_cast<std::size_t>(y) * result.width + x) * 4;
            const auto count = static_cast<unsigned>(step * step);
            out[0] = static_cast<std::uint8_t>(sum[0] / count);
            out[1] = static_cast<std::uint8_t>(sum[1] / count);
            out[2] = static_cast<std::uint8_t>(sum[2] / count);
            out[3] = 255;
        }
    }
    return result;
}
#endif

} // namespace

std::string utf8(const std::filesystem::path& value) {
    const auto text = value.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

void Preferences::load(const std::filesystem::path& file) {
    std::ifstream input(file);
    std::string line;
    bool legacy_checked = false;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto equals = line.find('=');
        if (!legacy_checked) {
            legacy_checked = true;
            if (equals == std::string::npos && !line.empty()) {
                // Version 1 stored "locale theme scale" on three lines.
                std::string theme_line, scale_line;
                std::getline(input, theme_line);
                std::getline(input, scale_line);
                locale = line.starts_with("fr") ? "fr" : "en";
                if (!theme_line.empty() && theme_line.back() == '\r') theme_line.pop_back();
                for (const auto& item : cyui::builtInThemes()) if (theme_line == item.key) theme = theme_line;
                try { scale = std::clamp(std::stof(scale_line), .8f, 1.6f); } catch (...) {}
                return;
            }
        }
        if (equals == std::string::npos) continue;
        const auto key = line.substr(0, equals);
        const auto value = line.substr(equals + 1);
        if (key == "locale") locale = value == "fr" ? "fr" : "en";
        else if (key == "theme") {
            for (const auto& item : cyui::builtInThemes()) if (value == item.key) theme = value;
        } else if (key == "scale") {
            try { scale = std::clamp(std::stof(value), .8f, 1.6f); } catch (...) {}
        } else if (key == "tessdata") tessdata = value;
        else if (key == "languages" && !value.empty()) languages = value;
        else if (key == "use_model_hub") use_model_hub = value == "1";
        else if (key == "model_hub_id") model_hub_id = value;
        else if (key == "certificate") certificate = value;
        else if (key == "archive_pin" && (value.empty() || hex_digest(value))) archive_pin = value;
        else if (key == "analyst") analyst = value;
        else if (key == "auto_run") auto_run = value != "0";
        else if (key == "recent" && !value.empty() && recent.size() < 8) recent.push_back(value);
    }
}

void Preferences::save(const std::filesystem::path& file) const {
    std::ofstream output(file, std::ios::trunc | std::ios::binary);
    output << "locale=" << locale << "\ntheme=" << theme << "\nscale=" << scale << "\ntessdata=" << tessdata
           << "\nlanguages=" << languages << "\nuse_model_hub=" << use_model_hub << "\nmodel_hub_id=" << model_hub_id
           << "\ncertificate=" << certificate << "\narchive_pin=" << archive_pin
           << "\nanalyst=" << analyst << "\nauto_run=" << (auto_run ? 1 : 0) << '\n';
    for (const auto& item : recent) output << "recent=" << item << '\n';
    if (!output) throw std::runtime_error("The interface preferences could not be saved.");
}

void Preferences::remember(const std::string& document) {
    std::erase(recent, document);
    recent.insert(recent.begin(), document);
    if (recent.size() > 8) recent.resize(8);
}

void Workspace::load_preferences() {
    preferences.load(settings / "ui-preferences.txt");
    assign(tessdata, preferences.tessdata);
    assign(languages, preferences.languages);
    assign(certificate, preferences.certificate);
    assign(archive_pin, preferences.archive_pin);
    assign(analyst, preferences.analyst);
}

void Workspace::save_preferences() {
    preferences.tessdata = tessdata.data();
    preferences.languages = languages[0] ? languages.data() : "eng";
    preferences.certificate = certificate.data();
    preferences.archive_pin = hex_digest(archive_pin.data()) ? archive_pin.data() : "";
    preferences.analyst = analyst.data();
    std::ranges::replace(preferences.analyst, '\n', ' ');
    try { preferences.save(settings / "ui-preferences.txt"); }
    catch (const std::exception& failure) { error = failure.what(); }
}

// Case notes are kept per document digest under data/cases.
void Workspace::load_case() {
    case_reference.fill('\0');
    notes.fill('\0');
    if (!identity || identity->sha256.empty()) return;
    std::ifstream input(settings.parent_path() / "cases" / (identity->sha256 + ".txt"), std::ios::binary);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.starts_with("reference=")) assign(case_reference, std::string_view(line).substr(10));
        else if (line == "notes:") {
            const std::string rest((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
            assign(notes, rest);
            break;
        }
    }
}

bool Workspace::save_case() {
    if (!identity || identity->sha256.empty()) {
        notes_dirty = false;
        return true;
    }
    const auto folder = settings.parent_path() / "cases";
    std::error_code failure;
    std::filesystem::create_directories(folder, failure);
    const auto file = folder / (identity->sha256 + ".txt");
    if (!case_reference[0] && !notes[0]) {
        std::filesystem::remove(file, failure);
    } else if (!failure) {
        std::string reference = case_reference.data();
        std::ranges::replace(reference, '\n', ' ');
        std::ofstream output(file, std::ios::trunc | std::ios::binary);
        output << "document=" << identity->name << "\nreference=" << reference << "\nnotes:\n" << notes.data();
        output.close();
        if (!output) failure = std::make_error_code(std::errc::io_error);
    }
    notes_dirty = static_cast<bool>(failure);
    if (notes_dirty) error = tr("The case notes could not be saved.");
    return !notes_dirty;
}

void Workspace::reset_panel(int analysis) {
    displayed[static_cast<std::size_t>(analysis)] = nullptr;
    switch (analysis) {
    case pdf:
        structure = {};
        object.reset();
        object_details.reset();
        break;
    case metadata: metadata_state = {}; break;
#ifdef CYDOCLAB_UI_OFFICE
    case office: office_state = {}; break;
#endif
#ifdef CYDOCLAB_UI_OCR
    case ocr: ocr_state = {}; break;
#endif
#ifdef CYDOCLAB_UI_VISUAL
    case visual: visual_state = {}; break;
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
    case signatures: signature_state = {}; break;
#endif
    default: break;
    }
}

void Workspace::open_document(const std::string& requested) {
    if (requested.empty()) return;
    std::error_code ignored;
    const auto absolute = std::filesystem::absolute(path(requested.c_str()), ignored);
    const auto file = absolute.empty() ? requested : utf8(absolute.lexically_normal());
    close_document();
    document = file;
    identifying = std::async(std::launch::async, identify, file);
    pending_auto_run = true;
    preferences.remember(file);
    save_preferences();
}

void Workspace::close_document() {
    if (notes_dirty) save_case();
    cancel_all();
    ++generation;
    for (int i = 0; i < mode_count; ++i) {
        auto& slot = slots[static_cast<std::size_t>(i)];
        slot.results.clear();
        slot.page = 1;
        slot.planned = false;
        slot.all_pages = false;
        slot.expand_pages = false;
        reset_panel(i);
    }
    comparison.pending = {};
    comparison.output.reset();
    comparison.before.reset();
    comparison.after.reset();
    comparison.difference.reset();
    comparison.active = false;
    comparison.wanted = comparison.computed = {};
    comparison.selected.reset();
    document.clear();
    identifying = {}; // Waits for a pending identification of the closed document.
    identity.reset();
    case_reference.fill('\0');
    notes.fill('\0');
    pending_auto_run = false;
    findings_dirty = true;
    error.clear();
    page = Page::overview;
}

void Workspace::browse(Pick target) {
    {
        const std::lock_guard lock(dialog->mutex);
        if (dialog->active) return;
        dialog->active = true;
        dialog->pick = target;
    }
    auto* retained = new std::shared_ptr<Dialog>(dialog);
    const auto callback = [](void* userdata, const char* const* files, int) {
        const std::unique_ptr<std::shared_ptr<Dialog>> owner(static_cast<std::shared_ptr<Dialog>*>(userdata));
        auto& state = **owner;
        const std::lock_guard lock(state.mutex);
        if (files && files[0]) state.result = files[0];
        state.active = false;
    };
    if (target == Pick::data) {
        SDL_ShowOpenFolderDialog(callback, retained, platform.window, tessdata[0] ? tessdata.data() : nullptr, false);
    } else if (target == Pick::certificate) {
        static const SDL_DialogFileFilter filters[]{{"PEM", "pem;crt;cer"}, {"*", "*"}};
        SDL_ShowOpenFileDialog(callback, retained, platform.window, filters, 2, nullptr, false);
    } else if (target == Pick::report) {
        static const SDL_DialogFileFilter filters[]{{"HTML", "html;htm"}};
        const auto stem = identity ? utf8(path(identity->name.c_str()).stem()) : std::string("document");
        const auto suggested = utf8(path(document.c_str()).parent_path() / path((stem + " - CyDocLab.html").c_str()));
        SDL_ShowSaveFileDialog(callback, retained, platform.window, filters, 1, suggested.c_str());
    } else {
        static const SDL_DialogFileFilter filters[]{{"Documents", "pdf;docx;docm;dotx;dotm;xlsx;xlsm;xltx;xltm;pptx;pptm;potx;potm;"
            "doc;dot;xls;xlt;ppt;pot;asice;sce;zip;png;jpg;jpeg;tif;tiff"}, {"*", "*"}};
        SDL_ShowOpenFileDialog(callback, retained, platform.window, filters, 2, nullptr, false);
    }
}

bool Workspace::available(int analysis) const {
    return analysis >= 0 && analysis < mode_count && (cdl_features() & (1 << analysis));
}

bool Workspace::applicable(int analysis) const {
    if (!identity || !identity->error.empty()) return identity == std::nullopt;
    using cydoclab::DocumentFormat;
    switch (identity->format) {
    case DocumentFormat::pdf:
        return analysis == pdf || analysis == ocr || analysis == visual || analysis == signatures || analysis == metadata;
    case DocumentFormat::zip: return identity->asic ? analysis == archive : analysis == office || analysis == metadata;
    case DocumentFormat::ole_compound: return analysis == office || analysis == metadata;
    case DocumentFormat::png:
    case DocumentFormat::jpeg:
    case DocumentFormat::tiff: return analysis == visual || analysis == metadata;
    default: return false;
    }
}

bool Workspace::paged(int analysis) const {
    return (analysis == ocr || analysis == visual) && identity && identity->format == cydoclab::DocumentFormat::pdf;
}

int Workspace::key(int analysis) const {
    return paged(analysis) ? slots[static_cast<std::size_t>(analysis)].page : 0;
}

std::string Workspace::missing_requirement(int analysis) const {
    if (document.empty()) return tr("Open a document first.");
    if (analysis == ocr) {
        if (!languages[0]) return tr("Enter at least one OCR language.");
        if (preferences.use_model_hub) return {};
        if (!tessdata[0]) return tr("Choose the Tesseract data folder.");
        const auto directory = path(tessdata.data());
        if (!directory.is_absolute()) return tr("The Tesseract data folder must be an absolute path.");
        std::string_view list(languages.data());
        while (!list.empty()) {
            const auto plus = list.find('+');
            const auto language = std::string(list.substr(0, plus));
            std::error_code ignored;
            if (language.empty() || !std::filesystem::is_regular_file(directory / path((language + ".traineddata").c_str()), ignored)) {
                return format(tr("The language data \"{}\" is missing from the Tesseract folder."), {language});
            }
            list = plus == std::string_view::npos ? std::string_view{} : list.substr(plus + 1);
        }
    }
    if (analysis == archive && !hex_digest(archive_pin.data())) {
        return tr("Enter the SHA-256 of the historical LOTL signer certificate (64 hexadecimal characters).");
    }
    return {};
}

void Workspace::plan_recommended() {
    for (int i = 0; i < mode_count; ++i) {
        slots[static_cast<std::size_t>(i)].planned = available(i) && applicable(i) && missing_requirement(i).empty();
    }
}

void Workspace::run_page(int analysis, int page_key) {
    if (!available(analysis) || document.empty()) return;
    auto& result = slots[static_cast<std::size_t>(analysis)].results[page_key];
    if (result.state == SlotState::queued || result.state == SlotState::running) return;
    result.state = SlotState::queued;
    result.error.clear();
    queue.push_back({analysis, page_key});
    error.clear();
}

void Workspace::run(int analysis) { run_page(analysis, key(analysis)); }

void Workspace::run_all_pages(int analysis) {
    if (!paged(analysis)) {
        run(analysis);
        return;
    }
    auto& slot = slots[static_cast<std::size_t>(analysis)];
    const auto pages = page_count();
    if (pages == 0) {
        // The page count comes from the structure analysis.
        slot.expand_pages = true;
        if (!slots[pdf].results.contains(0)) run(pdf);
        run(analysis);
        return;
    }
    slot.expand_pages = false;
    for (int number = 1; number <= pages; ++number) {
        const auto found = slot.results.find(number);
        if (found == slot.results.end() || found->second.state == SlotState::idle || found->second.state == SlotState::failed ||
            found->second.state == SlotState::cancelled) {
            run_page(analysis, number);
        }
    }
}

void Workspace::run_planned() {
    for (int i = 0; i < mode_count; ++i) {
        const auto& slot = slots[static_cast<std::size_t>(i)];
        if (!slot.planned || !available(i) || !applicable(i) || !missing_requirement(i).empty()) continue;
        if (slot.all_pages && paged(i)) run_all_pages(i);
        else run(i);
    }
}

void Workspace::cancel_all() {
    for (const auto& job : queue) {
        auto& result = slots[static_cast<std::size_t>(job.mode)].results[job.key];
        result.state = result.report ? SlotState::done : SlotState::idle;
    }
    queue.clear();
    for (auto& slot : slots) slot.expand_pages = false;
    if (active && !cancelling) {
        cancel();
        cancelling = true;
    }
}

int Workspace::page_count() const {
    if (const auto* found = report(pdf)) {
        if (const auto* structure_report = std::get_if<cydoclab::PdfReport>(&found->payload)) {
            return static_cast<int>(structure_report->pages.size());
        }
    }
    return 0;
}

Result* Workspace::shown(int analysis) {
    auto& results = slots[static_cast<std::size_t>(analysis)].results;
    const auto found = results.find(key(analysis));
    return found == results.end() ? nullptr : &found->second;
}

const Result* Workspace::shown(int analysis) const {
    const auto& results = slots[static_cast<std::size_t>(analysis)].results;
    const auto found = results.find(key(analysis));
    return found == results.end() ? nullptr : &found->second;
}

const Report* Workspace::report(int analysis) const {
    const auto* result = shown(analysis);
    return result ? result->report.get() : nullptr;
}

SlotState Workspace::state(int analysis) const {
    const auto& results = slots[static_cast<std::size_t>(analysis)].results;
    bool queued = false, failed = false, done = false;
    for (const auto& [page_key, result] : results) {
        if (result.state == SlotState::running) return SlotState::running;
        queued |= result.state == SlotState::queued;
        failed |= result.state == SlotState::failed;
        done |= result.report != nullptr;
    }
    if (queued) return SlotState::queued;
    if (const auto* current = shown(analysis); current && current->state != SlotState::idle) return current->state;
    if (done) return SlotState::done;
    if (failed) return SlotState::failed;
    return SlotState::idle;
}

std::size_t Workspace::completed_pages(int analysis) const {
    return static_cast<std::size_t>(std::ranges::count_if(slots[static_cast<std::size_t>(analysis)].results,
        [](const auto& entry) { return entry.second.report != nullptr; }));
}

void Workspace::load_object(const cydoclab::ui::PdfObjectRequest& request) {
    const auto* found = report(pdf);
    if (!found) return;
    try {
        object_details = cydoclab::read_pdf_object(found->document, request.object, {}, request.revision);
        object = request;
    } catch (const std::exception& failure) {
        object.reset();
        object_details.reset();
        cyui::notify(failure.what(), cyui::Tone::error, 6.0f);
    }
}

void Workspace::reveal(const Target& target) {
    page = Page::analysis;
    mode = target.mode;
    if (paged(target.mode) && target.key > 0) slots[static_cast<std::size_t>(target.mode)].page = target.key;
    const auto* found = report(target.mode);
    if (!found) return;
    reset_panel(target.mode);
    displayed[static_cast<std::size_t>(target.mode)] = found;
    if (target.mode == pdf) comparison.active = false;
    using namespace cydoclab;
    std::visit([&]<typename T>(const T& value) {
        if constexpr (std::is_same_v<T, PdfReport>) {
            using View = ui::PdfPanelState::View;
            if (target.view == 0 && target.index < value.indicators.size()) {
                structure.view = View::indicators;
                structure.selected_indicator = target.index;
                if (const auto& ref = value.indicators[target.index].object) {
                    structure.selected_object = ui::PdfObjectRequest{*ref, {}};
                    load_object(*structure.selected_object);
                }
            } else if (target.view == 1) {
                structure.view = View::revisions;
                if (target.index < value.revisions.size()) structure.selected_revision = target.index;
            } else if (target.view == 2) {
                structure.view = View::diagnostics;
            }
        } else if constexpr (std::is_same_v<T, MetadataReport>) {
            using View = ui::MetadataPanelState::View;
            metadata_state.view = target.view == 0 ? View::signals : target.view == 2 ? View::history : View::properties;
            if (target.view == 0 && target.index < value.signals.size()) metadata_state.selected_signal = target.index;
        }
#ifdef CYDOCLAB_UI_OFFICE
        else if constexpr (std::is_same_v<T, OfficeReport>) {
            office_state.view = static_cast<ui::OfficePanelState::View>(std::clamp(target.view, 0, 3));
            office_state.selected = target.index;
            office_state.signals_only = target.view == 2 && target.index < value.external_references.size() &&
                !value.external_references[target.index].signals.empty();
        }
#endif
#ifdef CYDOCLAB_UI_OCR
        else if constexpr (std::is_same_v<T, PdfScanComparison>) {
            if (target.index < value.blocks.size()) {
                ocr_state.selected_block = target.index;
                ocr_state.view.focus = value.blocks[target.index].bounds;
                ocr_state.findings_only = value.blocks[target.index].finding != PdfScanFinding::matches_scan;
            }
        }
#endif
#ifdef CYDOCLAB_UI_VISUAL
        else if constexpr (std::is_same_v<T, VisualScanReport>) {
            using Kind = ui::VisualPanelState::Finding;
            visual_state.selection_kind = target.view == 1 ? Kind::pixel : Kind::duplicate;
            if (target.view == 0 && target.index < value.duplicates.regions.size()) {
                visual_state.selected_finding = target.index;
                visual_state.view.focus = value.duplicates.regions[target.index].first;
            } else if (target.view == 1 && target.index < value.pixel_findings.size()) {
                visual_state.selected_finding = target.index;
                visual_state.view.focus = value.pixel_findings[target.index].bounds;
            }
        }
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
        else if constexpr (std::is_same_v<T, PdfSignatureReport>) {
            signature_state.view = target.view == 1 ? ui::SignaturePanelState::View::dss :
                target.view == 2 ? ui::SignaturePanelState::View::diagnostics : ui::SignaturePanelState::View::signatures;
            if (target.index < value.signatures.size()) signature_state.selected_signature = target.index;
        }
#endif
    }, found->payload);
}

const std::vector<Finding>& Workspace::current_findings() {
    if (findings_dirty || findings_locale != cyui::locale()) {
        findings = collect_findings(*this);
        findings_locale = cyui::locale();
        findings_dirty = false;
    }
    return findings;
}

void Workspace::tick() {
    std::string chosen;
    Pick picked = Pick::document;
    {
        const std::lock_guard lock(dialog->mutex);
        chosen = std::exchange(dialog->result, {});
        picked = dialog->pick;
    }
    if (!chosen.empty()) {
        if (picked == Pick::document) open_document(chosen);
        else if (picked == Pick::report) export_report(chosen);
        else {
            if (picked == Pick::data) assign(tessdata, chosen);
            else assign(certificate, chosen);
            save_preferences();
        }
    }
    if (identifying.valid() && identifying.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        identity = identifying.get();
        load_case();
        if (pending_auto_run) {
            plan_recommended();
            if (preferences.auto_run && identity->error.empty()) run_planned();
            pending_auto_run = false;
        }
    }

    const auto now = SDL_GetTicks();
    if (active && now >= next_poll) {
        next_poll = now + 100;
        JobUpdate update{};
        poll(&update);
        progress = update.progress;
        if (update.state != 0) {
            const auto job = *active;
            active.reset();
            cancelling = false;
            ReportPtr finished(update.state == 1 ? update.report : nullptr, cdl_release);
            if (active_generation == generation) {
                auto& result = slots[static_cast<std::size_t>(job.mode)].results[job.key];
                if (update.state == 1 && finished) {
                    result.report = std::move(finished);
                    result.output = update.output ? update.output : "";
                    result.error.clear();
                    result.state = SlotState::done;
                    result.texture.reset();
                    if (displayed[static_cast<std::size_t>(job.mode)] && key(job.mode) == job.key) reset_panel(job.mode);
#ifdef CYDOCLAB_APP_PDFIUM
                    if (result.report->preview) {
                        const auto& image = *result.report->preview;
                        result.texture.reset(SDL_CreateTexture(platform.renderer, SDL_PIXELFORMAT_BGRA32, SDL_TEXTUREACCESS_STATIC,
                            static_cast<int>(image.width), static_cast<int>(image.height)));
                        if (result.texture && !SDL_UpdateTexture(result.texture.get(), nullptr, image.bgra.data(),
                                                                 static_cast<int>(image.stride))) result.texture.reset();
                        if (result.texture) SDL_SetTextureBlendMode(result.texture.get(), SDL_BLENDMODE_NONE);
                        result.thumbnail = thumbnail(image);
                        result.report->preview.reset();
                    }
#endif
                    if (job.mode == pdf) {
                        for (int analysis = 0; analysis < mode_count; ++analysis) {
                            if (slots[static_cast<std::size_t>(analysis)].expand_pages && page_count() > 0) run_all_pages(analysis);
                        }
                    }
                } else if (update.state == 3) {
                    result.state = result.report ? SlotState::done : SlotState::cancelled;
                } else {
                    result.state = SlotState::failed;
                    result.error = update.message && *update.message ? update.message : tr("The analysis failed without a message.");
                }
                findings_dirty = true;
            }
        }
    }
    if (!active && !queue.empty()) {
        const auto job = queue.front();
        queue.pop_front();
        auto& result = slots[static_cast<std::size_t>(job.mode)].results[job.key];
        const Request request{document.c_str(), "", tessdata.data(), languages[0] ? languages.data() : "eng", certificate.data(),
            archive_pin.data(), preferences.model_hub_id.c_str(), job.mode, std::max(1, job.key), preferences.use_model_hub};
        if (const auto* failure = submit(&request)) {
            result.state = SlotState::failed;
            result.error = failure;
        } else {
            active = job;
            active_generation = generation;
            result.state = SlotState::running;
            progress = 0;
            next_poll = 0;
        }
    }
    compare_tick();
}

} // namespace app

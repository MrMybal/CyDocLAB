#include "workspace.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <utility>

namespace app {
namespace {

template <std::size_t N>
void assign(std::array<char, N>& buffer, std::string_view value) {
    const auto size = std::min(value.size(), N - 1);
    std::copy_n(value.begin(), size, buffer.begin());
    buffer[size] = '\0';
}

std::string utf8(const std::filesystem::path& value) {
    const auto text = value.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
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

} // namespace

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
                // Version 1 stored "locale theme scale" separated by white space.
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
        else if (key == "certificate") certificate = value;
        else if (key == "archive_pin" && (value.empty() || hex_digest(value))) archive_pin = value;
        else if (key == "auto_run") auto_run = value != "0";
        else if (key == "recent" && !value.empty() && recent.size() < 8) recent.push_back(value);
    }
}

void Preferences::save(const std::filesystem::path& file) const {
    std::ofstream output(file, std::ios::trunc | std::ios::binary);
    output << "locale=" << locale << "\ntheme=" << theme << "\nscale=" << scale << "\ntessdata=" << tessdata
           << "\nlanguages=" << languages << "\ncertificate=" << certificate << "\narchive_pin=" << archive_pin
           << "\nauto_run=" << (auto_run ? 1 : 0) << '\n';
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
}

void Workspace::save_preferences() {
    preferences.tessdata = tessdata.data();
    preferences.languages = languages[0] ? languages.data() : "eng";
    preferences.certificate = certificate.data();
    preferences.archive_pin = hex_digest(archive_pin.data()) ? archive_pin.data() : "";
    try { preferences.save(settings / "ui-preferences.txt"); }
    catch (const std::exception& failure) { error = failure.what(); }
}

void Workspace::reset_panel(int analysis) {
    switch (analysis) {
    case pdf:
        structure = {};
        object.reset();
        object_details.reset();
        break;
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
    cancel_all();
    ++generation;
    for (int i = 0; i < mode_count; ++i) {
        auto& slot = slots[static_cast<std::size_t>(i)];
        slot.report.reset();
        slot.texture.reset();
        slot.output.clear();
        slot.error.clear();
        slot.state = SlotState::idle;
        slot.page = 1;
        slot.report_page = 0;
        slot.planned = false;
        reset_panel(i);
    }
    document.clear();
    identifying = {}; // Waits for a pending identification of the closed document.
    identity.reset();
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
    case DocumentFormat::pdf: return analysis == pdf || analysis == ocr || analysis == visual || analysis == signatures;
    case DocumentFormat::zip: return identity->asic ? analysis == archive : analysis == office;
    case DocumentFormat::ole_compound: return analysis == office;
    case DocumentFormat::png:
    case DocumentFormat::jpeg:
    case DocumentFormat::tiff: return analysis == visual;
    default: return false;
    }
}

std::string Workspace::missing_requirement(int analysis) const {
    if (document.empty()) return tr("Open a document first.");
    if (analysis == ocr) {
        if (!tessdata[0]) return tr("Choose the Tesseract data folder.");
        const auto directory = path(tessdata.data());
        if (!directory.is_absolute()) return tr("The Tesseract data folder must be an absolute path.");
        std::string_view list(languages.data());
        if (list.empty()) return tr("Enter at least one OCR language.");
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

void Workspace::run(int analysis) {
    if (!available(analysis) || document.empty()) return;
    auto& slot = slots[static_cast<std::size_t>(analysis)];
    if (slot.state == SlotState::queued || slot.state == SlotState::running) return;
    slot.state = SlotState::queued;
    slot.error.clear();
    queue.push_back(analysis);
    error.clear();
}

void Workspace::run_planned() {
    for (int i = 0; i < mode_count; ++i) {
        if (slots[static_cast<std::size_t>(i)].planned && available(i) && applicable(i) && missing_requirement(i).empty()) run(i);
    }
}

void Workspace::cancel_all() {
    for (const auto analysis : queue) {
        auto& slot = slots[static_cast<std::size_t>(analysis)];
        slot.state = slot.report ? SlotState::done : SlotState::idle;
    }
    queue.clear();
    if (active && !cancelling) {
        cancel();
        cancelling = true;
    }
}

int Workspace::page_count() const {
    const auto& slot = slots[pdf];
    if (!slot.report) return 0;
    if (const auto* report = std::get_if<cydoclab::PdfReport>(&slot.report->payload)) return static_cast<int>(report->pages.size());
    return 0;
}

void Workspace::load_object(const cydoclab::ui::PdfObjectRequest& request) {
    const auto& slot = slots[pdf];
    if (!slot.report) return;
    try {
        object_details = cydoclab::read_pdf_object(slot.report->document, request.object, {}, request.revision);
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
    const auto& slot = slots[static_cast<std::size_t>(target.mode)];
    if (!slot.report) return;
    using namespace cydoclab;
    std::visit([&]<typename T>(const T& value) {
        if constexpr (std::is_same_v<T, PdfReport>) {
            using View = ui::PdfPanelState::View;
            if (target.kind == 0 && target.index < value.indicators.size()) {
                structure.view = View::indicators;
                structure.selected_indicator = target.index;
                if (const auto& ref = value.indicators[target.index].object) {
                    structure.selected_object = ui::PdfObjectRequest{*ref, {}};
                    load_object(*structure.selected_object);
                }
            } else if (target.kind == 1) {
                structure.view = View::revisions;
                if (target.index < value.revisions.size()) structure.selected_revision = target.index;
            } else if (target.kind == 2) {
                structure.view = View::diagnostics;
            }
        }
#ifdef CYDOCLAB_UI_OFFICE
        else if constexpr (std::is_same_v<T, OfficeReport>) {
            office_state.view = static_cast<ui::OfficePanelState::View>(std::clamp(target.kind, 0, 3));
            office_state.selected = target.index;
            office_state.signals_only = target.kind == 2 && !value.external_references.empty() &&
                target.index < value.external_references.size() && !value.external_references[target.index].signals.empty();
        }
#endif
#ifdef CYDOCLAB_UI_OCR
        else if constexpr (std::is_same_v<T, PdfScanComparison>) {
            if (target.index < value.blocks.size()) {
                ocr_state.selected_block = target.index;
                ocr_state.view.focus = value.blocks[target.index].bounds;
                ocr_state.findings_only = value.blocks[target.index].finding != PdfScanFinding::matches_scan;
                ocr_state.blocks.clear();
            }
        }
#endif
#ifdef CYDOCLAB_UI_VISUAL
        else if constexpr (std::is_same_v<T, VisualScanReport>) {
            using Kind = ui::VisualPanelState::Finding;
            visual_state.selection_kind = target.kind == 1 ? Kind::pixel : Kind::duplicate;
            if (target.kind == 0 && target.index < value.duplicates.regions.size()) {
                visual_state.selected_finding = target.index;
                visual_state.view.focus = value.duplicates.regions[target.index].first;
            } else if (target.kind == 1 && target.index < value.pixel_findings.size()) {
                visual_state.selected_finding = target.index;
                visual_state.view.focus = value.pixel_findings[target.index].bounds;
            }
        }
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
        else if constexpr (std::is_same_v<T, PdfSignatureReport>) {
            signature_state.view = ui::SignaturePanelState::View::signatures;
            if (target.index < value.signatures.size()) signature_state.selected_signature = target.index;
        }
#endif
    }, slot.report->payload);
}

const std::vector<Finding>& Workspace::current_findings() {
    if (findings_dirty || findings_locale != cyui::locale()) {
        findings = collect_findings(slots);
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
        else {
            if (picked == Pick::data) assign(tessdata, chosen);
            else assign(certificate, chosen);
            save_preferences();
        }
    }
    if (identifying.valid() && identifying.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        identity = identifying.get();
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
            const auto analysis = *active;
            active.reset();
            cancelling = false;
            std::unique_ptr<Report, decltype(&cdl_release)> report(update.state == 1 ? update.report : nullptr, cdl_release);
            if (active_generation == generation) {
                auto& slot = slots[static_cast<std::size_t>(analysis)];
                if (update.state == 1 && report) {
                    slot.report = std::move(report);
                    slot.output = update.output ? update.output : "";
                    slot.error.clear();
                    slot.state = SlotState::done;
                    slot.report_page = slot.page;
                    reset_panel(analysis);
                    slot.texture.reset();
#ifdef CYDOCLAB_APP_PDFIUM
                    if (slot.report->preview) {
                        const auto& image = *slot.report->preview;
                        slot.texture.reset(SDL_CreateTexture(platform.renderer, SDL_PIXELFORMAT_BGRA32, SDL_TEXTUREACCESS_STATIC,
                            static_cast<int>(image.width), static_cast<int>(image.height)));
                        if (slot.texture && !SDL_UpdateTexture(slot.texture.get(), nullptr, image.bgra.data(),
                                                               static_cast<int>(image.stride))) slot.texture.reset();
                        if (slot.texture) SDL_SetTextureBlendMode(slot.texture.get(), SDL_BLENDMODE_NONE);
                        slot.report->preview.reset();
                    }
#endif
                } else if (update.state == 3) {
                    slot.state = slot.report ? SlotState::done : SlotState::cancelled;
                } else {
                    slot.state = SlotState::failed;
                    slot.error = update.message && *update.message ? update.message : tr("The analysis failed without a message.");
                }
                findings_dirty = true;
            }
        }
    }
    if (!active && !queue.empty()) {
        const auto analysis = queue.front();
        queue.pop_front();
        auto& slot = slots[static_cast<std::size_t>(analysis)];
        const Request request{document.c_str(), "", tessdata.data(), languages[0] ? languages.data() : "eng", certificate.data(),
            archive_pin.data(), analysis, std::max(1, slot.page)};
        if (const auto* failure = submit(&request)) {
            slot.state = SlotState::failed;
            slot.error = failure;
        } else {
            active = analysis;
            active_generation = generation;
            slot.state = SlotState::running;
            progress = 0;
            next_poll = 0;
        }
    }
}

} // namespace app

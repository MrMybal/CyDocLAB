#include "workspace.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include <stb_image_write.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace app {
namespace {

std::string escape(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const auto c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default: out.push_back(c);
        }
    }
    return out;
}

std::string base64(const std::vector<std::uint8_t>& data) {
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        const unsigned value = (data[i] << 16) | (i + 1 < data.size() ? data[i + 1] << 8 : 0) | (i + 2 < data.size() ? data[i + 2] : 0);
        out += alphabet[(value >> 18) & 63];
        out += alphabet[(value >> 12) & 63];
        out += i + 1 < data.size() ? alphabet[(value >> 6) & 63] : '=';
        out += i + 2 < data.size() ? alphabet[value & 63] : '=';
    }
    return out;
}

std::string png(int width, int height, const std::uint8_t* pixels, int components) {
    std::vector<std::uint8_t> encoded;
    const auto write = [](void* context, void* data, int size) {
        auto* target = static_cast<std::vector<std::uint8_t>*>(context);
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        target->insert(target->end(), bytes, bytes + size);
    };
    if (width <= 0 || height <= 0 || !stbi_write_png_to_func(write, &encoded, width, height, components, pixels, width * components)) {
        return {};
    }
    return "data:image/png;base64," + base64(encoded);
}

std::string now_utc() {
    using namespace std::chrono;
    const auto now = floor<seconds>(system_clock::now());
    const auto day = floor<days>(now);
    const year_month_day calendar{day};
    const hh_mm_ss clock{now - day};
    char buffer[40];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u %02lld:%02lld:%02lld UTC", static_cast<int>(calendar.year()),
        static_cast<unsigned>(calendar.month()), static_cast<unsigned>(calendar.day()),
        static_cast<long long>(clock.hours().count()), static_cast<long long>(clock.minutes().count()),
        static_cast<long long>(clock.seconds().count()));
    return buffer;
}

const char* severity_key(Severity value) {
    constexpr const char* keys[]{"high", "medium", "low", "info", "ok"};
    return keys[static_cast<int>(value)];
}

const char* severity_name(Severity value) {
    constexpr const char* names[]{"High", "Medium", "Low", "Info", "Confirmed"};
    return names[static_cast<int>(value)];
}

const char* state_name(SlotState value) {
    constexpr const char* names[]{"Not run", "Queued", "Running", "Done", "Failed", "Cancelled"};
    return names[static_cast<int>(value)];
}

struct Box {
    double left, top, width, height; // Percent of the raster.
    const char* tone;
    std::string caption;
};

std::string figure(const Thumbnail& image, const std::vector<Box>& boxes, const std::string& caption) {
    const auto source = png(image.width, image.height, image.rgba.data(), 4);
    if (source.empty()) return {};
    std::ostringstream out;
    out << "<figure><div class=\"page\"><img alt=\"\" src=\"" << source << "\">";
    char style[160];
    for (const auto& box : boxes) {
        std::snprintf(style, sizeof(style), "left:%.3f%%;top:%.3f%%;width:%.3f%%;height:%.3f%%", box.left, box.top,
            std::max(box.width, 0.4), std::max(box.height, 0.4));
        out << "<span class=\"box " << box.tone << "\" style=\"" << style << "\" title=\"" << escape(box.caption) << "\"></span>";
    }
    out << "</div><figcaption>" << escape(caption) << "</figcaption></figure>";
    return out.str();
}

#if defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL)
Box box(cydoclab::RasterRectangle rect, std::size_t width, std::size_t height, const char* tone, std::string caption) {
    const auto w = static_cast<double>(std::max<std::size_t>(width, 1));
    const auto h = static_cast<double>(std::max<std::size_t>(height, 1));
    return {rect.left * 100 / w, rect.top * 100 / h, (rect.right - rect.left) * 100 / w, (rect.bottom - rect.top) * 100 / h, tone,
            std::move(caption)};
}
#endif

constexpr std::string_view style = R"(
body{font:14px/1.5 "Segoe UI",system-ui,sans-serif;color:#1d2027;background:#f4f5f7;margin:0}
main{max-width:1080px;margin:0 auto;padding:32px 28px 64px;background:#fff;min-height:100vh;box-shadow:0 0 24px #0001}
h1{font-size:26px;margin:0 0 4px}h2{font-size:19px;margin:36px 0 10px;padding-bottom:6px;border-bottom:2px solid #e3e6eb}
h3{font-size:15px;margin:22px 0 8px}.muted{color:#626a78}.mono{font-family:Consolas,"Cascadia Mono",monospace;word-break:break-all}
table{border-collapse:collapse;width:100%;margin:8px 0}th,td{text-align:left;vertical-align:top;padding:7px 10px;border-bottom:1px solid #e6e8ec}
th{background:#f3f5f8;font-weight:600;color:#3a404c}table.kv th{width:220px;background:none;color:#626a78;font-weight:500}
.badge{display:inline-block;padding:1px 9px;border-radius:10px;font-size:12px;font-weight:600;white-space:nowrap}
.high{background:#fde2e1;color:#a01b16}.medium{background:#fff0d1;color:#8a5300}.low{background:#e1eefc;color:#1b4f8a}
.info{background:#eceef2;color:#4a505c}.ok{background:#ddf4e4;color:#1d6b38}
.tiles{display:flex;gap:10px;flex-wrap:wrap;margin:10px 0}.tile{flex:1;min-width:110px;border:1px solid #e3e6eb;border-radius:8px;padding:10px 14px}
.tile b{display:block;font-size:22px}.note{background:#f6f8fb;border-left:4px solid #8aa4c8;padding:10px 14px;margin:12px 0;white-space:pre-wrap}
.warning{border-left-color:#e0a030}figure{margin:16px 0}figcaption{color:#626a78;font-size:13px;margin-top:4px}
.page{position:relative;display:inline-block;max-width:100%;border:1px solid #d8dce3}.page img{display:block;max-width:100%}
.box{position:absolute;border:2px solid #d03b33;background:#d03b3322}.box.medium{border-color:#d68a00;background:#d68a0022}
.box.low{border-color:#2f73c0;background:#2f73c022}footer{margin-top:48px;color:#626a78;font-size:12px}
@media print{body{background:#fff}main{box-shadow:none;max-width:none}h2{break-after:avoid}figure,tr{break-inside:avoid}}
)";

} // namespace

std::string Workspace::report_html() {
    using namespace cydoclab;
    const auto& items = current_findings();
    std::ostringstream out;
    out << "<!DOCTYPE html><html lang=\"" << (cyui::locale() == "fr" ? "fr" : "en") << "\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>"
        << escape(tr("Analysis report") + " · " + (identity ? identity->name : std::string{})) << "</title><style>" << style
        << "</style></head><body><main>";
    out << "<h1>" << escape(tr("Analysis report")) << "</h1><div class=\"muted\">" << escape(format(tr("Generated by CyDocLab {} on {}"),
        {"0.1.0", now_utc()})) << "</div>";

    out << "<h2>" << escape(tr("Case")) << "</h2><table class=\"kv\">";
    const auto row = [&](const std::string& caption, const std::string& value, bool mono = false) {
        if (value.empty()) return;
        out << "<tr><th>" << escape(caption) << "</th><td" << (mono ? " class=\"mono\"" : "") << ">" << escape(value) << "</td></tr>";
    };
    row(tr("Case reference"), case_reference.data());
    row(tr("Analyst"), analyst.data());
    if (identity) {
        row(tr("Document"), identity->name);
        row(tr("Location"), utf8(path(document.c_str()).parent_path()));
        row(tr("Size"), ui::format_size(identity->bytes) + " (" + std::to_string(identity->bytes) + " " + tr("bytes") + ")");
        row("SHA-256", identity->sha256, true);
    }
    out << "</table>";
    if (notes[0]) out << "<h3>" << escape(tr("Notes")) << "</h3><div class=\"note\">" << escape(notes.data()) << "</div>";

    // Summary of findings.
    std::array<std::size_t, 5> counts{};
    for (const auto& item : items) ++counts[static_cast<std::size_t>(item.severity)];
    out << "<h2>" << escape(tr("Findings")) << "</h2><div class=\"tiles\">";
    for (int level = 0; level < 5; ++level) {
        const auto severity = static_cast<Severity>(level);
        out << "<div class=\"tile\"><b>" << counts[static_cast<std::size_t>(level)] << "</b><span class=\"badge " << severity_key(severity)
            << "\">" << escape(tr(severity_name(severity))) << "</span></div>";
    }
    out << "</div><div class=\"note warning\">" << escape(tr("Findings are points to examine, not verdicts. Review each one with its "
        "location, coverage and diagnostics against the original file.")) << "</div>";
    if (items.empty()) {
        out << "<p class=\"muted\">" << escape(tr("No findings yet")) << "</p>";
    } else {
        out << "<table><tr><th>" << escape(tr("Severity")) << "</th><th>" << escape(tr("Analysis")) << "</th><th>"
            << escape(tr("Finding")) << "</th><th>" << escape(tr("Detail")) << "</th></tr>";
        for (const auto& item : items) {
            out << "<tr><td><span class=\"badge " << severity_key(item.severity) << "\">" << escape(tr(severity_name(item.severity)))
                << "</span></td><td>" << escape(tr(mode_info(item.mode).name)) << "</td><td>" << escape(item.title) << "</td><td>"
                << escape(item.detail) << "</td></tr>";
        }
        out << "</table>";
    }

    // Analyses that ran.
    out << "<h2>" << escape(tr("Analyses")) << "</h2><table><tr><th>" << escape(tr("Analysis")) << "</th><th>" << escape(tr("Page"))
        << "</th><th>" << escape(tr("Status")) << "</th><th>" << escape(tr("JSON summary")) << "</th></tr>";
    for (int analysis = 0; analysis < mode_count; ++analysis) {
        for (const auto& [page_key, result] : slots[static_cast<std::size_t>(analysis)].results) {
            if (result.state == SlotState::idle) continue;
            out << "<tr><td>" << escape(tr(mode_info(analysis).name)) << "</td><td>" << (page_key ? std::to_string(page_key) : "—")
                << "</td><td>" << escape(tr(state_name(result.state)));
            if (!result.error.empty()) out << " — " << escape(result.error);
            out << "</td><td class=\"mono\">" << escape(result.output) << "</td></tr>";
        }
    }
    out << "</table>";

    // Metadata.
    if (const auto* found = report(metadata)) {
        if (const auto* value = std::get_if<MetadataReport>(&found->payload)) {
            out << "<h2>" << escape(tr("Metadata")) << "</h2><table class=\"kv\">";
            row(tr("Title"), value->title);
            row(tr("Author"), value->author);
            row(tr("Last author"), value->last_author);
            row(tr("Software"), value->creator_tool);
            row(tr("Producer"), value->producer);
            row(tr("Created"), value->created);
            row(tr("Modified"), value->modified);
            out << "</table>";
            if (!value->history.empty()) {
                out << "<h3>" << escape(tr("History")) << "</h3><table><tr><th>" << escape(tr("When")) << "</th><th>" << escape(tr("Action"))
                    << "</th><th>" << escape(tr("Software")) << "</th></tr>";
                for (const auto& event : value->history) {
                    out << "<tr><td>" << escape(event.when) << "</td><td>" << escape(event.action) << "</td><td>" << escape(event.software)
                        << "</td></tr>";
                }
                out << "</table>";
            }
            out << "<h3>" << escape(tr("Properties")) << "</h3><table><tr><th>" << escape(tr("Name")) << "</th><th>" << escape(tr("Value"))
                << "</th></tr>";
            for (std::size_t i = 0; i < value->properties.size() && i < 400; ++i) {
                out << "<tr><td class=\"mono\">" << escape(value->properties[i].name) << "</td><td>" << escape(value->properties[i].value)
                    << "</td></tr>";
            }
            out << "</table>";
        }
    }

#ifdef CYDOCLAB_UI_SIGNATURES
    if (const auto* found = report(signatures)) {
        if (const auto* value = std::get_if<PdfSignatureReport>(&found->payload); value && !value->signatures.empty()) {
            out << "<h2>" << escape(tr("PDF signatures")) << "</h2><table><tr><th>#</th><th>" << escape(tr("Signer")) << "</th><th>"
                << escape(tr("Integrity")) << "</th><th>" << escape(tr("Signed coverage")) << "</th><th>" << escape(tr("Bytes after signing"))
                << "</th></tr>";
            constexpr const char* integrity[]{"Verified", "Invalid", "Unsupported", "Unavailable"};
            constexpr const char* coverage[]{"Whole file", "Signed revision", "Unconfirmed", "Invalid byte range"};
            for (std::size_t i = 0; i < value->signatures.size(); ++i) {
                const auto& sig = value->signatures[i];
                out << "<tr><td>" << i + 1 << "</td><td>" << escape(sig.signers.empty() ? sig.field_name : sig.signers.front().subject)
                    << "</td><td>" << escape(tr(integrity[static_cast<int>(sig.integrity)])) << "</td><td>"
                    << escape(tr(coverage[static_cast<int>(sig.coverage)])) << "</td><td>" << sig.bytes_after_signature << "</td></tr>";
            }
            out << "</table>";
        }
    }
#endif

    // Pages with their marked areas.
    std::ostringstream pages;
#ifdef CYDOCLAB_UI_OCR
    for (const auto& [page_key, result] : slots[ocr].results) {
        if (!result.report || result.thumbnail.rgba.empty()) continue;
        const auto* value = std::get_if<PdfScanComparison>(&result.report->payload);
        if (!value) continue;
        std::vector<Box> boxes;
        for (const auto& block : value->blocks) {
            if (block.finding == PdfScanFinding::matches_scan) continue;
            boxes.push_back(box(block.bounds, value->width, value->height,
                block.finding == PdfScanFinding::inconclusive ? "low" : "high", block.pdf_text));
        }
        pages << figure(result.thumbnail, boxes, format(tr("OCR comparison · page {} · {} marked block(s)"),
            {std::to_string(value->page), std::to_string(boxes.size())}));
    }
#endif
#ifdef CYDOCLAB_UI_VISUAL
    for (const auto& [page_key, result] : slots[visual].results) {
        if (!result.report || result.thumbnail.rgba.empty()) continue;
        const auto* value = std::get_if<VisualScanReport>(&result.report->payload);
        if (!value) continue;
        std::vector<Box> boxes;
        for (std::size_t i = 0; i < value->duplicates.regions.size(); ++i) {
            const auto caption = format(tr("Match {}"), {std::to_string(i + 1)});
            boxes.push_back(box(value->duplicates.regions[i].first, value->width, value->height, "medium", caption));
            boxes.push_back(box(value->duplicates.regions[i].second, value->width, value->height, "medium", caption));
        }
        for (const auto& finding : value->pixel_findings) boxes.push_back(box(finding.bounds, value->width, value->height, "low", {}));
        pages << figure(result.thumbnail, boxes, format(tr("Scan inspection · page {} · {} marked area(s)"),
            {std::to_string(value->page.value_or(1)), std::to_string(boxes.size())}));
    }
#endif
    if (comparison.output && !comparison.output->difference.bgra.empty()) {
        const auto& raster = comparison.output->difference;
        std::vector<std::uint8_t> rgba(raster.bgra.size());
        for (std::size_t i = 0; i < rgba.size(); i += 4) {
            rgba[i] = raster.bgra[i + 2];
            rgba[i + 1] = raster.bgra[i + 1];
            rgba[i + 2] = raster.bgra[i];
            rgba[i + 3] = 255;
        }
        const auto source = png(raster.width, raster.height, rgba.data(), 4);
        if (!source.empty()) {
            pages << "<figure><div class=\"page\"><img alt=\"\" src=\"" << source << "\"></div><figcaption>"
                  << escape(format(tr("Revision comparison · page {} · revision {} to revision {} · changed pixels in red"),
                      {std::to_string(comparison.computed.page), std::to_string(comparison.computed.before + 1),
                       std::to_string(comparison.computed.after + 1)})) << "</figcaption></figure>";
        }
    }
    if (const auto figures = pages.str(); !figures.empty()) {
        out << "<h2>" << escape(tr("Pages")) << "</h2>" << figures;
    }
    out << "<footer>" << escape(tr("CyDocLab examines a private copy of the document and never modifies the original.")) << "<br>"
        << escape(format(tr("Report generated on {}."), {now_utc()})) << "</footer></main></body></html>\n";
    return out.str();
}

void Workspace::export_report(const std::string& target) {
    if (notes_dirty) save_case();
    auto file = path(target.c_str());
    if (file.extension().empty()) file += ".html";
    try {
        const auto html = report_html();
        std::ofstream output(file, std::ios::binary | std::ios::trunc);
        output << html;
        if (!output) throw std::runtime_error(tr("The report could not be written."));
        cyui::notify(format(tr("Report saved: {}"), {utf8(file.filename())}).c_str(), cyui::Tone::success, 5);
        auto location = utf8(file.lexically_normal());
        std::ranges::replace(location, '\\', '/');
        SDL_OpenURL(("file:///" + location).c_str());
    } catch (const std::exception& failure) {
        cyui::notify(failure.what(), cyui::Tone::error, 6);
    }
}

} // namespace app

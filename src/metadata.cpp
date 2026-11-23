#include <cydoclab/metadata.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>

#include <qpdf/QPDFExc.hh>

#include "metadata_detail.hpp"
#include "pdf_detail.hpp"

namespace cydoclab {
namespace {

using detail::MetadataSink;

std::string hex(std::string_view bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const auto c : bytes) {
        const auto value = static_cast<unsigned char>(c);
        out.push_back(digits[value >> 4]);
        out.push_back(digits[value & 15]);
    }
    return out;
}

std::string pdf_value(QPDFObjectHandle value) {
    if (value.isString()) return value.getUTF8Value();
    if (value.isName()) return value.getName();
    if (value.isBool()) return value.getBoolValue() ? "true" : "false";
    if (value.isInteger()) return std::to_string(value.getIntValue());
    if (value.isDictionary() || value.isArray() || value.isReal()) return value.unparse();
    return {};
}

void read_pdf(const Document& document, MetadataSink& sink) {
    const auto bytes = document.bytes();
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    try {
        QPDF pdf;
        detail::parse_pdf(pdf, text, {});
        auto trailer = pdf.getTrailer();
        auto info = trailer.getKey("/Info");
        if (info.isDictionary()) {
            for (const auto& key : info.getKeys()) {
                auto value = pdf_value(info.getKey(key));
                if (!value.empty()) sink.add(MetadataSource::pdf_info, key, std::move(value));
            }
        }
        auto ids = trailer.getKey("/ID");
        if (ids.isArray() && ids.getArrayNItems() == 2 && ids.getArrayItem(0).isString() && ids.getArrayItem(1).isString()) {
            sink.add(MetadataSource::pdf_trailer, "/ID[0]", hex(ids.getArrayItem(0).getStringValue()));
            sink.add(MetadataSource::pdf_trailer, "/ID[1]", hex(ids.getArrayItem(1).getStringValue()));
        }
        auto metadata = pdf.getRoot().getKey("/Metadata");
        if (metadata.isStream()) {
            auto length = metadata.getDict().getKey("/Length");
            if (length.isInteger() && length.getIntValue() > static_cast<long long>(sink.options.max_xmp_bytes)) {
                sink.warn("The XMP packet exceeds the configured limit");
                sink.report.complete = false;
            } else {
                const auto data = metadata.getStreamData(qpdf_dl_generalized);
                detail::read_xmp({reinterpret_cast<const char*>(data->getBuffer()), data->getSize()}, sink);
            }
        }
        if (pdf.anyWarnings()) sink.warn("QPDF reported warnings while reading the metadata");
    } catch (const QPDFExc& error) {
        throw Error(ErrorCode::malformed, std::string("Unable to read the PDF metadata: ") + error.what());
    } catch (const Error&) {
        throw;
    } catch (const std::bad_alloc&) {
        throw;
    } catch (const std::exception& error) {
        throw Error(ErrorCode::malformed, std::string("Unable to read the PDF metadata: ") + error.what());
    }
}

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string clean(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
}

const MetadataProperty* find(const MetadataReport& report, MetadataSource source, std::string_view name) {
    for (const auto& item : report.properties) {
        if (item.source == source && item.name == name && !clean(item.value).empty()) return &item;
    }
    return nullptr;
}

struct Key {
    MetadataSource source;
    std::string_view name;
};

std::string first_of(const MetadataReport& report, std::initializer_list<Key> keys) {
    for (const auto& key : keys) {
        if (const auto* item = find(report, key.source, key.name)) return clean(item->value);
    }
    return {};
}

const char* source_label(MetadataSource source) {
    switch (source) {
    case MetadataSource::pdf_info: return "Info";
    case MetadataSource::pdf_xmp: return "XMP";
    case MetadataSource::pdf_trailer: return "trailer";
    case MetadataSource::office_core: return "core.xml";
    case MetadataSource::office_app: return "app.xml";
    case MetadataSource::office_custom: return "custom.xml";
    case MetadataSource::office_summary: return "SummaryInformation";
    case MetadataSource::exif: return "EXIF";
    case MetadataSource::png_text: return "PNG";
    }
    return "";
}

struct DateValue {
    const MetadataProperty* property;
    MetadataTime time;
};

std::optional<DateValue> date(const MetadataReport& report, Key key) {
    const auto* item = find(report, key.source, key.name);
    if (!item) return std::nullopt;
    const auto time = parse_metadata_time(item->value);
    if (!time) return std::nullopt;
    return DateValue{item, *time};
}

bool comparable(const MetadataTime& a, const MetadataTime& b) { return a.zoned == b.zoned; }

std::string describe(const DateValue& value) {
    return std::string(source_label(value.property->source)) + " " + value.property->name + " = " + clean(value.property->value);
}

// "2026-03-02 09:00:00 UTC" for a dated value with a time zone, the date without a zone otherwise.
std::string display_time(const std::string& raw) {
    const auto time = parse_metadata_time(raw);
    if (!time) return raw;
    using namespace std::chrono;
    const auto day = floor<days>(time->time);
    const year_month_day calendar{day};
    const hh_mm_ss clock{time->time - day};
    char buffer[40];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u %02lld:%02lld:%02lld%s", static_cast<int>(calendar.year()),
        static_cast<unsigned>(calendar.month()), static_cast<unsigned>(calendar.day()),
        static_cast<long long>(clock.hours().count()), static_cast<long long>(clock.minutes().count()),
        static_cast<long long>(clock.seconds().count()), time->zoned ? " UTC" : "");
    return buffer;
}

constexpr std::string_view editors[]{
    "photoshop", "gimp", "paint.net", "affinity photo", "pixelmator", "ilovepdf", "smallpdf", "sejda", "pdfescape",
    "pdf-xchange editor", "pdfelement", "foxit phantompdf", "foxit pdf editor", "nitro pro", "nitro pdf", "inkscape",
    "master pdf editor", "pdf candy", "soda pdf", "pdffiller", "dochub", "pdf24", "pdfsam", "canva"};

} // namespace

std::optional<MetadataTime> parse_metadata_time(std::string_view value) {
    using namespace std::chrono;
    auto text = value;
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    if (text.starts_with("D:")) text.remove_prefix(2);
    std::size_t at = 0;
    const auto number = [&](std::size_t digits, int& out) {
        if (at + digits > text.size()) return false;
        int result = 0;
        for (std::size_t i = 0; i < digits; ++i) {
            const auto c = text[at + i];
            if (c < '0' || c > '9') return false;
            result = result * 10 + (c - '0');
        }
        out = result;
        at += digits;
        return true;
    };
    const auto skip = [&](char separator) {
        if (at < text.size() && text[at] == separator) {
            ++at;
            return true;
        }
        return false;
    };
    int year = 0, month = 1, day = 1, hour = 0, minute = 0, second = 0;
    if (!number(4, year) || year < 1900 || year > 9999) return std::nullopt;
    const bool compact = at < text.size() && text[at] >= '0' && text[at] <= '9';
    if (compact) {
        // PDF: YYYYMMDDHHmmSS, each later part optional.
        (void)(number(2, month) && number(2, day) && number(2, hour) && number(2, minute) && number(2, second));
    } else if (at < text.size() && (text[at] == '-' || text[at] == ':')) {
        // ISO 8601 (YYYY-MM-DDTHH:MM:SS) or EXIF (YYYY:MM:DD HH:MM:SS).
        const auto separator = text[at];
        if (skip(separator) && number(2, month) && skip(separator) && number(2, day) &&
            at < text.size() && (text[at] == 'T' || text[at] == ' ')) {
            ++at;
            if (number(2, hour) && skip(':') && number(2, minute) && skip(':')) (void)number(2, second);
        }
    }
    if (!compact && at < text.size() && text[at] == '.') {
        ++at;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9') ++at;
    }
    const year_month_day calendar{std::chrono::year(year), std::chrono::month(static_cast<unsigned>(month)),
                                  std::chrono::day(static_cast<unsigned>(day))};
    if (!calendar.ok() || hour > 23 || minute > 59 || second > 60) return std::nullopt;
    auto time = sys_days(calendar) + hours(hour) + minutes(minute) + seconds(second);
    bool zoned = false;
    if (at < text.size() && (text[at] == 'Z' || text[at] == 'z')) {
        zoned = true;
    } else if (at < text.size() && (text[at] == '+' || text[at] == '-')) {
        const auto sign = text[at] == '-' ? -1 : 1;
        ++at;
        int offset_hours = 0, offset_minutes = 0;
        if (number(2, offset_hours)) {
            skip('\'');
            skip(':');
            number(2, offset_minutes);
            if (offset_hours <= 23 && offset_minutes <= 59) {
                time -= sign * (hours(offset_hours) + minutes(offset_minutes));
                zoned = true;
            }
        }
    }
    return MetadataTime{time_point_cast<seconds>(time), zoned};
}

void assess_metadata(MetadataReport& report, const MetadataOptions& options) {
    using S = MetadataSource;
    report.signals.clear();
    report.title = first_of(report, {{S::pdf_info, "/Title"}, {S::pdf_xmp, "dc:title"}, {S::office_core, "dc:title"},
        {S::office_summary, "Title"}, {S::exif, "ImageDescription"}, {S::png_text, "Title"}});
    report.author = first_of(report, {{S::pdf_info, "/Author"}, {S::pdf_xmp, "dc:creator"}, {S::office_core, "dc:creator"},
        {S::office_summary, "Author"}, {S::exif, "Artist"}, {S::png_text, "Author"}});
    report.last_author = first_of(report, {{S::office_core, "cp:lastModifiedBy"}, {S::office_summary, "Last author"}});
    report.creator_tool = first_of(report, {{S::pdf_info, "/Creator"}, {S::pdf_xmp, "xmp:CreatorTool"}, {S::office_app, "Application"},
        {S::office_summary, "Application"}, {S::exif, "Software"}, {S::png_text, "Software"}});
    report.producer = first_of(report, {{S::pdf_info, "/Producer"}, {S::pdf_xmp, "pdf:Producer"}});
    report.created = first_of(report, {{S::pdf_info, "/CreationDate"}, {S::pdf_xmp, "xmp:CreateDate"}, {S::office_core, "dcterms:created"},
        {S::office_summary, "Created"}, {S::exif, "DateTimeOriginal"}, {S::png_text, "Creation Time"}});
    report.modified = first_of(report, {{S::pdf_info, "/ModDate"}, {S::pdf_xmp, "xmp:ModifyDate"}, {S::office_core, "dcterms:modified"},
        {S::office_summary, "Last saved"}, {S::exif, "DateTime"}});
    report.created = display_time(report.created);
    report.modified = display_time(report.modified);

    const auto signal = [&](MetadataSignalKind kind, std::string detail) {
        for (const auto& existing : report.signals) {
            if (existing.kind == kind && existing.detail == detail) return;
        }
        report.signals.push_back({kind, std::move(detail)});
    };

    // Modification before creation, within one source.
    const std::pair<Key, Key> lifecycles[]{
        {{S::pdf_info, "/CreationDate"}, {S::pdf_info, "/ModDate"}},
        {{S::pdf_xmp, "xmp:CreateDate"}, {S::pdf_xmp, "xmp:ModifyDate"}},
        {{S::office_core, "dcterms:created"}, {S::office_core, "dcterms:modified"}},
        {{S::office_summary, "Created"}, {S::office_summary, "Last saved"}},
        {{S::exif, "DateTimeOriginal"}, {S::exif, "DateTime"}},
    };
    for (const auto& [created_key, modified_key] : lifecycles) {
        const auto created = date(report, created_key);
        const auto modified = date(report, modified_key);
        if (created && modified && comparable(created->time, modified->time) &&
            modified->time.time + std::chrono::seconds(60) < created->time.time) {
            signal(MetadataSignalKind::modified_before_created, describe(*created) + " · " + describe(*modified));
        }
    }

    // The same event recorded differently by two sources.
    const std::pair<Key, Key> mirrors[]{
        {{S::pdf_info, "/CreationDate"}, {S::pdf_xmp, "xmp:CreateDate"}},
        {{S::pdf_info, "/ModDate"}, {S::pdf_xmp, "xmp:ModifyDate"}},
    };
    for (const auto& [first_key, second_key] : mirrors) {
        const auto first = date(report, first_key);
        const auto second = date(report, second_key);
        if (first && second && comparable(first->time, second->time)) {
            const auto gap = first->time.time - second->time.time;
            if (gap > std::chrono::seconds(120) || gap < std::chrono::seconds(-120)) {
                signal(MetadataSignalKind::dates_disagree, describe(*first) + " · " + describe(*second));
            }
        }
    }
    const std::pair<Key, Key> software[]{
        {{S::pdf_info, "/Producer"}, {S::pdf_xmp, "pdf:Producer"}},
        {{S::pdf_info, "/Creator"}, {S::pdf_xmp, "xmp:CreatorTool"}},
    };
    for (const auto& [first_key, second_key] : software) {
        const auto* first = find(report, first_key.source, first_key.name);
        const auto* second = find(report, second_key.source, second_key.name);
        if (first && second && lower(clean(first->value)) != lower(clean(second->value))) {
            signal(MetadataSignalKind::software_disagrees, std::string(source_label(first->source)) + " " + first->name + " = " +
                clean(first->value) + " · " + source_label(second->source) + " " + second->name + " = " + clean(second->value));
        }
    }

    // Known editors among the producing applications.
    std::set<std::string> applications;
    for (const auto& item : report.properties) {
        static constexpr std::string_view names[]{"/Creator", "/Producer", "xmp:CreatorTool", "pdf:Producer", "Application",
            "Software", "photoshop:History"};
        if (std::ranges::find(names, item.name) != std::end(names)) applications.insert(clean(item.value));
    }
    for (const auto& event : report.history) if (!event.software.empty()) applications.insert(clean(event.software));
    for (const auto& application : applications) {
        const auto name = lower(application);
        // "Foxit PDF Editor" and "Foxit PDF Editor 12.1" name the same editor: keep the most precise.
        if (std::ranges::any_of(applications, [&](const std::string& other) {
                return other.size() > application.size() && lower(other).starts_with(name);
            })) continue;
        if (std::ranges::any_of(editors, [&](std::string_view editor) { return name.find(editor) != std::string::npos; })) {
            signal(MetadataSignalKind::editing_software, application);
        }
    }

    // History of saves and conversions.
    if (!report.history.empty()) {
        std::map<std::string, std::size_t> actions;
        for (const auto& event : report.history) ++actions[event.action.empty() ? "unknown" : event.action];
        std::string detail;
        for (const auto& [action, count] : actions) {
            if (!detail.empty()) detail += ", ";
            detail += action + " × " + std::to_string(count);
        }
        signal(MetadataSignalKind::edit_history, detail);
    }

    const auto* document_id = find(report, S::pdf_xmp, "xmpMM:DocumentID");
    const auto* original_id = find(report, S::pdf_xmp, "xmpMM:OriginalDocumentID");
    if (document_id && original_id && clean(document_id->value) != clean(original_id->value)) {
        signal(MetadataSignalKind::derived_document, "xmpMM:DocumentID = " + clean(document_id->value) +
            " · xmpMM:OriginalDocumentID = " + clean(original_id->value));
    }
    for (const auto& item : report.properties) {
        if (item.source == S::pdf_xmp && item.name.starts_with("xmpMM:DerivedFrom")) {
            signal(MetadataSignalKind::derived_document, item.name + " = " + clean(item.value));
            break;
        }
    }
    const auto* first_id = find(report, S::pdf_trailer, "/ID[0]");
    const auto* second_id = find(report, S::pdf_trailer, "/ID[1]");
    if (first_id && second_id && first_id->value != second_id->value) {
        signal(MetadataSignalKind::file_identifiers_differ, first_id->value + " · " + second_id->value);
    }
    if (!report.author.empty() && !report.last_author.empty() && lower(report.author) != lower(report.last_author)) {
        signal(MetadataSignalKind::different_last_author, report.author + " · " + report.last_author);
    }

    const auto now = options.reference_time.value_or(
        std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now()));
    for (const auto& item : report.properties) {
        if (item.source == S::pdf_trailer) continue;
        const auto lowered = lower(item.name);
        if (lowered.find("date") == std::string::npos && lowered.find("time") == std::string::npos &&
            lowered.find("created") == std::string::npos && lowered.find("modified") == std::string::npos &&
            lowered.find("saved") == std::string::npos && lowered.find("printed") == std::string::npos) continue;
        if (lowered == "edit time" || lowered == "totaltime" || lowered.starts_with("offsettime")) continue;
        if (const auto time = parse_metadata_time(item.value); time && time->time > now + std::chrono::hours(24)) {
            signal(MetadataSignalKind::future_date, std::string(source_label(item.source)) + " " + item.name + " = " + clean(item.value));
        }
    }
    const auto meaningful = std::ranges::count_if(report.properties, [](const MetadataProperty& item) {
        return item.source != S::pdf_trailer;
    });
    if (meaningful == 0 && report.history.empty()) signal(MetadataSignalKind::no_metadata, {});
}

MetadataReport inspect_metadata(const Document& document, const MetadataOptions& options) {
    MetadataReport report;
    report.sha256 = document.digest();
    report.format = document.format();
    MetadataSink sink{report, options};
    const auto bytes = document.bytes();
    switch (document.format()) {
    case DocumentFormat::pdf: read_pdf(document, sink); break;
    case DocumentFormat::jpeg: detail::read_jpeg(bytes, sink); break;
    case DocumentFormat::png: detail::read_png(bytes, sink); break;
    case DocumentFormat::tiff: detail::read_tiff(bytes, sink); break;
    default:
        throw Error(ErrorCode::unsupported, "Metadata reading supports PDF, JPEG, PNG and TIFF. Office properties come from the Office inspection.");
    }
    assess_metadata(report, options);
    return report;
}

} // namespace cydoclab

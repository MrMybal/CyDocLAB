#include "pdf_detail.hpp"

#include <algorithm>
#include <charconv>
#include <utility>

#include <qpdf/QPDFExc.hh>

namespace cydoclab::detail {
namespace {

struct RevisionBoundary {
    std::size_t marker;
    std::size_t xref;
    std::size_t end;
};

bool is_pdf_space(char value) {
    return std::string_view("\0\t\n\f\r ", 6).find(value) != std::string_view::npos;
}

bool is_line_ending(char value) {
    return value == '\r' || value == '\n';
}

std::optional<RevisionBoundary> read_boundary(std::string_view bytes, std::size_t marker) {
    if (marker > 0 && !is_line_ending(bytes[marker - 1])) {
        return std::nullopt;
    }
    auto position = marker + std::string_view("startxref").size();
    if (position >= bytes.size() || !is_pdf_space(bytes[position])) {
        return std::nullopt;
    }
    while (position < bytes.size() && is_pdf_space(bytes[position])) {
        ++position;
    }
    const auto* end = bytes.data() + bytes.size();
    std::size_t xref = 0;
    const auto parsed = std::from_chars(bytes.data() + position, end, xref);
    if (parsed.ec != std::errc{} || xref >= marker || parsed.ptr == end || !is_pdf_space(*parsed.ptr)) {
        return std::nullopt;
    }
    position = static_cast<std::size_t>(parsed.ptr - bytes.data());
    while (position < bytes.size() && is_pdf_space(bytes[position])) {
        ++position;
    }
    constexpr std::string_view eof = "%%EOF";
    if (!bytes.substr(position).starts_with(eof)) {
        return std::nullopt;
    }
    position += eof.size();
    while (position < bytes.size() && !is_line_ending(bytes[position])) {
        if (!is_pdf_space(bytes[position])) {
            return std::nullopt;
        }
        ++position;
    }
    if (position < bytes.size() && bytes[position] == '\r') {
        ++position;
    }
    if (position < bytes.size() && bytes[position] == '\n') {
        ++position;
    }
    return RevisionBoundary{marker, xref, position};
}

std::optional<RevisionBoundary> find_boundary(std::string_view bytes, std::optional<std::size_t> xref = {}) {
    auto marker = bytes.rfind("startxref");
    while (marker != std::string_view::npos) {
        const auto boundary = read_boundary(bytes, marker);
        if (boundary && (!xref || boundary->xref == *xref)) {
            return boundary;
        }
        if (marker == 0) {
            break;
        }
        marker = bytes.rfind("startxref", marker - 1);
    }
    return std::nullopt;
}

bool same_location(const PdfObjectLocation& before, const PdfObjectLocation& after,
                   const PdfObjectIndex& older, const PdfObjectIndex& newer) {
    if (before != after || !after.object_stream) {
        return before == after;
    }
    const PdfObjectRef stream_ref{*after.object_stream, 0};
    const auto old_stream = older.find(stream_ref);
    const auto new_stream = newer.find(stream_ref);
    return old_stream != older.end() && new_stream != newer.end() && old_stream->second == new_stream->second;
}

void compare_objects(PdfRevision& revision, const PdfObjectIndex& older, const PdfObjectIndex& newer) {
    for (const auto& [ref, location] : newer) {
        const auto entry = older.find(ref);
        if (entry == older.end()) {
            revision.added.push_back(ref);
        } else if (!same_location(entry->second, location, older, newer)) {
            revision.replaced.push_back(ref);
        }
    }
    for (const auto& [ref, location] : older) {
        if (!newer.contains(ref)) {
            revision.removed.push_back(ref);
        }
    }
}

} // namespace

PdfHistory read_history(QPDF& pdf, std::string_view bytes, const PdfOptions& options,
                        const PdfObjectIndex& latest_objects) {
    PdfHistory result;
    const auto latest = find_boundary(bytes);
    if (!latest || options.max_revisions == 0) {
        result.warnings.emplace_back(!latest ? "No usable startxref/EOF boundary found" : "Revision analysis disabled");
        return result;
    }
    const bool trailing_data = !std::ranges::all_of(bytes.substr(latest->end), is_pdf_space);
    if (trailing_data) {
        result.warnings.emplace_back("Data follows the last recognized EOF boundary");
    }
    auto boundary = *latest;
    auto previous = pdf.getTrailer().getKey("/Prev");
    bool linearized = pdf.isLinearized();
    auto newer = latest_objects;
    result.revisions.push_back({boundary.xref, boundary.end, {}, {}, {}});
    while (!previous.isNull()) {
        if (!previous.isInteger() || previous.getIntValue() < 0 ||
            static_cast<unsigned long long>(previous.getIntValue()) >= bytes.size()) {
            result.warnings.emplace_back("A revision has an invalid /Prev pointer");
            break;
        }
        const auto xref = static_cast<std::size_t>(previous.getIntValue());
        if (linearized && xref > boundary.xref && xref < boundary.marker) {
            previous = QPDFObjectHandle::newNull(); // Linearization can use two xref sections in one revision.
            break;
        }
        if (xref >= boundary.xref) {
            result.warnings.emplace_back("The /Prev chain does not point to an earlier xref section");
            break;
        }
        if (result.revisions.size() >= options.max_revisions) {
            result.warnings.emplace_back("Revision limit reached");
            break;
        }
        const auto older_boundary = find_boundary(bytes.substr(0, boundary.xref), xref);
        if (!older_boundary) {
            result.warnings.emplace_back("No matching startxref/EOF boundary for /Prev");
            break;
        }
        try {
            QPDF older;
            parse_pdf(older, bytes.substr(0, older_boundary->end), options);
            auto older_objects = object_index(older, options);
            previous = older.getTrailer().getKey("/Prev").isInteger()
                ? QPDFObjectHandle::newInteger(older.getTrailer().getKey("/Prev").getIntValue())
                : QPDFObjectHandle::newNull();
            if (previous.isNull() && !older.getTrailer().getKey("/Prev").isNull()) {
                result.warnings.emplace_back("A historical revision has an invalid /Prev entry");
                break;
            }
            linearized = older.isLinearized();
            compare_objects(result.revisions.back(), older_objects, newer);
            boundary = *older_boundary;
            result.revisions.push_back({boundary.xref, boundary.end, {}, {}, {}});
            newer = std::move(older_objects);
            if (older.anyWarnings()) {
                result.warnings.emplace_back("QPDF reported warnings in a historical revision");
            }
        } catch (const QPDFExc& error) {
            result.warnings.emplace_back(std::string("Unable to parse a historical revision: ") + error.what());
            break;
        } catch (const Error& error) {
            result.warnings.emplace_back(error.what());
            break;
        }
    }
    if (previous.isNull() && result.warnings.empty() && !trailing_data) {
        compare_objects(result.revisions.back(), {}, newer);
        result.complete = true;
    }
    std::ranges::reverse(result.revisions);
    return result;
}

} // namespace cydoclab::detail

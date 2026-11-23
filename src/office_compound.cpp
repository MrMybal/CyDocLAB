#include "office_detail.hpp"

#include <algorithm>
#include <cstdint>
#include <chrono>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

namespace cydoclab::detail {
namespace {

using Bytes = std::span<const std::uint8_t>;
using Sector = std::uint32_t;
constexpr Sector free_sector = 0xffffffffu;
constexpr Sector end_of_chain = 0xfffffffeu;
constexpr Sector fat_sector = 0xfffffffdu;
constexpr Sector difat_sector = 0xfffffffcu;

[[noreturn]] void damaged(std::string message) {
    throw Error(ErrorCode::malformed, std::move(message));
}

std::uint16_t u16(Bytes bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(bytes[offset] | (static_cast<unsigned>(bytes[offset + 1]) << 8));
}

std::uint32_t u32(Bytes bytes, std::size_t offset) {
    return u16(bytes, offset) | (static_cast<std::uint32_t>(u16(bytes, offset + 2)) << 16);
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7f) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ff) {
        out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
}

std::string wide_string(Bytes bytes) {
    std::string result;
    for (std::size_t offset = 0; offset + 1 < bytes.size(); offset += 2) {
        std::uint32_t cp = u16(bytes, offset);
        if (cp >= 0xd800 && cp <= 0xdbff && offset + 3 < bytes.size()) {
            const auto low = u16(bytes, offset + 2);
            if (low >= 0xdc00 && low <= 0xdfff) {
                cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                offset += 2;
            }
        }
        append_utf8(result, cp >= 0xd800 && cp <= 0xdfff ? 0xfffd : cp);
    }
    return result;
}

std::string excel_string(Bytes bytes, std::size_t length, bool unicode_flag) {
    if (unicode_flag && bytes.empty()) {
        damaged("Truncated BIFF string");
    }
    const bool wide = unicode_flag && (bytes.front() & 1) != 0;
    if (unicode_flag) {
        bytes = bytes.subspan(1);
    }
    if (length > bytes.size() / (wide ? 2 : 1)) {
        damaged("Truncated BIFF string");
    }
    if (wide) {
        return wide_string(bytes.first(length * 2));
    }
    std::string result;
    for (const auto value : bytes.first(length)) {
        append_utf8(result, value);
    }
    return result;
}

struct Entry {
    std::string name;
    std::uint8_t type;
    Sector left;
    Sector right;
    Sector child;
    Sector first;
    std::uint64_t size;
};

struct PathEntry {
    std::string path;
    const Entry* entry;
};

class Compound {
public:
    Compound(Bytes bytes, std::size_t max_entries) : bytes_(bytes) {
        constexpr std::uint8_t signature[]{0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1};
        if (bytes.size() < 512 || !std::ranges::equal(bytes.first(8), signature) || u16(bytes, 28) != 0xfffe ||
            u16(bytes, 32) != 6 || u32(bytes, 56) != 4096) {
            damaged("Invalid compound file header");
        }
        version_ = u16(bytes, 26);
        const auto shift = u16(bytes, 30);
        if (!((version_ == 3 && shift == 9) || (version_ == 4 && shift == 12))) {
            damaged("Unsupported compound sector layout");
        }
        sector_size_ = std::size_t{1} << shift;
        if (bytes.size() / sector_size_ < 2 || bytes.size() / sector_size_ - 1 >= difat_sector) {
            damaged("Invalid compound file size");
        }
        sector_count_ = bytes.size() / sector_size_ - 1;
        read_fat();
        read_directory(max_entries);
    }

    [[nodiscard]] const std::map<std::string, PathEntry>& paths() const { return paths_; }

    [[nodiscard]] const PathEntry* stream(std::string name) const {
        const auto found = paths_.find(std::move(name));
        return found != paths_.end() && found->second.entry->type == 2 ? &found->second : nullptr;
    }

    [[nodiscard]] std::vector<std::uint8_t> read(const Entry& entry, std::size_t limit) {
        if (entry.size > bytes_.size()) {
            damaged("Compound stream size exceeds the file size");
        }
        const auto wanted = std::min(static_cast<std::size_t>(entry.size), limit);
        std::vector<std::uint8_t> result;
        result.reserve(wanted);
        if (wanted == 0) {
            return result;
        }
        const bool mini = entry.size < 4096;
        if (mini) {
            read_minifat();
        }
        const auto& table = mini ? minifat_ : fat_;
        const auto chunk = mini ? std::size_t{64} : sector_size_;
        auto sector = entry.first;
        std::vector<bool> seen(table.size());
        while (result.size() < wanted) {
            if (sector >= table.size() || seen[sector]) {
                damaged("Invalid or circular compound stream chain");
            }
            seen[sector] = true;
            const auto data = mini ? mini_sector(sector) : regular_sector(sector);
            const auto take = std::min(chunk, wanted - result.size());
            result.insert(result.end(), data.begin(), data.begin() + static_cast<std::ptrdiff_t>(take));
            sector = table[sector];
        }
        if (wanted == entry.size && sector != end_of_chain) {
            damaged("Compound stream chain extends beyond its declared size");
        }
        return result;
    }

private:
    [[nodiscard]] Bytes regular_sector(Sector index) const {
        if (index >= sector_count_) {
            damaged("Compound sector is outside the file");
        }
        return bytes_.subspan((static_cast<std::size_t>(index) + 1) * sector_size_, sector_size_);
    }

    [[nodiscard]] std::vector<Sector> regular_chain(Sector first, std::size_t limit) const {
        std::vector<Sector> chain;
        std::vector<bool> seen(fat_.size());
        auto index = first;
        while (index != end_of_chain) {
            if (index >= fat_.size() || seen[index]) {
                damaged("Invalid or circular compound sector chain");
            }
            if (chain.size() >= limit) {
                throw Error(ErrorCode::limit, "Compound sector chain exceeds its configured limit");
            }
            seen[index] = true;
            chain.push_back(index);
            index = fat_[index];
        }
        return chain;
    }

    void read_fat() {
        const auto count = u32(bytes_, 44);
        const auto difat_count = u32(bytes_, 72);
        if (count == 0 || count > sector_count_ || difat_count > sector_count_) {
            damaged("Invalid compound FAT sector counts");
        }
        std::vector<Sector> sectors;
        std::vector<bool> used(sector_count_);
        const auto add_fat = [&](Sector id) {
            if (id != free_sector) {
                if (id >= sector_count_ || used[id] || sectors.size() >= count) {
                    damaged("Invalid or duplicated compound FAT sector");
                }
                used[id] = true;
                sectors.push_back(id);
            }
        };
        for (std::size_t offset = 76; offset < 512; offset += 4) {
            add_fat(u32(bytes_, offset));
        }
        auto next = u32(bytes_, 68);
        std::vector<Sector> difat;
        for (std::uint32_t index = 0; index < difat_count; ++index) {
            const auto data = regular_sector(next);
            if (used[next]) {
                damaged("Circular compound DIFAT chain");
            }
            used[next] = true;
            difat.push_back(next);
            for (std::size_t offset = 0; offset < data.size() - 4; offset += 4) {
                add_fat(u32(data, offset));
            }
            next = u32(data, data.size() - 4);
        }
        if (sectors.size() != count || (difat_count != 0 && next != end_of_chain)) {
            damaged("Incomplete compound FAT or DIFAT chain");
        }
        fat_.reserve(sector_count_);
        for (const auto index : sectors) {
            const auto data = regular_sector(index);
            for (std::size_t offset = 0; offset < data.size() && fat_.size() < sector_count_; offset += 4) {
                fat_.push_back(u32(data, offset));
            }
        }
        if (fat_.size() != sector_count_ ||
            std::ranges::any_of(sectors, [&](auto sector) { return fat_[sector] != fat_sector; }) ||
            std::ranges::any_of(difat, [&](auto sector) { return fat_[sector] != difat_sector; })) {
            damaged("Compound FAT does not describe its sectors");
        }
    }

    void read_directory(std::size_t max_entries) {
        const auto per_sector = sector_size_ / 128;
        const auto directory = regular_chain(u32(bytes_, 48), max_entries / per_sector);
        if (directory.empty() || (version_ == 4 && directory.size() != u32(bytes_, 40))) {
            damaged("Invalid compound directory stream");
        }
        for (const auto index : directory) {
            const auto data = regular_sector(index);
            for (std::size_t offset = 0; offset < data.size(); offset += 128) {
                const auto bytes = data.subspan(offset, 128);
                const auto type = bytes[66];
                const auto name_size = u16(bytes, 64);
                std::string name;
                if (type != 0) {
                    if ((type != 1 && type != 2 && type != 5) || name_size < 2 || name_size > 64 ||
                        name_size % 2 != 0 || u16(bytes, name_size - 2) != 0) {
                        damaged("Invalid compound directory entry");
                    }
                    name = wide_string(bytes.first(name_size - 2));
                    if (name.empty() || name.find_first_of("/\\") != std::string::npos || name.find('\0') != std::string::npos) {
                        damaged("Invalid compound directory name");
                    }
                }
                const auto size = static_cast<std::uint64_t>(u32(bytes, 120)) |
                    (version_ == 4 ? static_cast<std::uint64_t>(u32(bytes, 124)) << 32 : 0);
                entries_.push_back({std::move(name), type, u32(bytes, 68), u32(bytes, 72), u32(bytes, 76), u32(bytes, 116), size});
            }
        }
        if (entries_.front().type != 5) {
            damaged("Compound root entry is missing");
        }
        struct Pending { Sector id; std::string parent; };
        std::vector<Pending> pending{{entries_.front().child, {}}};
        std::vector<bool> seen(entries_.size());
        seen[0] = true;
        while (!pending.empty()) {
            auto current = std::move(pending.back());
            pending.pop_back();
            if (current.id == free_sector) {
                continue;
            }
            if (current.id >= entries_.size() || seen[current.id]) {
                damaged("Invalid or circular compound directory tree");
            }
            seen[current.id] = true;
            const auto& entry = entries_[current.id];
            if (entry.type != 1 && entry.type != 2) {
                damaged("Invalid referenced compound directory entry");
            }
            auto path = current.parent.empty() ? entry.name : current.parent + '/' + entry.name;
            if (path.size() > 4096) {
                throw Error(ErrorCode::limit, "Compound storage path exceeds the inspection limit");
            }
            if (!paths_.emplace(lower_ascii(path), PathEntry{path, &entry}).second) {
                damaged("Duplicate compound storage or stream path");
            }
            if (entry.type == 1) {
                pending.push_back({entry.child, std::move(path)});
            }
            pending.push_back({entry.left, current.parent});
            pending.push_back({entry.right, std::move(current.parent)});
        }
    }

    void read_minifat() {
        if (!minifat_.empty()) {
            return;
        }
        const auto root = entries_.front();
        if (root.size == 0 || root.size > bytes_.size()) {
            damaged("Invalid compound mini stream size");
        }
        const auto sectors = (static_cast<std::size_t>(root.size) + sector_size_ - 1) / sector_size_;
        mini_stream_ = regular_chain(root.first, sectors);
        const auto count = u32(bytes_, 64);
        const auto minifat_sectors = regular_chain(u32(bytes_, 60), count);
        if (mini_stream_.size() != sectors || minifat_sectors.size() != count || count == 0) {
            damaged("Invalid compound MiniFAT or mini stream chain");
        }
        const auto capacity = static_cast<std::size_t>(root.size) / 64;
        for (const auto index : minifat_sectors) {
            const auto data = regular_sector(index);
            for (std::size_t offset = 0; offset < data.size() && minifat_.size() < capacity; offset += 4) {
                minifat_.push_back(u32(data, offset));
            }
        }
    }

    [[nodiscard]] Bytes mini_sector(Sector id) const {
        const auto minis_per_sector = sector_size_ / 64;
        return regular_sector(mini_stream_[id / minis_per_sector]).subspan((id % minis_per_sector) * 64, 64);
    }

    Bytes bytes_;
    std::uint16_t version_ = 0;
    std::size_t sector_size_ = 0;
    std::size_t sector_count_ = 0;
    std::vector<Sector> fat_;
    std::vector<Sector> minifat_;
    std::vector<Sector> mini_stream_;
    std::vector<Entry> entries_;
    std::map<std::string, PathEntry> paths_;
};

bool is_vba_dir(std::string_view key) {
    return key == "vba/dir" || key.ends_with("/vba/dir");
}

std::string biff_auto_name(Bytes record) {
    if (record.size() < 15 || record[3] == 0) {
        return {};
    }
    auto name = excel_string(record.subspan(14), record[3], true);
    if ((u16(record, 0) & 0x0020) != 0 && name.size() == 1) {
        switch (name.front()) {
        case 0x01: return "Auto_Open";
        case 0x02: return "Auto_Close";
        case 0x0a: return "Auto_Activate";
        case 0x0b: return "Auto_Deactivate";
        default: return {};
        }
    }
    return is_excel4_auto_name(name) ? std::move(name) : std::string{};
}

std::string hyperlink_string(Bytes& data) {
    if (data.size() < 4) {
        damaged("Truncated BIFF hyperlink string");
    }
    const auto length = u32(data, 0);
    data = data.subspan(4);
    if (length == 0) {
        return {};
    }
    if (length > data.size() / 2 || u16(data, (length - 1) * 2) != 0) {
        damaged("Invalid BIFF hyperlink string length");
    }
    auto result = wide_string(data.first((length - 1) * 2));
    data = data.subspan(length * 2);
    return result;
}

void inspect_biff_hyperlink(Bytes record, const OfficeLocation& location, OfficeInspection& inspection) {
    if (record.size() < 32 || u32(record, 24) != 2) {
        damaged("Invalid BIFF Hyperlink Object header");
    }
    const auto flags = u32(record, 28);
    if ((flags & 1) == 0) {
        return; // The optional location string refers to an internal workbook location.
    }
    auto data = record.subspan(32);
    if ((flags & 0x10) != 0) {
        (void)hyperlink_string(data);
    }
    if ((flags & 0x80) != 0) {
        (void)hyperlink_string(data);
    }
    if ((flags & 0x100) != 0) {
        inspection.record(external_reference(OfficeExternalKind::hyperlink, location, hyperlink_string(data)));
        return;
    }

    constexpr std::uint8_t url_id[]{0xe0, 0xc9, 0xea, 0x79, 0xf9, 0xba, 0xce, 0x11, 0x8c, 0x82, 0, 0xaa, 0, 0x4b, 0xa9, 0x0b};
    constexpr std::uint8_t file_id[]{0x03, 0x03, 0, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
    if (data.size() < 16) {
        damaged("Truncated BIFF hyperlink moniker identifier");
    }
    const auto id = data.first(16);
    data = data.subspan(16);
    if (std::ranges::equal(id, url_id)) {
        if (data.size() < 4 || u32(data, 0) > data.size() - 4) {
            damaged("Invalid BIFF URL moniker length");
        }
        const auto url = data.subspan(4, u32(data, 0));
        for (std::size_t offset = 0; offset + 1 < url.size(); offset += 2) {
            if (u16(url, offset) == 0) {
                inspection.record(external_reference(OfficeExternalKind::hyperlink, location, wide_string(url.first(offset))));
                return;
            }
        }
        damaged("Unterminated BIFF URL moniker");
    }
    if (std::ranges::equal(id, file_id)) {
        if (data.size() < 6) {
            damaged("Truncated BIFF file moniker");
        }
        const auto length = u32(data, 2);
        if (length == 0 || length > 32767 || length > data.size() - 6 || data[6 + length - 1] != 0) {
            damaged("Invalid BIFF file moniker path length");
        }
        auto link = external_reference(OfficeExternalKind::hyperlink, location,
                                       excel_string(data.subspan(6), length - 1, false));
        if (std::ranges::find(link.signals, OfficeLinkSignal::file_or_network_path) == link.signals.end()) {
            link.signals.push_back(OfficeLinkSignal::file_or_network_path);
        }
        inspection.record(std::move(link));
        return;
    }
    inspection.partial(inspection.report.external_coverage, "A BIFF hyperlink uses an unsupported moniker type");
    inspection.record(external_reference(OfficeExternalKind::hyperlink, location, {}));
}

void inspect_biff(Compound& compound, const PathEntry& workbook, OfficeInspection& inspection) {
    if (!inspection.consume(workbook.entry->size)) {
        inspection.partial(inspection.report.macro_coverage, "Workbook stream exceeds the Office read budget");
        return;
    }
    const auto content = compound.read(*workbook.entry, static_cast<std::size_t>(workbook.entry->size));
    const Bytes bytes(content);
    if (bytes.size() < 8 || u16(bytes, 0) != 0x0809 || u16(bytes, 2) < 4 || u16(bytes, 6) != 0x0005) {
        inspection.partial(inspection.report.macro_coverage, "Workbook globals are outside the supported BIFF5/BIFF8 layout");
        return;
    }
    const auto version = u16(bytes, 4);
    if (version != 0x0500 && version != 0x0600) {
        inspection.partial(inspection.report.macro_coverage, "Workbook BIFF version is outside the supported BIFF5/BIFF8 layout");
        return;
    }
    bool in_globals = true;
    for (std::size_t offset = 0; offset + 4 <= bytes.size();) {
        const auto type = u16(bytes, offset);
        const auto size = u16(bytes, offset + 2);
        if (size > bytes.size() - offset - 4) {
            inspection.partial(in_globals ? inspection.report.macro_coverage : inspection.report.external_coverage,
                               "Workbook has a truncated BIFF record");
            return;
        }
        const auto record = bytes.subspan(offset + 4, size);
        const OfficeLocation location{workbook.path, offset, {}, {}};
        offset += 4 + size;
        if (!in_globals) {
            if (type == 0x01b8) {
                try {
                    inspect_biff_hyperlink(record, location, inspection);
                } catch (const Error& error) {
                    inspection.partial(inspection.report.external_coverage, error.what());
                }
            }
            continue;
        }
        if (type == 0x002f) { // FilePass marks encrypted workbook content.
            inspection.report.encrypted = true;
            inspection.partial(inspection.report.macro_coverage, "Encrypted BIFF content was skipped after FilePass");
            return;
        }
        if (type == 0x000a) { // The global substream ends before the sheet bodies.
            in_globals = false;
            continue;
        }
        try {
            if (type == 0x0085 && size >= 7 && record[5] == 0x01) {
                const auto name = excel_string(record.subspan(7), record[6], version == 0x0600);
                inspection.record(OfficeMacro{OfficeMacroKind::excel4_macro_sheet, location, name, (record[4] & 3) != 0,
                                              {}, workbook.path, true});
            }
            if (type == 0x0018 && version == 0x0600) {
                if (auto name = biff_auto_name(record); !name.empty()) {
                    inspection.record(OfficeMacro{OfficeMacroKind::excel4_auto_name, location, std::move(name),
                                                  (u16(record, 0) & 1) != 0, {}, workbook.path, true});
                }
            }
            if (type == 0x01ae && size >= 4) {
                const auto length = u16(record, 2);
                if (length >= 1 && length <= 255) {
                    const auto target = excel_string(record.subspan(4), length, true);
                    inspection.record(external_reference(OfficeExternalKind::workbook, location, target));
                }
            }
        } catch (const Error& error) {
            inspection.partial(inspection.report.macro_coverage, error.what());
        }
    }
    if (in_globals) {
        inspection.partial(inspection.report.macro_coverage, "Workbook globals ended before a BIFF EOF record");
    }
}

} // namespace

bool contains_vba_directory(Bytes bytes, const OfficeOptions& options) {
    Compound compound(bytes, options.max_entries);
    for (const auto& [key, item] : compound.paths()) {
        if (is_vba_dir(key) && item.entry->type == 2 && item.entry->size > 0 && compound.read(*item.entry, 1).front() == 1) {
            return true;
        }
    }
    return false;
}

std::string filetime_text(std::uint64_t ticks) {
    // 100-nanosecond intervals since 1601-01-01 UTC.
    constexpr std::uint64_t epoch_offset = 11'644'473'600ull;
    const auto seconds = ticks / 10'000'000ull;
    if (seconds < epoch_offset || seconds - epoch_offset > 253'402'300'799ull) return {};
    using namespace std::chrono;
    const sys_seconds time{std::chrono::seconds(static_cast<long long>(seconds - epoch_offset))};
    const auto day = floor<days>(time);
    const year_month_day calendar{day};
    const hh_mm_ss clock{time - day};
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02uT%02lld:%02lld:%02lldZ", static_cast<int>(calendar.year()),
        static_cast<unsigned>(calendar.month()), static_cast<unsigned>(calendar.day()),
        static_cast<long long>(clock.hours().count()), static_cast<long long>(clock.minutes().count()),
        static_cast<long long>(clock.seconds().count()));
    return buffer;
}

// Reads the first section of an OLE property set ([MS-OLEPS]).
void read_property_set(Bytes stream, bool summary, OfficeInspection& inspection) {
    if (stream.size() < 48 || u16(stream, 0) != 0xfffe || u32(stream, 24) == 0) {
        inspection.warn("A document property stream has an invalid header");
        return;
    }
    const std::size_t section = u32(stream, 44);
    if (section > stream.size() - 8) {
        inspection.warn("A document property section is out of bounds");
        return;
    }
    const std::size_t size = u32(stream, section);
    const std::size_t count = u32(stream, section + 4);
    if (size < 8 || size > stream.size() - section || count > (size - 8) / 8 || count > 4096) {
        inspection.warn("A document property section is damaged");
        return;
    }
    const auto data = stream.subspan(section, size);
    unsigned codepage = 1252;
    for (std::size_t i = 0; i < count; ++i) {
        if (u32(data, 8 + i * 8) == 1 && u32(data, 12 + i * 8) + 6 <= size) codepage = u16(data, u32(data, 12 + i * 8) + 4);
    }
    const auto name = [&](std::uint32_t id) -> const char* {
        if (summary) {
            switch (id) {
            case 2: return "Title";
            case 3: return "Subject";
            case 4: return "Author";
            case 5: return "Keywords";
            case 6: return "Comments";
            case 7: return "Template";
            case 8: return "Last author";
            case 9: return "Revision number";
            case 10: return "Edit time";
            case 11: return "Last printed";
            case 12: return "Created";
            case 13: return "Last saved";
            case 14: return "Pages";
            case 15: return "Words";
            case 18: return "Application";
            default: return nullptr;
            }
        }
        switch (id) {
        case 2: return "Category";
        case 14: return "Manager";
        case 15: return "Company";
        default: return nullptr;
        }
    };
    for (std::size_t i = 0; i < count; ++i) {
        const auto id = u32(data, 8 + i * 8);
        const std::size_t offset = u32(data, 12 + i * 8);
        const auto* caption = name(id);
        if (!caption || offset > size - 4) continue;
        const auto type = u32(data, offset) & 0xffff;
        const auto value = offset + 4;
        std::string text;
        if (type == 0x1e && value + 4 <= size) { // VT_LPSTR
            const std::size_t length = u32(data, value);
            if (length > size - value - 4) continue;
            std::string_view raw(reinterpret_cast<const char*>(data.data() + value + 4), length);
            while (!raw.empty() && raw.back() == '\0') raw.remove_suffix(1);
            if (codepage == 65001) {
                text = std::string(raw);
            } else {
                for (const auto c : raw) append_utf8(text, static_cast<unsigned char>(c));
            }
        } else if (type == 0x1f && value + 4 <= size) { // VT_LPWSTR
            const std::size_t length = u32(data, value);
            if (length > (size - value - 4) / 2) continue;
            text = wide_string(data.subspan(value + 4, length * 2));
        } else if (type == 0x40 && value + 8 <= size) { // VT_FILETIME
            const auto ticks = static_cast<std::uint64_t>(u32(data, value)) | (static_cast<std::uint64_t>(u32(data, value + 4)) << 32);
            if (id == 10) {
                text = std::to_string(ticks / 600'000'000ull) + " min";
            } else {
                text = filetime_text(ticks);
            }
        } else if (type == 0x03 && value + 4 <= size) { // VT_I4
            text = std::to_string(static_cast<std::int32_t>(u32(data, value)));
        } else if (type == 0x02 && value + 2 <= size) { // VT_I2
            text = std::to_string(static_cast<std::int16_t>(u16(data, value)));
        }
        inspection.property(MetadataSource::office_summary, caption, std::move(text));
    }
}

void read_summaries(Compound& compound, OfficeInspection& inspection) {
    for (const auto& [stream_name, summary] : {std::pair{"\x05summaryinformation", true}, std::pair{"\x05documentsummaryinformation", false}}) {
        const auto* entry = compound.stream(stream_name);
        if (!entry || entry->entry->size == 0) continue;
        const auto limit = static_cast<std::size_t>(std::min<std::uint64_t>(entry->entry->size, 1024 * 1024));
        if (!inspection.consume(limit)) return;
        try {
            const auto stream = compound.read(*entry->entry, limit);
            read_property_set(stream, summary, inspection);
        } catch (const Error& error) {
            inspection.warn(error.what());
        }
    }
}

void inspect_compound(Bytes bytes, OfficeInspection& inspection) {
    Compound compound(bytes, inspection.options.max_entries);
    auto& report = inspection.report;
    report.container = OfficeContainer::compound;
    if (compound.stream("encryptedpackage") && compound.stream("encryptioninfo")) {
        report.container = OfficeContainer::encrypted_package;
        report.encrypted = true;
        report.macro_coverage = report.embedded_coverage = report.external_coverage = OfficeCoverage::unavailable;
        inspection.warn("The encrypted Office package requires decryption before inspection");
        return;
    }
    read_summaries(compound, inspection);
    const auto* workbook = compound.stream("workbook");
    if (!workbook) {
        workbook = compound.stream("book");
    }
    const auto* word = compound.stream("worddocument");
    if (workbook) {
        report.family = OfficeFamily::excel;
    } else if (word) {
        report.family = OfficeFamily::word;
    } else if (compound.stream("powerpoint document")) {
        report.family = OfficeFamily::powerpoint;
        inspection.partial(report.macro_coverage, "Legacy PowerPoint binary VBA records are outside the compound stream marker inspection");
    }
    bool has_vba_entry = false;
    for (const auto& [key, item] : compound.paths()) {
        if (item.entry->type == 2 && is_vba_dir(key) && item.entry->size > 0) {
            has_vba_entry = true;
            std::optional<bool> recognized;
            if (inspection.consume(1)) {
                try {
                    recognized = compound.read(*item.entry, 1).front() == 1;
                } catch (const Error& error) {
                    inspection.partial(report.macro_coverage, error.what());
                }
            }
            if (!recognized.value_or(false)) {
                inspection.partial(report.macro_coverage, "The compound VBA/dir stream could not be verified");
            }
            inspection.record(OfficeMacro{OfficeMacroKind::vba_project, {item.path, {}, {}, {}}, item.path,
                                          {}, recognized, item.path, true});
        }
    }
    if (report.family == OfficeFamily::unknown && !has_vba_entry) {
        throw Error(ErrorCode::unsupported, "The compound file does not contain a recognized Office document stream");
    }

    inspection.partial(report.external_coverage, "Legacy links are inspected in BIFF workbook and hyperlink records and linked OLE streams");
    inspection.partial(report.embedded_coverage, "Legacy embedded objects are inventoried through compound storage markers");
    std::map<std::string, OfficeEmbeddedObject> embedded;
    std::set<std::string> linked_storages;
    for (const auto& [key, item] : compound.paths()) {
        const auto slash = key.rfind('/');
        const auto leaf = slash == std::string::npos ? std::string_view(key) : std::string_view(key).substr(slash + 1);
        const auto parent = slash == std::string::npos ? std::string{} : item.path.substr(0, slash);
        const auto container = slash == std::string::npos ? std::string_view{} : std::string_view(key).substr(0, slash);
        const bool object_pool_entry = item.entry->type == 1 && (container == "objectpool" || container.ends_with("/objectpool"));
        if (object_pool_entry) {
            embedded.try_emplace(key, OfficeEmbeddedObject{OfficeEmbeddedKind::ole_object, {item.path, {}, {}, {}}, item.path, true});
        }
        if (item.entry->type != 2 || parent.empty() || !(leaf == "\x01" "ole" || leaf == "\x01" "ole10native")) {
            continue;
        }
        bool linked = false;
        if (leaf == "\x01" "ole" && item.entry->size >= 8) {
            if (!inspection.consume(8)) {
                inspection.partial(report.external_coverage, "Linked OLE stream header exceeds the Office read budget");
            } else {
                try {
                    const auto prefix = compound.read(*item.entry, 8);
                    linked = u32(prefix, 0) == 0x02000001 && (u32(prefix, 4) & 1) != 0;
                } catch (const Error& error) {
                    inspection.partial(report.external_coverage, error.what());
                }
            }
        }
        if (linked) {
            linked_storages.emplace(container);
            embedded.erase(std::string(container));
            inspection.record(external_reference(OfficeExternalKind::linked_object, {item.path, 4, {}, {}}, {}));
        } else if (!linked_storages.contains(std::string(container))) {
            const auto kind = leaf == "\x01" "ole10native" ? OfficeEmbeddedKind::package : OfficeEmbeddedKind::ole_object;
            embedded.insert_or_assign(std::string(container), OfficeEmbeddedObject{kind, {item.path, {}, {}, {}}, parent, true});
        }
    }
    for (auto& [path, item] : embedded) {
        inspection.record(std::move(item));
    }
    if (workbook) {
        try {
            inspect_biff(compound, *workbook, inspection);
        } catch (const Error& error) {
            inspection.partial(report.macro_coverage, error.what());
        }
    }
    if (word && word->entry->size >= 12 && inspection.consume(12)) {
        try {
            const auto prefix = compound.read(*word->entry, 12);
            if (u16(prefix, 0) == 0xa5ec && (u16(prefix, 10) & 0x0100) != 0) {
                report.encrypted = true;
                inspection.partial(report.macro_coverage, "Word reports encrypted content in the File Information Block");
            }
        } catch (const Error& error) {
            inspection.warn(error.what());
        }
    }
}

} // namespace cydoclab::detail

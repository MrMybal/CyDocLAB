#include "eidas_sync_detail.hpp"

#include <algorithm>
#include <array>

namespace cydoclab::detail::eidas {
namespace {

constexpr std::array<std::uint8_t, 8> magic{'C', 'Y', 'E', 'I', 'D', 'A', 'S', 2};
constexpr std::size_t max_locations = 256;
constexpr std::size_t max_url_bytes = 4096;
constexpr std::uint64_t last_calendar_second = 253402300799; // 9999-12-31 UTC.
constexpr auto cache_name = "trusted-lists.bin";
constexpr auto pending_name = "trusted-lists.pending";

[[noreturn]] void invalid_cache() { throw Error(ErrorCode::malformed, "Invalid eIDAS cache; sequence records cannot be recovered"); }
[[noreturn]] void cache_io() { throw Error(ErrorCode::io, "Unable to lock, read or commit the local eIDAS cache"); }

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> data) : remaining_(data) {
        if (!std::ranges::equal(take(magic.size()), magic)) invalid_cache();
    }

    std::uint64_t integer() {
        const auto bytes = take(8);
        std::uint64_t value = 0;
        for (auto byte : bytes) value = (value << 8) | byte;
        return value;
    }

    std::size_t length(std::size_t maximum) {
        const auto value = integer();
        if (value > maximum) invalid_cache();
        return static_cast<std::size_t>(value);
    }

    Time time() {
        const auto seconds = integer();
        if (seconds > last_calendar_second) invalid_cache();
        return Time{std::chrono::seconds{seconds}};
    }

    std::string string(std::size_t maximum) {
        const auto bytes = take(length(maximum));
        if (bytes.empty() || std::ranges::find(bytes, 0) != bytes.end()) invalid_cache();
        return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }

    RemoteList list(std::size_t max_xml) {
        auto location = string(max_url_bytes);
        const auto xml = take(length(max_xml));
        if (xml.empty()) invalid_cache();
        return {std::move(location), {xml.begin(), xml.end()}};
    }

    bool finished() const { return remaining_.empty(); }

private:
    std::span<const std::uint8_t> take(std::size_t size) {
        if (size > remaining_.size()) invalid_cache();
        const auto first = remaining_.first(size);
        remaining_ = remaining_.subspan(size);
        return first;
    }

    std::span<const std::uint8_t> remaining_;
};

class Writer {
public:
    explicit Writer(std::size_t limit) : limit_(limit) { append(magic); }

    void integer(std::uint64_t value) {
        std::array<std::uint8_t, 8> bytes{};
        for (auto it = bytes.rbegin(); it != bytes.rend(); ++it, value >>= 8) *it = static_cast<std::uint8_t>(value);
        append(bytes);
    }

    void time(Time time) {
        const auto seconds = time.time_since_epoch().count();
        if (seconds < 0 || static_cast<std::uint64_t>(seconds) > last_calendar_second) invalid_cache();
        integer(static_cast<std::uint64_t>(seconds));
    }

    void string(std::string_view value) {
        integer(value.size());
        append({reinterpret_cast<const std::uint8_t*>(value.data()), value.size()});
    }

    void list(const RemoteList& list) {
        string(list.location);
        integer(list.xml.size());
        append(list.xml);
    }

    std::span<const std::uint8_t> bytes() const { return data_; }

private:
    void append(std::span<const std::uint8_t> bytes) {
        if (bytes.size() > limit_ - data_.size()) throw Error(ErrorCode::limit, "eIDAS cache exceeds the configured byte limit");
        data_.insert(data_.end(), bytes.begin(), bytes.end());
    }

    std::vector<std::uint8_t> data_;
    std::size_t limit_;
};

} // namespace

CacheFile::CacheFile(const std::filesystem::path& directory) : directory_(directory, "trusted-lists.lock") {}

std::optional<CacheState> CacheFile::read(const EidasSyncOptions& options) const {
    const auto path = directory_.path() / cache_name;
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error) cache_io();
    if (!exists) return {};
    const auto document = Document::open(path, {options.max_cache_bytes});
    Reader input(document.bytes());
    CacheState state;
    state.last_success = input.time();
    state.official_journal_url = input.string(max_url_bytes);
    if (input.length(1) != 0) {
        const auto failed_at = input.time();
        const auto code = input.length(static_cast<std::size_t>(ErrorCode::password));
        if (failed_at < state.last_success) invalid_cache();
        state.failed_refresh = FailedRefresh{failed_at, static_cast<ErrorCode>(code), input.string(1024)};
    }
    state.lotl = input.list(options.max_xml_bytes);
    const auto pivots = input.length(options.max_pivots);
    for (std::size_t i = 0; i < pivots; ++i) state.pivots.push_back(input.list(options.max_xml_bytes));
    const auto national = input.length(max_locations);
    for (std::size_t i = 0; i < national; ++i) {
        auto territory = input.string(2);
        if (!country_code(territory) || territory == "EU" ||
            !state.national.emplace(std::move(territory), input.list(options.max_xml_bytes)).second) invalid_cache();
    }
    const auto failures = input.length(max_locations);
    for (std::size_t i = 0; i < failures; ++i) {
        auto territory = input.string(2);
        auto location = input.string(max_url_bytes);
        const auto code = input.length(static_cast<std::size_t>(ErrorCode::password));
        auto diagnostic = input.string(1024);
        const auto used_cached_list = input.length(1) == 1;
        if (!country_code(territory) || territory == "EU" || used_cached_list != state.national.contains(territory) ||
            std::ranges::find(state.national_failures, territory, &EidasNationalSyncFailure::territory) != state.national_failures.end()) {
            invalid_cache();
        }
        state.national_failures.push_back({std::move(territory), std::move(location), static_cast<ErrorCode>(code),
                                           std::move(diagnostic), used_cached_list});
    }
    const auto sequences = input.length(max_locations);
    for (std::size_t i = 0; i < sequences; ++i) {
        auto territory = input.string(2);
        SequenceRecord record{input.integer(), input.time(), input.string(64)};
        if (!country_code(territory) || record.sequence == 0 || record.sha256.size() != 64 ||
            record.sha256.find_first_not_of("0123456789abcdef") != std::string::npos ||
            !state.sequences.emplace(std::move(territory), std::move(record)).second) invalid_cache();
    }
    if (!input.finished() || !state.sequences.contains("EU")) invalid_cache();
    return state;
}

void CacheFile::commit(const CacheState& state, std::size_t max_bytes) const {
    if (state.national.size() >= max_locations || state.sequences.size() > max_locations) {
        throw Error(ErrorCode::limit, "eIDAS cache has too many national sequence records");
    }
    Writer output(max_bytes);
    output.time(state.last_success);
    output.string(state.official_journal_url);
    output.integer(state.failed_refresh.has_value());
    if (state.failed_refresh) {
        output.time(state.failed_refresh->at);
        output.integer(static_cast<std::uint64_t>(state.failed_refresh->error));
        output.string(state.failed_refresh->diagnostic);
    }
    output.list(state.lotl);
    output.integer(state.pivots.size());
    for (const auto& pivot : state.pivots) output.list(pivot);
    output.integer(state.national.size());
    for (const auto& [territory, list] : state.national) {
        output.string(territory);
        output.list(list);
    }
    output.integer(state.national_failures.size());
    for (const auto& failure : state.national_failures) {
        output.string(failure.territory);
        output.string(failure.location);
        output.integer(static_cast<std::uint64_t>(failure.error));
        output.string(failure.diagnostic);
        output.integer(failure.used_cached_list);
    }
    output.integer(state.sequences.size());
    for (const auto& [territory, record] : state.sequences) {
        output.string(territory);
        output.integer(record.sequence);
        output.time(record.issued);
        output.string(record.sha256);
    }
    directory_.replace(cache_name, pending_name, output.bytes());
}

} // namespace cydoclab::detail::eidas

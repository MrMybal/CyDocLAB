#include "eidas_sync_detail.hpp"

#include <algorithm>
#include <climits>
#include <iterator>

namespace cydoclab::detail::eidas {
namespace {

using namespace std::chrono;

Time current_time() { return floor<seconds>(system_clock::now()); }

std::string_view directory(std::string_view url) {
    return url.substr(0, url.rfind('/') + 1);
}

std::string_view origin(std::string_view url) {
    return url.substr(0, url.find('/', std::string_view("https://").size()));
}

void validate_options(const EidasSyncOptions& options) {
    if (options.cache_directory.empty() || !transport_url(options.lotl_location, true) ||
        !options.lotl_location.ends_with(".xml") || options.lotl_location.find('?') != std::string::npos ||
        !transport_url(options.official_journal_url, true) ||
        options.official_journal_url.ends_with(".xml") || options.lotl_signer_sha256.empty() ||
        options.lotl_signer_sha256.size() > 64 || options.territories.size() > 64 ||
        options.additional_pivot_directories.size() > 16 || options.max_pivots > 64 ||
        options.max_xml_bytes == 0 || options.max_xml_bytes > INT_MAX || options.max_xml_nodes == 0 || options.max_cache_bytes == 0 ||
        options.max_path_candidates == 0 || options.refresh_interval <= seconds::zero() ||
        options.refresh_interval > days{365} || options.retry_interval <= seconds::zero() ||
        options.retry_interval > days{1} || options.request_timeout <= seconds::zero() || options.request_timeout > minutes{10}) {
        throw Error(ErrorCode::invalid_argument, "Invalid eIDAS cache configuration or synchronization limits");
    }
    std::set<std::string> territories;
    for (const auto& territory : options.territories) {
        if (!country_code(territory) || territory == "EU" || !territories.insert(territory).second) {
            throw Error(ErrorCode::invalid_argument, "Invalid or duplicate eIDAS territory");
        }
    }
    for (const auto& prefix : options.additional_pivot_directories) {
        if (!transport_url(prefix, true) || !prefix.ends_with('/') || prefix.find('?') != std::string::npos) {
            throw Error(ErrorCode::invalid_argument, "An allowed pivot directory must be an HTTPS directory URL");
        }
    }
}

bool allowed_lotl_location(std::string_view url, const EidasSyncOptions& options) {
    if (!transport_url(url, true) || !url.ends_with(".xml")) return false;
    const auto direct_child = [url](std::string_view prefix) {
        if (!url.starts_with(prefix)) return false;
        const auto name = url.substr(prefix.size());
        constexpr std::string_view allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.";
        return !name.empty() && name.front() != '.' && name.find_first_not_of(allowed) == std::string_view::npos;
    };
    return direct_child(directory(options.lotl_location)) ||
        std::ranges::any_of(options.additional_pivot_directories, direct_child);
}

struct JournalHistory {
    std::vector<std::string> pivot_urls;
    std::optional<std::string> newer_journal;
};

JournalHistory journal_history(const SignedListXml& xml, const EidasSyncOptions& options) {
    const auto* scheme = child(xml.root(), tsl_ns, "SchemeInformation", true);
    const auto* uris = child(scheme, tsl_ns, "SchemeInformationURI", true);
    JournalHistory history;
    for (auto* uri = uris->children; uri; uri = uri->next) {
        if (!element(uri, tsl_ns, "URI")) continue;
        auto url = text(uri);
        if (url == options.official_journal_url) {
            std::ranges::reverse(history.pivot_urls);
            return history;
        }
        if (!url.ends_with(".xml")) {
            if (!history.newer_journal && transport_url(url, true) &&
                origin(url) == origin(options.official_journal_url)) history.newer_journal = std::move(url);
            continue;
        }
        if (!allowed_lotl_location(url, options) || std::ranges::find(history.pivot_urls, url) != history.pivot_urls.end()) {
            throw Error(ErrorCode::integrity, "Unapproved or duplicate LOTL pivot URL");
        }
        if (history.pivot_urls.size() >= options.max_pivots) throw Error(ErrorCode::limit, "Too many LOTL pivots");
        history.pivot_urls.push_back(std::move(url));
    }
    throw Error(ErrorCode::integrity, "LOTL does not reference the configured Official Journal publication");
}

EidasListPointer european_pointer(const SignedListXml& xml, const EidasSyncOptions& options) {
    auto pointers = read_pointers(xml, true);
    if (pointers.size() != 1 || !allowed_lotl_location(pointers[0].location, options)) {
        throw Error(ErrorCode::integrity, "The LOTL has no unique, approved EU XML location");
    }
    return std::move(pointers[0]);
}

struct VerifiedLists {
    TrustData data;
    std::vector<EidasListEvidence> pivots;
    std::optional<std::string> newer_journal;
    std::vector<EidasNationalSyncFailure> national_failures;
};

template <class PivotLoader>
VerifiedLists verify_lotl(const EidasSyncOptions& options, const RemoteList& active, Time now,
                          std::span<const std::string> initial_pins, PivotLoader&& load_pivot) {
    const auto limit = canonical_limit(options.max_xml_bytes);
    const SignedListXml xml(active.xml, options.max_xml_nodes, limit);
    auto history = journal_history(xml, options);
    VerifiedLists result;
    result.data.as_of = now;
    result.data.max_path_candidates = options.max_path_candidates;
    result.newer_journal = std::move(history.newer_journal);
    auto location = options.lotl_location;
    std::vector<std::string> pins(initial_pins.begin(), initial_pins.end());
    for (std::size_t i = 0; i < history.pivot_urls.size(); ++i) {
        const auto& url = history.pivot_urls[i];
        const auto bytes = load_pivot(url);
        const SignedListXml pivot(bytes, options.max_xml_nodes, limit);
        auto evidence = authenticate_list(sha256(bytes), pivot, lotl_type, "EU", url, pins, now, {}, true);
        const auto preceding = journal_history(pivot, options);
        if (preceding.pivot_urls.size() != i + 1 ||
            !std::ranges::equal(preceding.pivot_urls, std::span(history.pivot_urls).first(i + 1))) {
            throw Error(ErrorCode::integrity, "LOTL pivot does not bind the preceding chain and its own URL");
        }
        if (!result.pivots.empty() &&
            (evidence.sequence <= result.pivots.back().sequence || evidence.issued < result.pivots.back().issued)) {
            throw Error(ErrorCode::integrity, "LOTL pivots are not in signed publication order");
        }
        auto next = european_pointer(pivot, options);
        if (std::ranges::find(next.signer_sha256, evidence.signer_sha256) == next.signer_sha256.end()) {
            throw Error(ErrorCode::integrity, "The LOTL pivot does not list its authenticated signer");
        }
        location = std::move(next.location);
        pins = std::move(next.signer_sha256);
        result.pivots.push_back(std::move(evidence));
    }
    auto& evidence = result.data.lotl;
    evidence = authenticate_list(sha256(active.xml), xml, lotl_type, "EU", location, pins, now, options.minimum_lotl_sequence);
    if (!result.pivots.empty()) {
        const auto& last = result.pivots.back();
        if (evidence.sequence < last.sequence || evidence.issued < last.issued ||
            (evidence.sequence == last.sequence && evidence.sha256 != last.sha256)) {
            throw Error(ErrorCode::integrity, "Active LOTL precedes or conflicts with its final pivot");
        }
    }
    const auto advertised = european_pointer(xml, options);
    if (advertised.location != location ||
        std::ranges::find(advertised.signer_sha256, evidence.signer_sha256) == advertised.signer_sha256.end() ||
        (!result.pivots.empty() && advertised.signer_sha256 != pins)) {
        throw Error(ErrorCode::integrity, "The active LOTL conflicts with its authenticated EU pointer");
    }
    result.data.pointers = read_pointers(xml);
    return result;
}

std::vector<const EidasListPointer*> select_national(const EidasSyncOptions& options, const TrustData& data) {
    std::vector<const EidasListPointer*> selected;
    std::set<std::string_view> territories;
    for (const auto& pointer : data.pointers) {
        if (!options.territories.empty() &&
            std::ranges::find(options.territories, pointer.territory) == options.territories.end()) continue;
        if (!territories.insert(pointer.territory).second) {
            throw Error(ErrorCode::integrity, "Multiple LOTL XML locations for the same selected territory");
        }
        if (!transport_url(pointer.location, false)) throw Error(ErrorCode::integrity, "Unsupported national trusted-list URL");
        if (selected.size() == 64) throw Error(ErrorCode::limit, "Too many national trusted lists");
        selected.push_back(&pointer);
    }
    if (!options.territories.empty() && selected.size() != options.territories.size()) {
        throw Error(ErrorCode::integrity, "A requested territory is absent from the authenticated LOTL");
    }
    return selected;
}

void check_sequence(const CacheState& state, const EidasListEvidence& evidence, bool exact) {
    const auto previous = state.sequences.find(evidence.territory);
    if (previous == state.sequences.end()) {
        if (exact) throw Error(ErrorCode::integrity, "Missing eIDAS cache sequence record for " + evidence.territory);
        return;
    }
    const auto& old = previous->second;
    const auto& comparable_hash = evidence.historical_through ? evidence.archive_payload_sha256 : evidence.sha256;
    if (evidence.sequence < old.sequence || evidence.issued < old.issued ||
        (evidence.sequence == old.sequence && comparable_hash != old.sha256) ||
        (exact && evidence.sequence != old.sequence)) {
        throw Error(ErrorCode::integrity, "Rejected an eIDAS list rollback or conflicting sequence for " + evidence.territory);
    }
}

void record_sequence(CacheState& state, const EidasListEvidence& evidence) {
    check_sequence(state, evidence, false);
    const auto& comparable_hash = evidence.historical_through ? evidence.archive_payload_sha256 : evidence.sha256;
    state.sequences.insert_or_assign(evidence.territory, SequenceRecord{evidence.sequence, evidence.issued, comparable_hash});
}

void append_national(TrustData& data, const EidasListPointer& pointer, const RemoteList& list,
                     const EidasSyncOptions& options, const CacheState& state, bool exact) {
    TrustData parsed;
    parsed.as_of = data.as_of;
    add_national_list(parsed, pointer, list.xml, options.max_xml_nodes, options.max_xml_bytes);
    check_sequence(state, parsed.lists.front(), exact);
    for (auto& service : parsed.services) service.list = data.lists.size();
    data.services.insert(data.services.end(), std::make_move_iterator(parsed.services.begin()),
                        std::make_move_iterator(parsed.services.end()));
    data.lists.push_back(std::move(parsed.lists.front()));
}

std::string bounded_diagnostic(const Error& error) {
    auto diagnostic = std::string(error.what()).substr(0, 1024);
    return diagnostic.empty() ? "eIDAS refresh failed" : diagnostic;
}

VerifiedLists cached_lotl(const EidasSyncOptions& options, const CacheState& state, Time now,
                          std::span<const std::string> pins) {
    auto verified = verify_lotl(options, state.lotl, now, pins, [&](std::string_view url) -> std::span<const std::uint8_t> {
        const auto found = std::ranges::find(state.pivots, url, &RemoteList::location);
        if (found == state.pivots.end()) throw Error(ErrorCode::integrity, "A required LOTL pivot is missing from the cache");
        return found->xml;
    });
    if (state.lotl.location != verified.data.lotl.location) throw Error(ErrorCode::integrity, "Invalid LOTL location in the eIDAS cache");
    check_sequence(state, verified.data.lotl, true);
    return verified;
}

VerifiedLists cached_lists(const EidasSyncOptions& options, const CacheState& state, Time now,
                           std::span<const std::string> pins) {
    auto verified = cached_lotl(options, state, now, pins);
    for (const auto* pointer : select_national(options, verified.data)) {
        const auto failed = std::ranges::find(state.national_failures, pointer->territory, &EidasNationalSyncFailure::territory);
        const auto found = state.national.find(pointer->territory);
        if (failed != state.national_failures.end() && failed->location == pointer->location) {
            verified.national_failures.push_back(*failed);
            if (options.territories.empty() && found == state.national.end()) continue;
        }
        if (found == state.national.end() || found->second.location != pointer->location) {
            throw Error(ErrorCode::io, "A selected national trusted list is missing from the eIDAS cache");
        }
        append_national(verified.data, *pointer, found->second, options, state, true);
    }
    return verified;
}

Time expires(const TrustData& data) {
    auto next = data.lotl.next_update;
    for (const auto& list : data.lists) {
        if (!list.historical_through) next = std::min(next, list.next_update);
    }
    return next;
}

Time next_update(const EidasSyncOptions& options, const CacheState& state) {
    const auto interval = state.national_failures.empty() ? options.refresh_interval :
        std::min(options.refresh_interval, options.retry_interval);
    return state.last_success + interval;
}

struct Refresh {
    CacheState state;
    VerifiedLists lists;
};

Refresh refresh(const EidasSyncOptions& options, const CacheState* previous, std::string location,
                Time now, std::span<const std::string> pins, const EidasListFetcher& fetcher) {
    CacheState state;
    state.last_success = now;
    state.official_journal_url = options.official_journal_url;
    if (previous) state.sequences = previous->sequences;
    std::size_t remaining = options.max_cache_bytes;
    const auto download = [&](std::string_view url, bool national = false) {
        const auto limit = std::min(remaining, options.max_xml_bytes);
        if (limit == 0) throw Error(ErrorCode::limit, "eIDAS synchronizer exceeded its download budget");
        std::vector<std::uint8_t> bytes;
        try {
            bytes = fetcher ? fetcher(url, limit, options.request_timeout) : download_list(url, limit, options.request_timeout, national);
        } catch (const Error& error) {
            throw Error(error.code(), std::string(url) + " " + error.what());
        }
        if (bytes.empty()) throw Error(ErrorCode::malformed, "Empty eIDAS response body");
        if (bytes.size() > limit) throw Error(ErrorCode::limit, "eIDAS response exceeds its byte limit");
        remaining -= bytes.size();
        return RemoteList{std::string(url), std::move(bytes)};
    };
    state.lotl = download(location);
    auto verified = verify_lotl(options, state.lotl, now, pins, [&](std::string_view url) -> std::span<const std::uint8_t> {
        if (previous) {
            const auto saved = std::ranges::find(previous->pivots, url, &RemoteList::location);
            if (saved != previous->pivots.end()) {
                if (saved->xml.size() > remaining) throw Error(ErrorCode::limit, "eIDAS synchronizer exceeded its cache byte budget");
                remaining -= saved->xml.size();
                return state.pivots.emplace_back(*saved).xml;
            }
        }
        return state.pivots.emplace_back(download(url)).xml;
    });
    if (previous && previous->official_journal_url == options.official_journal_url &&
        (state.pivots.size() < previous->pivots.size() ||
         !std::ranges::equal(previous->pivots, std::span(state.pivots).first(previous->pivots.size()), {},
                             &RemoteList::location, &RemoteList::location))) {
        throw Error(ErrorCode::integrity, "Rejected truncation or replacement of the accepted LOTL pivot chain");
    }
    record_sequence(state, verified.data.lotl);
    if (state.lotl.location != verified.data.lotl.location) {
        auto relocated = download(verified.data.lotl.location);
        if (sha256(relocated.xml) != verified.data.lotl.sha256) {
            throw Error(ErrorCode::integrity, "LOTL relocation does not serve the authenticated snapshot");
        }
        state.lotl = std::move(relocated);
    }
    for (const auto* pointer : select_national(options, verified.data)) {
        try {
            auto list = download(pointer->location, true);
            append_national(verified.data, *pointer, list, options, state, false);
            record_sequence(state, verified.data.lists.back());
            state.national.emplace(pointer->territory, std::move(list));
        } catch (const Error& error) {
            if (!options.territories.empty()) throw Error(error.code(), pointer->territory + " " + error.what());
            bool kept = false;
            if (previous) {
                const auto saved = previous->national.find(pointer->territory);
                if (saved != previous->national.end() && saved->second.location == pointer->location &&
                    saved->second.xml.size() <= remaining) {
                    try {
                        append_national(verified.data, *pointer, saved->second, options, state, true);
                        state.national.emplace(pointer->territory, saved->second);
                        remaining -= saved->second.xml.size();
                        kept = true;
                    } catch (const Error&) {
                        // A cached list must still be current and authorized by the new LOTL.
                    }
                }
            }
            state.national_failures.push_back({pointer->territory, pointer->location, error.code(), bounded_diagnostic(error), kept});
        }
    }
    verified.national_failures = state.national_failures;
    if (current_time() >= expires(verified.data)) throw Error(ErrorCode::integrity, "An eIDAS list expired during the refresh");
    return {std::move(state), std::move(verified)};
}

} // namespace
} // namespace cydoclab::detail::eidas

namespace cydoclab {

EidasSyncResult EidasTrustCache::synchronize(const EidasSyncOptions& options, EidasSyncMode mode, const EidasListFetcher& fetcher) {
    using namespace detail::eidas;
    validate_options(options);
    std::vector<std::string> pins;
    for (const auto& pin : options.lotl_signer_sha256) pins.push_back(checked_pin(pin));
    const CacheFile file(options.cache_directory);
    auto previous = file.read(options);
    const auto now = current_time();
    if (previous && previous->last_success > now) throw Error(ErrorCode::integrity, "Clock precedes the last successful eIDAS cache refresh");
    const auto result = [](VerifiedLists verified, EidasSyncSource source, Time last_success, Time next,
                           std::optional<ErrorCode> error = {}, std::string diagnostic = {}) {
        next = std::min(next, expires(verified.data));
        auto impl = std::make_shared<EidasTrustStore::Impl>(EidasTrustStore::Impl{std::move(verified.data)});
        return EidasSyncResult{EidasTrustStore(std::move(impl)), source, last_success, next,
                               std::move(verified.pivots), std::move(verified.newer_journal), error, std::move(diagnostic),
                               std::move(verified.national_failures)};
    };
    if (mode == EidasSyncMode::cache_only) {
        if (!previous) throw Error(ErrorCode::io, "The eIDAS cache does not contain any verified lists");
        return result(cached_lists(options, *previous, now, pins), EidasSyncSource::cache, previous->last_success,
                      next_update(options, *previous));
    }
    if (previous && mode == EidasSyncMode::automatic) {
        const auto* failed = previous->failed_refresh ? &*previous->failed_refresh : nullptr;
        const auto next = failed ? failed->at + options.retry_interval : next_update(options, *previous);
        try {
            if (now < next) {
                auto verified = cached_lists(options, *previous, now, pins);
                return failed ? result(std::move(verified), EidasSyncSource::cache_after_failed_refresh,
                                       previous->last_success, next, failed->error, failed->diagnostic) :
                    result(std::move(verified), EidasSyncSource::cache, previous->last_success, next);
            }
        } catch (const Error&) {
            // An expired or incomplete snapshot still supplies sequence floors for the refresh.
        }
    }
    auto location = options.lotl_location;
    if (previous && location != previous->lotl.location) {
        try {
            location = cached_lotl(options, *previous, previous->last_success, pins).data.lotl.location;
        } catch (const Error&) {
            // A previously learned location needs proof under the current bootstrap configuration.
        }
    }
    std::optional<Refresh> updated;
    try {
        updated = refresh(options, previous ? &*previous : nullptr, std::move(location), now, pins, fetcher);
    } catch (const Error& error) {
        if (previous) {
            const auto failed_at = current_time();
            try {
                auto verified = cached_lists(options, *previous, failed_at, pins);
                previous->failed_refresh = FailedRefresh{failed_at, error.code(), bounded_diagnostic(error)};
                try {
                    file.commit(*previous, options.max_cache_bytes);
                } catch (const Error&) {
                    // A failure to persist the retry time does not invalidate the cached lists.
                }
                return result(std::move(verified), EidasSyncSource::cache_after_failed_refresh,
                              previous->last_success, failed_at + options.retry_interval, error.code(), error.what());
            } catch (const Error&) {
                // Preserve the refresh error when no valid snapshot is available.
            }
        }
        throw;
    }
    file.commit(updated->state, options.max_cache_bytes);
    return result(std::move(updated->lists), EidasSyncSource::refreshed, updated->state.last_success,
                  next_update(options, updated->state));
}

} // namespace cydoclab

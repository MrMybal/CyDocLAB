#pragma once

#include "eidas_cache_file.hpp"
#include "eidas_download.hpp"

#include "eidas_detail.hpp"

#include <cydoclab/eidas_sync.hpp>

namespace cydoclab::detail::eidas {

struct RemoteList {
    std::string location;
    std::vector<std::uint8_t> xml;
};

struct SequenceRecord {
    std::uint64_t sequence;
    Time issued;
    std::string sha256;
};

struct FailedRefresh {
    Time at;
    ErrorCode error;
    std::string diagnostic;
};

struct CacheState {
    Time last_success;
    std::string official_journal_url;
    std::optional<FailedRefresh> failed_refresh;
    RemoteList lotl;
    std::vector<RemoteList> pivots;
    std::map<std::string, RemoteList, std::less<>> national;
    std::vector<EidasNationalSyncFailure> national_failures;
    std::map<std::string, SequenceRecord, std::less<>> sequences;
};

class CacheFile {
public:
    explicit CacheFile(const std::filesystem::path& directory);

    std::optional<CacheState> read(const EidasSyncOptions& options) const;
    void commit(const CacheState& state, std::size_t max_bytes) const;

private:
    LockedCacheDirectory directory_;
};

} // namespace cydoclab::detail::eidas

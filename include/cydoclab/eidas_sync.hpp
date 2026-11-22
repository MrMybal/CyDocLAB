#pragma once

#include <functional>

#include <cydoclab/eidas.hpp>

namespace cydoclab {

enum class EidasSyncMode { automatic, force, cache_only };
enum class EidasSyncSource { refreshed, cache, cache_after_failed_refresh };

struct EidasSyncOptions {
    std::filesystem::path cache_directory;
    std::string lotl_location = "https://ec.europa.eu/tools/lotl/eu-lotl.xml";
    std::string official_journal_url;
    std::vector<std::string> lotl_signer_sha256;
    std::vector<std::string> territories; // Empty discovers all national XML lists and reports unavailable territories.
    std::vector<std::string> additional_pivot_directories; // Each entry is an explicit HTTPS directory URL.
    std::optional<std::uint64_t> minimum_lotl_sequence;
    std::chrono::seconds refresh_interval = std::chrono::hours(12);
    std::chrono::seconds retry_interval = std::chrono::minutes(15);
    std::chrono::seconds request_timeout = std::chrono::seconds(25);
    std::size_t max_xml_bytes = 16 * 1024 * 1024;
    std::size_t max_xml_nodes = 250'000;
    std::size_t max_cache_bytes = 96 * 1024 * 1024;
    std::size_t max_pivots = 32;
    std::size_t max_path_candidates = 2048;
};

// Optional application transport. It must honor the supplied URL, time and byte limit,
// validate HTTPS peers and return the payload of a successful response.
using EidasListFetcher = std::function<std::vector<std::uint8_t>(
    std::string_view, std::size_t, std::chrono::seconds)>;

struct EidasNationalSyncFailure {
    std::string territory;
    std::string location;
    ErrorCode error;
    std::string diagnostic;
    bool used_cached_list = false;
};

struct EidasSyncResult {
    EidasTrustStore trust;
    EidasSyncSource source;
    std::chrono::sys_seconds last_successful_refresh;
    std::chrono::sys_seconds next_refresh;
    std::vector<EidasListEvidence> pivots; // Chronological order from the configured publication.
    std::optional<std::string> newer_official_journal_url;
    std::optional<ErrorCode> refresh_error;
    std::string diagnostic;
    std::vector<EidasNationalSyncFailure> national_failures;
};

class CYDOCLAB_SIGNATURES_EXPORT EidasTrustCache {
public:
    // Reuses a valid snapshot until refresh is due. Cache-only never invokes the transport.
    // On a failed refresh, returns the previous snapshot only while it is still authenticated and current.
    [[nodiscard]] static EidasSyncResult synchronize(
        const EidasSyncOptions& options, EidasSyncMode mode = EidasSyncMode::automatic,
        const EidasListFetcher& fetcher = {});
};

} // namespace cydoclab

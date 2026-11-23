#pragma once

#include <functional>

#include <cydoclab/eidas.hpp>
#include <cydoclab/findings.hpp>

namespace cydoclab {

enum class EidasArchiveStatus { not_checked, verified, invalid, indeterminate };
enum class EidasArchiveRevocation { not_checked, good, revoked, indeterminate };
enum class EidasRevocationKind { crl, ocsp };
enum class EidasRevocationSource { cache, historical_provider, certificate_endpoint };

struct EidasHistoricalRevocationQuery {
    std::string certificate_sha256;
    std::string issuer_sha256;
    std::chrono::sys_seconds generation_time;
    std::vector<std::uint8_t> certificate_der;
    std::vector<std::uint8_t> issuer_der;
    std::vector<std::string> crl_urls;
    std::vector<std::string> ocsp_urls;
};

struct EidasRevocationArtifact {
    EidasRevocationKind kind;
    std::vector<std::uint8_t> der; // Complete CertificateList or OCSPResponse.
};

struct EidasArchiveRevocationOptions {
    std::filesystem::path cache_directory;
    std::function<std::vector<EidasRevocationArtifact>(const EidasHistoricalRevocationQuery&)> historical_provider;
    std::vector<std::string> allowed_network_origins; // Exact HTTP(S) origins, without a path. Empty disables built-in fetching.
    std::size_t max_requests = 16; // Across the archive. Each HTTP attempt or provider invocation counts once.
    std::size_t max_artifacts_per_query = 16; // Per source and per cache entry.
    std::size_t max_artifact_bytes = 4 * 1024 * 1024;
    std::size_t max_cache_bytes = 64 * 1024 * 1024;
    std::chrono::seconds request_timeout{10}; // Per built-in HTTP attempt.
};

struct EidasRecoveredRevocationEvidence {
    EidasRevocationKind kind;
    EidasRevocationSource source;
    std::string sha256;
    std::string certificate_sha256;
    std::string issuer_sha256;
};

struct EidasArchiveOptions {
    std::vector<std::string> historical_lotl_signer_sha256; // Independently obtained historical LOTL signer pins.
    std::optional<std::string> expected_territory;
    std::vector<std::filesystem::path> timestamp_trusted_pem_files;
    std::vector<std::filesystem::path> timestamp_intermediate_pem_files;
    std::vector<std::filesystem::path> timestamp_crl_pem_files;
    std::shared_ptr<const EidasTrustStore> timestamp_trust; // Independently authenticated national lists.
    std::optional<std::chrono::sys_seconds> validation_time;
    std::size_t max_archive_bytes = 32 * 1024 * 1024;
    std::size_t max_entry_bytes = 16 * 1024 * 1024;
    std::size_t max_decoded_bytes = 64 * 1024 * 1024;
    std::size_t max_entries = 128;
    std::size_t max_xml_nodes = 250'000;
    std::size_t max_timestamps = 16;
    EidasArchiveRevocationOptions revocation_recovery;
};

struct EidasArchiveTimestamp {
    std::string manifest;
    std::string token;
    std::vector<std::string> covered_entries;
    std::optional<std::chrono::sys_seconds> generation_time;
    std::string generalized_time;
    std::string signer_sha256;
    EidasArchiveStatus integrity = EidasArchiveStatus::not_checked;
    EidasArchiveStatus authority = EidasArchiveStatus::not_checked;
    EidasArchiveRevocation revocation = EidasArchiveRevocation::not_checked;
    EidasQualification qualification;
    std::vector<std::string> diagnostics;
    std::vector<EidasRecoveredRevocationEvidence> recovered_revocation_evidence;
};

struct EidasArchiveReport {
    EidasArchiveStatus status = EidasArchiveStatus::not_checked; // Provenance, integrity and independently trusted timestamps.
    EidasArchiveStatus revocation_status = EidasArchiveStatus::not_checked; // Certificate revocation coverage at genTime.
    std::string archive_sha256;
    std::string original_entry;
    EidasListEvidence original_tsl;
    EidasListEvidence preceding_lotl;
    EidasListEvidence following_lotl;
    std::vector<EidasArchiveTimestamp> timestamps; // Original timestamp followed by renewals.
    std::vector<std::uint8_t> original_xml; // Exact original national XML, authenticated against the two LOTLs.
    std::optional<EidasTrustStore> historical_trust; // Available when the archive's provenance is verified.
};

// Verifies a closed national TSL and its two historical LOTLs in a timestamped ASiC-E container.
// Malformed containers, manifest mismatches and invalid historical XML raise a typed Error.
[[nodiscard]] CYDOCLAB_SIGNATURES_EXPORT EidasArchiveReport validate_eidas_archive(
    const Document& archive, const EidasArchiveOptions& options);

[[nodiscard]] CYDOCLAB_SIGNATURES_EXPORT std::vector<Finding> archive_findings(const EidasArchiveReport& report);

} // namespace cydoclab

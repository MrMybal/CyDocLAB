#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <utility>

#include <cydoclab/document.hpp>
#include <cydoclab/signatures_export.hpp>

namespace cydoclab {

namespace detail {
struct EidasArchiveAccess;
}

enum class EidasQualificationStatus { not_checked, qualified, not_qualified, indeterminate };
enum class EidasCertificateKind { unknown, electronic_signature, electronic_seal, website_authentication, timestamp };
enum class EidasQscdStatus { unknown, indicated, excluded };
enum class EidasReferenceTimeSource { none, caller_supplied, signature_timestamp, document_timestamp, vri_timestamp, timestamp_generation };

struct EidasServiceEvidence {
    std::string territory;
    std::string list_location;
    std::uint64_t list_sequence = 0;
    std::string list_sha256;
    std::string provider_name;
    std::string service_name;
    std::string service_type;
    std::string service_status;
    std::chrono::sys_seconds status_since;
    std::chrono::sys_seconds evaluated_at;
    std::string service_certificate_sha256;
    std::vector<std::string> qualifiers;
};

struct EidasQualification {
    EidasQualificationStatus status = EidasQualificationStatus::not_checked;
    EidasCertificateKind kind = EidasCertificateKind::unknown;
    EidasQscdStatus qscd = EidasQscdStatus::unknown;
    std::optional<std::chrono::sys_seconds> reference_time;
    EidasReferenceTimeSource time_source = EidasReferenceTimeSource::none;
    std::optional<std::chrono::sys_seconds> certificate_issuance_reference;
    std::vector<EidasServiceEvidence> services;
    std::vector<std::string> diagnostics;
};

struct EidasTrustedListInput {
    std::filesystem::path xml;
    std::string location; // Exact published LOTL pointer URI corresponding to the local XML.
    std::optional<std::uint64_t> minimum_sequence;
};

struct EidasTrustOptions {
    std::filesystem::path lotl_xml;
    std::vector<std::string> lotl_signer_sha256; // Pinned SHA-256 of signing certificate DER, from the OJ.
    std::vector<EidasTrustedListInput> national_lists;
    std::optional<std::chrono::sys_seconds> lists_as_of;
    std::optional<std::uint64_t> minimum_lotl_sequence;
    std::size_t max_xml_bytes = 16 * 1024 * 1024;
    std::size_t max_xml_nodes = 250'000;
    std::size_t max_national_lists = 64;
    std::size_t max_path_candidates = 2048;
};

struct EidasListPointer {
    std::string territory;
    std::string location;
    std::vector<std::string> signer_sha256;
};

struct EidasListEvidence {
    std::string territory;
    std::string location;
    unsigned int version = 0;
    std::uint64_t sequence = 0;
    std::chrono::sys_seconds issued;
    std::chrono::sys_seconds next_update; // sys_seconds::max() for a closed national list.
    std::string sha256;
    std::string signer_sha256;
    std::optional<std::chrono::sys_seconds> historical_through; // Inclusive end of coverage for a closed national list.
    std::optional<std::chrono::sys_seconds> archive_signing_time; // XAdES signed property, when present.
    std::string archive_payload_sha256; // Canonical whole-list payload, independent of the seal.
};

class CYDOCLAB_SIGNATURES_EXPORT EidasTrustStore {
public:
    // Authenticates all provided snapshots. A bad or stale source causes a typed Error.
    [[nodiscard]] static EidasTrustStore load(const EidasTrustOptions& options);
    [[nodiscard]] std::chrono::sys_seconds lists_as_of() const;
    [[nodiscard]] const EidasListEvidence& lotl() const;
    [[nodiscard]] std::span<const EidasListPointer> pointers() const;
    [[nodiscard]] std::span<const EidasListEvidence> lists() const;

    // Evaluates trusted-list qualification at a supplied time. The caller supplies the time proof and revocation context.
    [[nodiscard]] EidasQualification assess_certificate(
        std::span<const std::uint8_t> certificate_der,
        std::span<const std::vector<std::uint8_t>> intermediates_der,
        std::chrono::sys_seconds reference_time,
        EidasCertificateKind purpose = EidasCertificateKind::unknown) const;

private:
    friend class EidasTrustCache;
    friend struct detail::EidasArchiveAccess;
    struct Impl;
    explicit EidasTrustStore(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}
    std::shared_ptr<const Impl> impl_;
};

} // namespace cydoclab

#pragma once

#include <chrono>

#include <cydoclab/eidas.hpp>
#include <cydoclab/findings.hpp>
#include <cydoclab/pdf.hpp>
#include <cydoclab/signatures_export.hpp>

namespace cydoclab {

enum class PdfSignatureIntegrity { verified, invalid, unsupported, unavailable };
enum class PdfSignatureCoverage { whole_file, signed_revision, unconfirmed, invalid_byte_range };
enum class PdfCertificateValidity { valid, expired, not_yet_valid, unavailable };
enum class PdfCertificateTrust { not_checked, trusted, untrusted, indeterminate };
enum class PdfCertificateRevocation { not_checked, good, revoked, indeterminate };
enum class PdfTimestampKind { document, signature_value, vri_signature_value };
enum class PdfDocMdpStatus { not_applicable, allowed, forbidden, indeterminate };
enum class PdfFieldMdpStatus { not_applicable, allowed, forbidden, indeterminate };
enum class PdfFieldMdpAction { all, include, exclude };
enum class PdfFieldMdpSource { transform, signature_field_lock };
enum class PdfFieldMdpChangeKind { added, removed, replaced, modified };
enum class PdfDssEvidenceKind { certificate, crl, ocsp, vri_timestamp };
enum class PdfDssEvidenceStatus { decoded, malformed, unsupported, limit_exceeded };
enum class PdfPadesEvidenceStatus { unavailable, verified, invalid, indeterminate };

struct PdfDssVriTimestampLocation {
    std::string key;
    std::optional<std::size_t> revision;
    bool has_tu = false;
};

struct PdfDssEvidence {
    PdfDssEvidenceKind kind = PdfDssEvidenceKind::certificate;
    PdfDssEvidenceStatus status = PdfDssEvidenceStatus::malformed;
    PdfObjectRef object;
    std::string sha256;
    std::size_t decoded_bytes = 0;
    std::vector<std::size_t> revisions;
    std::vector<std::size_t> dss_array_revisions;
    std::vector<std::string> vri_keys;
    bool present_in_latest = false;
    bool present_in_dss_array = false;
    std::string diagnostic;
    std::vector<PdfDssVriTimestampLocation> timestamp_locations;
};

struct PdfPadesCertificateEvidence {
    std::string sha256;
    std::string subject;
    bool trust_anchor = false;
    PdfCertificateRevocation revocation = PdfCertificateRevocation::not_checked;
    std::optional<std::size_t> embedded_certificate; // Index in PdfSignatureReport::dss_evidence.
    std::vector<std::size_t> revocation_evidence;
    std::string diagnostic;
};

struct PdfPadesChainEvidence {
    PdfPadesEvidenceStatus status = PdfPadesEvidenceStatus::indeterminate;
    std::optional<std::chrono::sys_seconds> reference_time;
    std::optional<std::chrono::sys_seconds> valid_until;
    std::vector<PdfPadesCertificateEvidence> chain;
    std::vector<std::string> diagnostics;
};

struct PdfPadesLongTermValidation {
    PdfPadesEvidenceStatus lt = PdfPadesEvidenceStatus::unavailable;
    PdfPadesEvidenceStatus lta = PdfPadesEvidenceStatus::unavailable;
    std::vector<PdfPadesChainEvidence> signer_chains;
    std::vector<std::size_t> archive_timestamp_revisions;
    bool archive_covers_current_file = false;
    std::vector<std::string> diagnostics;
};

struct PdfDocMdpTemplateInstance {
    std::string name;
    PdfObjectRef template_page;
    PdfObjectRef created_page;
};

struct PdfDocMdpRevision {
    std::size_t revision = 0; // Zero-based index in the report's revision vector.
    PdfDocMdpStatus status = PdfDocMdpStatus::indeterminate;
    std::vector<PdfObjectRef> objects;
    std::vector<std::string> diagnostics;
    std::vector<PdfDocMdpTemplateInstance> template_instances;
};

struct PdfFieldMdpPolicy {
    PdfFieldMdpAction action = PdfFieldMdpAction::all;
    PdfFieldMdpSource source = PdfFieldMdpSource::transform;
    std::vector<std::string> fields;
};

struct PdfFieldMdpChange {
    std::string field_name;
    PdfFieldMdpChangeKind kind = PdfFieldMdpChangeKind::modified;
    std::optional<PdfObjectRef> before;
    std::optional<PdfObjectRef> after;
};

struct PdfFieldMdpRevision {
    std::size_t revision = 0; // Zero-based index in the report's revision vector.
    PdfFieldMdpStatus status = PdfFieldMdpStatus::indeterminate;
    std::vector<PdfFieldMdpChange> changes;
    std::vector<std::string> diagnostics;
};

struct PdfSigningCertificate {
    std::string subject;
    std::string issuer;
    std::string serial_hex;
    std::string sha256;
    std::string digest_algorithm;
    bool legacy_digest = false;
    std::optional<std::chrono::sys_seconds> not_before;
    std::optional<std::chrono::sys_seconds> not_after;
    std::optional<bool> signing_key_usage;
    PdfCertificateValidity validity = PdfCertificateValidity::unavailable;
    PdfCertificateTrust trust = PdfCertificateTrust::not_checked;
    PdfCertificateRevocation revocation = PdfCertificateRevocation::not_checked;
    std::string trust_detail;
    std::string revocation_detail;
    EidasQualification eidas; // Timestamp entries describe the TSA certificate's service qualification.
};

struct PdfTimestampValidation {
    PdfTimestampKind kind = PdfTimestampKind::document;
    std::optional<std::size_t> signer_index; // Index in the parent CMS SignerInfos sequence.
    PdfSignatureIntegrity integrity = PdfSignatureIntegrity::unavailable;
    std::optional<std::chrono::sys_seconds> generation_time;
    std::string generalized_time; // Signed ASN.1 value, including any fractional seconds.
    std::string policy_oid;
    std::string serial_hex;
    std::string imprint_algorithm;
    std::optional<PdfSigningCertificate> certificate;
    std::vector<std::string> diagnostics;
    std::optional<PdfPadesChainEvidence> historical_chain;
    bool historical_time_trusted = false;
    std::optional<std::size_t> dss_evidence; // Index in PdfSignatureReport::dss_evidence for VRI/TS.
};

struct PdfSignatureValidation {
    PdfObjectRef object;
    std::optional<std::uint64_t> dictionary_offset;
    std::string field_name;
    std::string subfilter;
    std::vector<std::uint64_t> byte_range;
    bool present_in_latest_xref = false;
    bool referenced_by_latest_field = false;
    PdfSignatureIntegrity integrity = PdfSignatureIntegrity::unavailable;
    PdfSignatureCoverage coverage = PdfSignatureCoverage::unconfirmed;
    std::optional<std::size_t> signed_revision; // Zero-based index in the report's revision vector.
    std::optional<std::uint64_t> signed_byte_end;
    std::uint64_t bytes_after_signature = 0;
    std::vector<std::size_t> subsequent_revisions;
    std::optional<int> declared_doc_mdp_permission;
    std::vector<PdfSigningCertificate> signers;
    std::vector<std::string> diagnostics;
    PdfDocMdpStatus doc_mdp_status = PdfDocMdpStatus::not_applicable;
    std::vector<PdfDocMdpRevision> doc_mdp_revisions;
    std::vector<PdfTimestampValidation> timestamps;
    PdfFieldMdpStatus field_mdp_status = PdfFieldMdpStatus::not_applicable;
    std::optional<PdfFieldMdpPolicy> field_mdp_policy;
    std::vector<PdfFieldMdpRevision> field_mdp_revisions;
    PdfPadesLongTermValidation pades;
    std::optional<std::string> vri_key;
};

struct PdfSignatureOptions {
    PdfOptions pdf;
    std::vector<std::filesystem::path> trusted_pem_files;
    std::vector<std::filesystem::path> intermediate_pem_files;
    std::vector<std::filesystem::path> crl_pem_files;
    bool use_openssl_default_trust_paths = false;
    std::optional<std::chrono::sys_seconds> validation_time;
    std::size_t max_signatures = 128;
    std::size_t max_cms_bytes = 8 * 1024 * 1024;
    std::size_t max_signed_bytes = 128 * 1024 * 1024;
    std::size_t max_doc_mdp_nodes = 250'000; // Per pair of revisions.
    std::size_t max_timestamps_per_signature = 16; // CMS signature-value and VRI/TS timestamps.
    std::size_t max_dss_entries = 256;
    std::size_t max_dss_stream_bytes = 8 * 1024 * 1024;
    std::size_t max_dss_decoded_bytes = 64 * 1024 * 1024; // Shared across revisions.
    std::size_t max_pades_path_checks = 1024;
    std::chrono::seconds ocsp_max_age_without_next_update = std::chrono::hours(24);
    std::shared_ptr<const EidasTrustStore> eidas_trust;
};

struct PdfSignatureReport {
    std::string sha256;
    std::string openssl_version;
    std::chrono::sys_seconds validation_time;
    bool revision_history_complete = false;
    bool signature_inventory_complete = true;
    std::vector<PdfRevision> revisions;
    std::vector<PdfSignatureValidation> signatures;
    std::vector<std::string> warnings;
    bool dss_inventory_complete = true;
    std::vector<std::size_t> dss_revisions;
    std::vector<PdfDssEvidence> dss_evidence;
    std::optional<EidasListEvidence> eidas_lotl;
    std::vector<EidasListEvidence> eidas_national_lists;
    std::optional<std::chrono::sys_seconds> eidas_lists_as_of;
};

// Trust anchors come from configured local sources. DSS artifacts are read offline.
[[nodiscard]] CYDOCLAB_SIGNATURES_EXPORT PdfSignatureReport validate_pdf_signatures(
    const Document& document, const PdfSignatureOptions& options = {});

// Views: 0 signatures (`item` is a signature index), 1 DSS evidence, 2 diagnostics.
[[nodiscard]] CYDOCLAB_SIGNATURES_EXPORT std::vector<Finding> signature_findings(const PdfSignatureReport& report);

} // namespace cydoclab

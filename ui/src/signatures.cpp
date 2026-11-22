#include "panel_detail.hpp"

#include <cstdio>

namespace cydoclab::ui {
using namespace detail;
namespace {

std::string utc(std::chrono::sys_seconds value) {
    using namespace std::chrono;
    if (value == sys_seconds::max() || value == sys_seconds::min()) return {};
    const auto day = floor<days>(value);
    const year_month_day calendar{day};
    const hh_mm_ss clock{value - day};
    char result[48];
    std::snprintf(result, sizeof(result), "%04d-%02u-%02u %02lld:%02lld:%02lld UTC",
        static_cast<int>(calendar.year()), static_cast<unsigned>(calendar.month()), static_cast<unsigned>(calendar.day()),
        static_cast<long long>(clock.hours().count()), static_cast<long long>(clock.minutes().count()),
        static_cast<long long>(clock.seconds().count()));
    return result;
}

const char* integrity(PdfSignatureIntegrity value) {
    return name(value, {"Verified", "Invalid", "Unsupported", "Unavailable"});
}

const char* revocation(PdfCertificateRevocation value) {
    return name(value, {"Not checked", "Good", "Revoked", "Indeterminate"});
}

const char* pades_status(PdfPadesEvidenceStatus value) {
    return name(value, {"Unavailable", "Verified", "Invalid", "Indeterminate"});
}

void qualification(const EidasQualification& result) {
    cyui::ScopedID scope("qualification");
    if (result.status == EidasQualificationStatus::not_checked || !section("eIDAS qualification")) return;
    if (cyui::beginProperties("##qualification")) {
        field("Status", tr(name(result.status, {"Not checked", "Qualified", "Not qualified", "Indeterminate"})));
        if (result.reference_time) field("Reference time", utc(*result.reference_time));
        cyui::endProperties();
    }
    for (std::size_t i = 0; i < result.services.size(); ++i) {
        const auto& service = result.services[i];
        cyui::ScopedID id(static_cast<int>(i));
        if (cyui::beginProperties("##service")) {
            field("Territory", service.territory);
            field("Provider", service.provider_name);
            field("Service", service.service_name);
            field("Service status", service.service_status);
            number("List sequence", service.list_sequence);
            field("SHA-256", service.service_certificate_sha256);
            cyui::endProperties();
        }
    }
    diagnostics(result.diagnostics);
    cyui::endSection();
}

void certificate(const PdfSigningCertificate& cert) {
    if (cyui::beginProperties("##certificate")) {
        field("Subject", cert.subject);
        field("Issuer", cert.issuer);
        field("Serial number", cert.serial_hex);
        field("SHA-256", cert.sha256);
        field("Digest algorithm", cert.digest_algorithm);
        if (cert.not_before) field("Not before", utc(*cert.not_before));
        if (cert.not_after) field("Not after", utc(*cert.not_after));
        field("Validity", tr(name(cert.validity, {"Valid", "Expired", "Not yet valid", "Unavailable"})));
        field("Trust", tr(name(cert.trust, {"Not checked", "Trusted", "Untrusted", "Indeterminate"})));
        field("Revocation", tr(revocation(cert.revocation)));
        field("Trust detail", cert.trust_detail);
        field("Revocation detail", cert.revocation_detail);
        cyui::endProperties();
    }
    if (cert.legacy_digest) notice("The signature uses a legacy digest.");
    qualification(cert.eidas);
}

void timestamps(const std::vector<PdfTimestampValidation>& entries) {
    cyui::ScopedID scope("timestamps");
    if (entries.empty() || !section("Timestamps")) return;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        cyui::ScopedID id(static_cast<int>(i));
        const auto title = indexed("Timestamp", i) + "###timestamp";
        if (!cyui::beginSection(title.c_str(), i == 0)) continue;
        if (cyui::beginProperties("##timestamp")) {
            field("Kind", tr(name(entry.kind, {"Document timestamp", "Signature timestamp", "VRI timestamp"})));
            field("Integrity", tr(integrity(entry.integrity)));
            field("Generation time", entry.generalized_time);
            field("Policy OID", entry.policy_oid);
            field("Imprint algorithm", entry.imprint_algorithm);
            flag("Historically trusted time", entry.historical_time_trusted);
            cyui::endProperties();
        }
        if (entry.certificate) certificate(*entry.certificate);
        diagnostics(entry.diagnostics);
        cyui::endSection();
    }
    cyui::endSection();
}

void permissions(const PdfSignatureValidation& sig) {
    if (sig.doc_mdp_revisions.empty() && sig.field_mdp_revisions.empty()) return;
    if (!section("Changes after signing")) return;
    for (const auto& revision : sig.doc_mdp_revisions) {
        cyui::ScopedID group("docmdp");
        cyui::ScopedID id(static_cast<int>(revision.revision));
        const auto title = indexed("DocMDP revision", revision.revision) + "###docmdp";
        if (!cyui::beginSection(title.c_str())) continue;
        if (cyui::beginProperties("##docmdp")) {
            field("Status", tr(name(revision.status, {"Not applicable", "Allowed", "Forbidden", "Indeterminate"})));
            for (const auto object : revision.objects) field("Object", object_ref(object));
            for (const auto& page : revision.template_instances) {
                field("Page template", page.name);
                field("Template page", object_ref(page.template_page));
                field("Created page", object_ref(page.created_page));
            }
            cyui::endProperties();
        }
        diagnostics(revision.diagnostics);
        cyui::endSection();
    }
    for (const auto& revision : sig.field_mdp_revisions) {
        cyui::ScopedID group("fieldmdp");
        cyui::ScopedID id(static_cast<int>(revision.revision));
        const auto title = indexed("FieldMDP revision", revision.revision) + "###fieldmdp";
        if (!cyui::beginSection(title.c_str())) continue;
        text(tr(name(revision.status, {"Not applicable", "Allowed", "Forbidden", "Indeterminate"})));
        if (!revision.changes.empty() && table("##field-changes", {"Field", "Change", "Before", "After"})) {
            for (const auto& change : revision.changes) {
                ImGui::TableNextRow();
                cell(change.field_name);
                cell(tr(name(change.kind, {"Added", "Removed", "Replaced", "Modified"})));
                cell(change.before ? object_ref(*change.before) : "");
                cell(change.after ? object_ref(*change.after) : "");
            }
            ImGui::EndTable();
        }
        diagnostics(revision.diagnostics);
        cyui::endSection();
    }
    cyui::endSection();
}

void pades(const PdfPadesLongTermValidation& result) {
    cyui::ScopedID validation("pades");
    if (!section("Long-term validation")) return;
    if (cyui::beginProperties("##pades")) {
        field("PAdES LT", tr(pades_status(result.lt)));
        field("PAdES LTA", tr(pades_status(result.lta)));
        flag("Archive covers current PDF", result.archive_covers_current_file);
        cyui::endProperties();
    }
    for (std::size_t i = 0; i < result.signer_chains.size(); ++i) {
        const auto& chain = result.signer_chains[i];
        cyui::ScopedID scope(static_cast<int>(i));
        const auto title = indexed("Certificate chain", i) + "###chain";
        if (!cyui::beginSection(title.c_str())) continue;
        if (cyui::beginProperties("##chain")) {
            field("Status", tr(pades_status(chain.status)));
            if (chain.reference_time) field("Reference time", utc(*chain.reference_time));
            if (chain.valid_until) field("Valid until", utc(*chain.valid_until));
            cyui::endProperties();
        }
        if (table("##chain-certificates", {"Subject", "SHA-256", "Trust anchor", "Revocation", "DSS entries"})) {
            for (const auto& cert : chain.chain) {
                ImGui::TableNextRow();
                cell(cert.subject);
                cell(cert.sha256);
                cell(tr(cert.trust_anchor ? "Yes" : "No"));
                cell(tr(revocation(cert.revocation)));
                std::string ids;
                for (const auto index : cert.revocation_evidence) {
                    if (!ids.empty()) ids += ", ";
                    ids += std::to_string(index + 1);
                }
                cell(ids);
            }
            ImGui::EndTable();
        }
        diagnostics(chain.diagnostics);
        cyui::endSection();
    }
    diagnostics(result.diagnostics);
    cyui::endSection();
}

void signature_entries(const PdfSignatureReport& report) {
    if (report.signatures.empty()) empty("No signatures reported", "Review the signature inventory and diagnostics.");
    for (std::size_t i = 0; i < report.signatures.size(); ++i) {
        const auto& sig = report.signatures[i];
        cyui::ScopedID scope(static_cast<int>(i));
        const auto title = indexed("Signature", i) + " · " + object_ref(sig.object) + "###signature";
        if (!cyui::beginSection(title.c_str(), i == 0)) continue;
        if (cyui::beginProperties("##signature")) {
            field("Field", sig.field_name);
            field("Subfilter", sig.subfilter);
            field("Integrity", tr(integrity(sig.integrity)));
            field("Signed coverage", tr(name(sig.coverage, {"Whole file", "Signed revision", "Unconfirmed", "Invalid byte range"})));
            if (sig.signed_revision) number("Signed revision", *sig.signed_revision + 1);
            number("Bytes after signing", sig.bytes_after_signature);
            if (sig.declared_doc_mdp_permission) number("DocMDP permission", *sig.declared_doc_mdp_permission);
            field("DocMDP", tr(name(sig.doc_mdp_status, {"Not applicable", "Allowed", "Forbidden", "Indeterminate"})));
            field("FieldMDP", tr(name(sig.field_mdp_status, {"Not applicable", "Allowed", "Forbidden", "Indeterminate"})));
            field("PAdES LT", tr(pades_status(sig.pades.lt)));
            field("PAdES LTA", tr(pades_status(sig.pades.lta)));
            cyui::endProperties();
        }
        for (std::size_t signer = 0; signer < sig.signers.size(); ++signer) {
            cyui::ScopedID id(static_cast<int>(signer));
            const auto caption = indexed("Signer", signer) + "###signer";
            if (!cyui::beginSection(caption.c_str(), signer == 0)) continue;
            certificate(sig.signers[signer]);
            cyui::endSection();
        }
        permissions(sig);
        timestamps(sig.timestamps);
        pades(sig.pades);
        diagnostics(sig.diagnostics);
        cyui::endSection();
    }
}

void dss_entries(const PdfSignatureReport& report) {
    if (!report.dss_inventory_complete) notice("The DSS inventory is incomplete.");
    if (report.dss_evidence.empty()) empty("No DSS evidence reported", "Review the signature inventory and diagnostics.");
    for (std::size_t i = 0; i < report.dss_evidence.size(); ++i) {
        const auto& proof = report.dss_evidence[i];
        cyui::ScopedID scope(static_cast<int>(i));
        const auto title = indexed("DSS entry", i) + " · " +
            tr(name(proof.kind, {"Certificate", "CRL", "OCSP", "VRI timestamp"})) + "###dss";
        if (!cyui::beginSection(title.c_str(), i == 0)) continue;
        if (cyui::beginProperties("##evidence")) {
            field("Object", object_ref(proof.object));
            field("Status", tr(name(proof.status, {"Decoded", "Malformed", "Unsupported", "Limit exceeded"})));
            number("Bytes", proof.decoded_bytes);
            field("SHA-256", proof.sha256);
            flag("Present in latest revision", proof.present_in_latest);
            for (const auto& key : proof.vri_keys) field("VRI key", key);
            field("Diagnostic", proof.diagnostic);
            cyui::endProperties();
        }
        cyui::endSection();
    }
}

#ifdef CYDOCLAB_EIDAS_ENABLED
void trusted_list(const EidasListEvidence& list) {
    if (!cyui::beginProperties("##trusted-list")) return;
    field("Territory", list.territory);
    field("Location", list.location);
    number("List sequence", list.sequence);
    field("Issued", utc(list.issued));
    field("Next update", utc(list.next_update));
    if (list.historical_through) field("Historical coverage through", utc(*list.historical_through));
    field("SHA-256", list.sha256);
    field("Signer SHA-256", list.signer_sha256);
    cyui::endProperties();
}

void trusted_list_section(const char* caption, const EidasListEvidence& list, bool expanded = false) {
    cyui::ScopedID scope(caption);
    if (section(caption, expanded)) {
        trusted_list(list);
        cyui::endSection();
    }
}
#endif

#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
const char* archive_status(EidasArchiveStatus value) {
    return name(value, {"Not checked", "Verified", "Invalid", "Indeterminate"});
}

void archive_status_field(const char* caption, EidasArchiveStatus value) {
    cyui::property(tr(caption).c_str());
    const auto tone = value == EidasArchiveStatus::verified ? cyui::Tone::success :
        value == EidasArchiveStatus::invalid ? cyui::Tone::error :
        value == EidasArchiveStatus::indeterminate ? cyui::Tone::warning : cyui::Tone::neutral;
    status_badge(archive_status(value), tone);
}

void archive_timestamp(const EidasArchiveTimestamp& stamp) {
    if (cyui::beginProperties("##archive-timestamp")) {
        field("Token", stamp.token);
        field("Manifest", stamp.manifest);
        field("Generation time", stamp.generalized_time);
        archive_status_field("Integrity", stamp.integrity);
        archive_status_field("Authority", stamp.authority);
        field("Revocation", tr(name(stamp.revocation, {"Not checked", "Good", "Revoked", "Indeterminate"})));
        field("Signer SHA-256", stamp.signer_sha256);
        for (const auto& entry : stamp.covered_entries) field("Covered entry", entry);
        cyui::endProperties();
    }
    qualification(stamp.qualification);
    if (!stamp.recovered_revocation_evidence.empty() && section("Recovered revocation evidence", true)) {
        for (std::size_t i = 0; i < stamp.recovered_revocation_evidence.size(); ++i) {
            cyui::ScopedID id(static_cast<int>(i));
            const auto& proof = stamp.recovered_revocation_evidence[i];
            const auto caption = indexed(name(proof.kind, {"CRL", "OCSP"}), i) + "###proof";
            if (!cyui::beginSection(caption.c_str(), i == 0)) continue;
            if (cyui::beginProperties("##proof")) {
                field("Source", tr(name(proof.source, {"Cache", "Historical provider", "Certificate endpoint"})));
                field("SHA-256", proof.sha256);
                field("Certificate SHA-256", proof.certificate_sha256);
                field("Issuer SHA-256", proof.issuer_sha256);
                cyui::endProperties();
            }
            cyui::endSection();
        }
        cyui::endSection();
    }
    diagnostics(stamp.diagnostics);
}
#endif

} // namespace

void draw_signatures(const char* id, const PdfSignatureReport& report) {
    cyui::ScopedID scope(id);
    cyui::heading(tr("PDF signatures").c_str(), 2);
    if (!report.revision_history_complete) notice("The revision history is incomplete.");
    if (!report.signature_inventory_complete) notice("The signature inventory is incomplete.");
    if (cyui::beginProperties("##signature-summary")) {
        field("Validation time", utc(report.validation_time));
        field("SHA-256", report.sha256);
        number("Signatures", report.signatures.size());
        number("DSS entries", report.dss_evidence.size());
        cyui::endProperties();
    }
    diagnostics(report.warnings);
    if (ImGui::BeginTabBar("##signature-tabs")) {
        if (ImGui::BeginTabItem(label("Signatures").c_str())) {
            signature_entries(report);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(label("DSS evidence").c_str())) {
            dss_entries(report);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

#ifdef CYDOCLAB_EIDAS_ENABLED
void draw_trusted_lists(const char* id, const EidasTrustStore& store) {
    cyui::ScopedID scope(id);
    cyui::heading(tr("eIDAS trust lists").c_str(), 2);
    if (cyui::beginProperties("##lists-summary")) {
        field("Validation time", utc(store.lists_as_of()));
        number("National lists", store.lists().size());
        cyui::endProperties();
    }
    trusted_list_section("EU LOTL", store.lotl(), true);
    const auto lists = store.lists();
    for (std::size_t i = 0; i < lists.size(); ++i) {
        cyui::ScopedID list_id(static_cast<int>(i));
        const auto title = lists[i].territory + "###national-list";
        if (!cyui::beginSection(title.c_str())) continue;
        trusted_list(lists[i]);
        cyui::endSection();
    }
}
#endif

#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
void draw_archive(const char* id, const EidasArchiveReport& report) {
    cyui::ScopedID scope(id);
    cyui::heading(tr("ASiC-E archive").c_str(), 2);
    if (cyui::beginProperties("##archive-summary")) {
        archive_status_field("Provenance", report.status);
        archive_status_field("Revocation", report.revocation_status);
        field("SHA-256", report.archive_sha256);
        field("Original XML entry", report.original_entry);
        flag("Historical trust available", report.historical_trust.has_value());
        cyui::endProperties();
    }
    trusted_list_section("National TSL", report.original_tsl);
    trusted_list_section("Preceding LOTL", report.preceding_lotl);
    trusted_list_section("Following LOTL", report.following_lotl);
    if (report.timestamps.empty()) empty("No timestamps reported", "The report contains no timestamp entries.");
    for (std::size_t i = 0; i < report.timestamps.size(); ++i) {
        cyui::ScopedID stamp_id(static_cast<int>(i));
        const auto title = indexed("Timestamp", i) + "###archive-stamp";
        if (!cyui::beginSection(title.c_str(), i == 0)) continue;
        archive_timestamp(report.timestamps[i]);
        cyui::endSection();
    }
}
#endif

} // namespace cydoclab::ui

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

cyui::Tone integrity_tone(PdfSignatureIntegrity value) {
    switch (value) {
    case PdfSignatureIntegrity::verified: return cyui::Tone::success;
    case PdfSignatureIntegrity::invalid: return cyui::Tone::error;
    default: return cyui::Tone::warning;
    }
}

const char* revocation(PdfCertificateRevocation value) {
    return name(value, {"Not checked", "Good", "Revoked", "Indeterminate"});
}

cyui::Tone revocation_tone(PdfCertificateRevocation value) {
    switch (value) {
    case PdfCertificateRevocation::good: return cyui::Tone::success;
    case PdfCertificateRevocation::revoked: return cyui::Tone::error;
    case PdfCertificateRevocation::indeterminate: return cyui::Tone::warning;
    default: return cyui::Tone::neutral;
    }
}

const char* pades_status(PdfPadesEvidenceStatus value) {
    return name(value, {"Unavailable", "Verified", "Invalid", "Indeterminate"});
}

cyui::Tone pades_tone(PdfPadesEvidenceStatus value) {
    switch (value) {
    case PdfPadesEvidenceStatus::verified: return cyui::Tone::success;
    case PdfPadesEvidenceStatus::invalid: return cyui::Tone::error;
    case PdfPadesEvidenceStatus::indeterminate: return cyui::Tone::warning;
    default: return cyui::Tone::neutral;
    }
}

const char* mdp_status(PdfDocMdpStatus value) {
    return name(value, {"Not applicable", "Allowed", "Forbidden", "Indeterminate"});
}

template <typename Status>
cyui::Tone mdp_tone(Status value) {
    switch (static_cast<int>(value)) {
    case 1: return cyui::Tone::success;
    case 2: return cyui::Tone::error;
    case 3: return cyui::Tone::warning;
    default: return cyui::Tone::neutral;
    }
}

const char* coverage(PdfSignatureCoverage value) {
    return name(value, {"Whole file", "Signed revision", "Unconfirmed", "Invalid byte range"});
}

cyui::Tone coverage_tone(PdfSignatureCoverage value) {
    switch (value) {
    case PdfSignatureCoverage::whole_file: return cyui::Tone::success;
    case PdfSignatureCoverage::signed_revision: return cyui::Tone::info;
    case PdfSignatureCoverage::invalid_byte_range: return cyui::Tone::error;
    default: return cyui::Tone::warning;
    }
}

cyui::Tone trust_tone(PdfCertificateTrust value) {
    switch (value) {
    case PdfCertificateTrust::trusted: return cyui::Tone::success;
    case PdfCertificateTrust::untrusted: return cyui::Tone::error;
    case PdfCertificateTrust::indeterminate: return cyui::Tone::warning;
    default: return cyui::Tone::neutral;
    }
}

cyui::Tone validity_tone(PdfCertificateValidity value) {
    return value == PdfCertificateValidity::valid ? cyui::Tone::success :
        value == PdfCertificateValidity::unavailable ? cyui::Tone::neutral : cyui::Tone::error;
}

// The overall reading of one signature, worst condition first.
std::pair<cyui::Tone, std::string> verdict(const PdfSignatureValidation& sig) {
    if (sig.integrity == PdfSignatureIntegrity::invalid) {
        return {cyui::Tone::error, tr("The signature does not match the signed bytes. The signed content was altered or the signature is damaged.")};
    }
    if (sig.coverage == PdfSignatureCoverage::invalid_byte_range) {
        return {cyui::Tone::error, tr("The declared byte range is invalid. The signature does not describe the signed content reliably.")};
    }
    if (sig.integrity != PdfSignatureIntegrity::verified) {
        return {cyui::Tone::warning, tr("The cryptographic integrity of this signature could not be verified.")};
    }
    if (sig.doc_mdp_status == PdfDocMdpStatus::forbidden || sig.field_mdp_status == PdfFieldMdpStatus::forbidden) {
        return {cyui::Tone::error, tr("The document was changed after signing in a way that the signature permissions forbid.")};
    }
    for (const auto& signer : sig.signers) {
        if (signer.revocation == PdfCertificateRevocation::revoked) {
            return {cyui::Tone::error, tr("The signature is intact, but the signing certificate is revoked.")};
        }
    }
    if (sig.coverage == PdfSignatureCoverage::whole_file) {
        return {cyui::Tone::success, tr("The signature is intact and covers the whole file.")};
    }
    if (sig.bytes_after_signature > 0) {
        const auto tone = sig.doc_mdp_status == PdfDocMdpStatus::indeterminate ||
            sig.field_mdp_status == PdfFieldMdpStatus::indeterminate ? cyui::Tone::warning : cyui::Tone::info;
        return {tone, format(tr("The signature is intact. {} bytes were appended after signing. Review the changes after signing."),
                             {std::to_string(sig.bytes_after_signature)})};
    }
    return {cyui::Tone::warning, tr("The signature is intact, but its coverage of the file could not be confirmed.")};
}

void qualification(const EidasQualification& result) {
    const cyui::ScopedID scope("qualification");
    if (result.status == EidasQualificationStatus::not_checked || !section("eIDAS qualification")) return;
    if (cyui::beginProperties("##qualification", 150)) {
        const auto status = result.status;
        status_field("Status", name(status, {"Not checked", "Qualified", "Not qualified", "Indeterminate"}),
            status == EidasQualificationStatus::qualified ? cyui::Tone::success :
            status == EidasQualificationStatus::not_qualified ? cyui::Tone::error : cyui::Tone::warning);
        if (result.reference_time) field("Reference time", utc(*result.reference_time));
        cyui::endProperties();
    }
    for (std::size_t i = 0; i < result.services.size(); ++i) {
        const auto& service = result.services[i];
        const cyui::ScopedID id(static_cast<int>(i));
        cyui::divider(4);
        if (cyui::beginProperties("##service", 150)) {
            field("Territory", service.territory);
            field("Provider", service.provider_name);
            field("Service", service.service_name);
            field("Service status", service.service_status);
            number("List sequence", service.list_sequence);
            hash_field("SHA-256", service.service_certificate_sha256);
            cyui::endProperties();
        }
    }
    diagnostics(result.diagnostics);
    cyui::endSection();
}

void certificate(const PdfSigningCertificate& cert) {
    if (cyui::beginProperties("##certificate", 150)) {
        field("Subject", cert.subject);
        field("Issuer", cert.issuer);
        status_field("Validity", name(cert.validity, {"Valid", "Expired", "Not yet valid", "Unavailable"}), validity_tone(cert.validity));
        status_field("Trust", name(cert.trust, {"Not checked", "Trusted", "Untrusted", "Indeterminate"}), trust_tone(cert.trust));
        status_field("Revocation", revocation(cert.revocation), revocation_tone(cert.revocation));
        if (cert.not_before) field("Not before", utc(*cert.not_before));
        if (cert.not_after) field("Not after", utc(*cert.not_after));
        field("Digest algorithm", cert.digest_algorithm);
        hash_field("Serial number", cert.serial_hex);
        hash_field("SHA-256", cert.sha256);
        field("Trust detail", cert.trust_detail);
        field("Revocation detail", cert.revocation_detail);
        cyui::endProperties();
    }
    if (cert.trust == PdfCertificateTrust::not_checked) {
        cyui::callout(cyui::Tone::info, tr("Trust was not checked. Provide PEM trust anchors to validate the certificate chain.").c_str());
    }
    if (cert.legacy_digest) notice("The signature uses a legacy digest.");
    qualification(cert.eidas);
}

void timestamps(const std::vector<PdfTimestampValidation>& entries) {
    const cyui::ScopedID scope("timestamps");
    if (entries.empty()) return;
    if (!cyui::beginSection(counted("Timestamps", entries.size()).c_str(), true)) return;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        const cyui::ScopedID id(static_cast<int>(i));
        const auto title = indexed("Timestamp", i) + " · " + tr(integrity(entry.integrity)) + "###timestamp";
        if (!cyui::beginSection(title.c_str(), i == 0)) continue;
        if (cyui::beginProperties("##timestamp", 150)) {
            field("Kind", tr(name(entry.kind, {"Document timestamp", "Signature timestamp", "VRI timestamp"})));
            status_field("Integrity", integrity(entry.integrity), integrity_tone(entry.integrity));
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
    if (!section("Changes after signing", true)) return;
    for (const auto& revision : sig.doc_mdp_revisions) {
        const cyui::ScopedID group("docmdp");
        const cyui::ScopedID id(static_cast<int>(revision.revision));
        const auto title = indexed("Revision", revision.revision) + " · DocMDP · " + tr(mdp_status(revision.status)) + "###docmdp";
        if (!cyui::beginSection(title.c_str(), revision.status != PdfDocMdpStatus::allowed)) continue;
        if (cyui::beginProperties("##docmdp", 150)) {
            status_field("Status", mdp_status(revision.status), mdp_tone(revision.status));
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
        const cyui::ScopedID group("fieldmdp");
        const cyui::ScopedID id(static_cast<int>(revision.revision));
        const auto title = indexed("Revision", revision.revision) + " · FieldMDP · " +
            tr(name(revision.status, {"Not applicable", "Allowed", "Forbidden", "Indeterminate"})) + "###fieldmdp";
        if (!cyui::beginSection(title.c_str(), revision.status != PdfFieldMdpStatus::allowed)) continue;
        if (!revision.changes.empty() && inline_table("##field-changes", {"Field", "Change", "Before", "After"})) {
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
    const cyui::ScopedID validation("pades");
    if (!section("Long-term validation")) return;
    if (cyui::beginProperties("##pades", 150)) {
        status_field("PAdES LT", pades_status(result.lt), pades_tone(result.lt));
        status_field("PAdES LTA", pades_status(result.lta), pades_tone(result.lta));
        flag("Archive covers current PDF", result.archive_covers_current_file);
        cyui::endProperties();
    }
    for (std::size_t i = 0; i < result.signer_chains.size(); ++i) {
        const auto& chain = result.signer_chains[i];
        const cyui::ScopedID scope(static_cast<int>(i));
        const auto title = indexed("Certificate chain", i) + "###chain";
        if (!cyui::beginSection(title.c_str())) continue;
        if (cyui::beginProperties("##chain", 150)) {
            status_field("Status", pades_status(chain.status), pades_tone(chain.status));
            if (chain.reference_time) field("Reference time", utc(*chain.reference_time));
            if (chain.valid_until) field("Valid until", utc(*chain.valid_until));
            cyui::endProperties();
        }
        if (inline_table("##chain-certificates", {"Subject", "Trust anchor", "Revocation", "DSS entries"})) {
            for (const auto& cert : chain.chain) {
                ImGui::TableNextRow();
                cell(cert.subject);
                if (ImGui::IsItemHovered()) cyui::tooltip(cert.sha256.c_str());
                cell(tr(cert.trust_anchor ? "Yes" : "No"));
                ImGui::TableNextColumn();
                status_badge(revocation(cert.revocation), revocation_tone(cert.revocation));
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

void signature_detail(const PdfSignatureValidation& sig, std::size_t index) {
    cyui::heading((indexed("Signature", index) + (sig.field_name.empty() ? "" : " · " + sig.field_name)).c_str(), 3);
    const auto [tone, message] = verdict(sig);
    cyui::callout(tone, message.c_str());
    if (cyui::beginProperties("##signature", 150)) {
        status_field("Integrity", integrity(sig.integrity), integrity_tone(sig.integrity));
        status_field("Signed coverage", coverage(sig.coverage), coverage_tone(sig.coverage));
        if (sig.signed_revision) number("Signed revision", *sig.signed_revision + 1);
        field("Bytes after signing", std::to_string(sig.bytes_after_signature));
        if (!sig.byte_range.empty()) {
            std::string range;
            for (const auto value : sig.byte_range) range += (range.empty() ? "" : " ") + std::to_string(value);
            field("Byte range", "[" + range + "]");
        }
        field("Object", object_ref(sig.object));
        field("Subfilter", sig.subfilter);
        if (sig.declared_doc_mdp_permission) number("DocMDP permission", *sig.declared_doc_mdp_permission);
        status_field("DocMDP", mdp_status(sig.doc_mdp_status), mdp_tone(sig.doc_mdp_status));
        status_field("FieldMDP", name(sig.field_mdp_status, {"Not applicable", "Allowed", "Forbidden", "Indeterminate"}),
            mdp_tone(sig.field_mdp_status));
        status_field("PAdES LT", pades_status(sig.pades.lt), pades_tone(sig.pades.lt));
        status_field("PAdES LTA", pades_status(sig.pades.lta), pades_tone(sig.pades.lta));
        cyui::endProperties();
    }
    for (std::size_t signer = 0; signer < sig.signers.size(); ++signer) {
        const cyui::ScopedID id(static_cast<int>(signer));
        const auto& cert = sig.signers[signer];
        const auto caption = indexed("Signer", signer) + (cert.subject.empty() ? "" : " · " + cert.subject) + "###signer";
        if (!cyui::beginSection(caption.c_str(), signer == 0)) continue;
        certificate(cert);
        cyui::endSection();
    }
    permissions(sig);
    timestamps(sig.timestamps);
    pades(sig.pades);
    diagnostics(sig.diagnostics);
}

void signature_entries(const PdfSignatureReport& report, SignaturePanelState& state) {
    if (report.signatures.empty()) {
        empty("No signatures reported", "The document contains no signature dictionary that could be validated.");
        return;
    }
    if (!state.selected_signature || *state.selected_signature >= report.signatures.size()) state.selected_signature = 0;
    split("##signatures", 0.34f, [&] {
        for (std::size_t i = 0; i < report.signatures.size(); ++i) {
            const auto& sig = report.signatures[i];
            const cyui::ScopedID id(static_cast<int>(i));
            const auto tone = verdict(sig).first;
            const auto title = indexed("Signature", i) + (sig.field_name.empty() ? "" : " · " + sig.field_name);
            if (row(title, tr(integrity(sig.integrity)), tone_colour(tone), state.selected_signature == i)) {
                state.selected_signature = i;
            }
            if (ImGui::IsItemHovered() && !sig.signers.empty()) cyui::tooltip(sig.signers.front().subject.c_str());
        }
    }, [&] { signature_detail(report.signatures[*state.selected_signature], *state.selected_signature); });
}

void dss_entries(const PdfSignatureReport& report, SignaturePanelState& state) {
    if (!report.dss_inventory_complete) notice("The DSS inventory is incomplete.");
    if (report.dss_evidence.empty()) {
        empty("No DSS evidence reported", "The document has no Document Security Store with validation material.");
        return;
    }
    if (!state.selected_evidence || *state.selected_evidence >= report.dss_evidence.size()) state.selected_evidence = 0;
    split("##dss", 0.4f, [&] {
        for (std::size_t i = 0; i < report.dss_evidence.size(); ++i) {
            const auto& proof = report.dss_evidence[i];
            const cyui::ScopedID id(static_cast<int>(i));
            const auto dot = proof.status == PdfDssEvidenceStatus::decoded ? cyui::palette().success : cyui::palette().warning;
            if (row(indexed("DSS entry", i) + " · " + tr(name(proof.kind, {"Certificate", "CRL", "OCSP", "VRI timestamp"})),
                    object_ref(proof.object), dot, state.selected_evidence == i)) {
                state.selected_evidence = i;
            }
        }
    }, [&] {
        const auto& proof = report.dss_evidence[*state.selected_evidence];
        cyui::heading(indexed("DSS entry", *state.selected_evidence).c_str(), 3);
        if (cyui::beginProperties("##evidence", 150)) {
            field("Kind", tr(name(proof.kind, {"Certificate", "CRL", "OCSP", "VRI timestamp"})));
            field("Object", object_ref(proof.object));
            status_field("Status", name(proof.status, {"Decoded", "Malformed", "Unsupported", "Limit exceeded"}),
                proof.status == PdfDssEvidenceStatus::decoded ? cyui::Tone::success : cyui::Tone::warning);
            field("Size", size_text(proof.decoded_bytes));
            hash_field("SHA-256", proof.sha256);
            flag("Present in latest revision", proof.present_in_latest);
            for (const auto& key : proof.vri_keys) field("VRI key", key);
            field("Diagnostic", proof.diagnostic);
            cyui::endProperties();
        }
    });
}

#ifdef CYDOCLAB_EIDAS_ENABLED
void trusted_list(const EidasListEvidence& list) {
    if (!cyui::beginProperties("##trusted-list", 170)) return;
    field("Territory", list.territory);
    field("Location", list.location);
    number("List sequence", list.sequence);
    field("Issued", utc(list.issued));
    field("Next update", utc(list.next_update));
    if (list.historical_through) field("Historical coverage through", utc(*list.historical_through));
    hash_field("SHA-256", list.sha256);
    hash_field("Signer SHA-256", list.signer_sha256);
    cyui::endProperties();
}

void trusted_list_section(const char* caption, const EidasListEvidence& list, bool expanded = false) {
    const cyui::ScopedID scope(caption);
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

cyui::Tone archive_tone(EidasArchiveStatus value) {
    return value == EidasArchiveStatus::verified ? cyui::Tone::success :
        value == EidasArchiveStatus::invalid ? cyui::Tone::error :
        value == EidasArchiveStatus::indeterminate ? cyui::Tone::warning : cyui::Tone::neutral;
}

void archive_timestamp(const EidasArchiveTimestamp& stamp) {
    if (cyui::beginProperties("##archive-timestamp", 150)) {
        status_field("Integrity", archive_status(stamp.integrity), archive_tone(stamp.integrity));
        status_field("Authority", archive_status(stamp.authority), archive_tone(stamp.authority));
        status_field("Revocation", name(stamp.revocation, {"Not checked", "Good", "Revoked", "Indeterminate"}),
            revocation_tone(static_cast<PdfCertificateRevocation>(stamp.revocation)));
        field("Generation time", stamp.generalized_time);
        field("Token", stamp.token);
        field("Manifest", stamp.manifest);
        hash_field("Signer SHA-256", stamp.signer_sha256);
        for (const auto& entry : stamp.covered_entries) field("Covered entry", entry);
        cyui::endProperties();
    }
    qualification(stamp.qualification);
    if (!stamp.recovered_revocation_evidence.empty() && section("Recovered revocation evidence", true)) {
        for (std::size_t i = 0; i < stamp.recovered_revocation_evidence.size(); ++i) {
            const cyui::ScopedID id(static_cast<int>(i));
            const auto& proof = stamp.recovered_revocation_evidence[i];
            const auto caption = indexed(name(proof.kind, {"CRL", "OCSP"}), i) + "###proof";
            if (!cyui::beginSection(caption.c_str(), i == 0)) continue;
            if (cyui::beginProperties("##proof", 150)) {
                field("Source", tr(name(proof.source, {"Cache", "Historical provider", "Certificate endpoint"})));
                hash_field("SHA-256", proof.sha256);
                hash_field("Certificate SHA-256", proof.certificate_sha256);
                hash_field("Issuer SHA-256", proof.issuer_sha256);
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

void draw_signatures(const char* id, const PdfSignatureReport& report, SignaturePanelState& state) {
    const cyui::ScopedID scope(id);
    std::string subtitle = tr("Validated at") + " " + utc(report.validation_time);
    if (!report.openssl_version.empty()) subtitle += " · " + report.openssl_version;
    header("PDF signatures", subtitle);
    std::size_t intact = 0, broken = 0, appended = 0;
    for (const auto& sig : report.signatures) {
        const auto tone = verdict(sig).first;
        intact += tone == cyui::Tone::success || tone == cyui::Tone::info;
        broken += tone == cyui::Tone::error;
        appended += sig.bytes_after_signature > 0;
    }
    stats({
        {"Signatures", std::to_string(report.signatures.size()), report.signatures.empty() ? cyui::Tone::neutral : cyui::Tone::info},
        {"Intact", std::to_string(intact), intact ? cyui::Tone::success : cyui::Tone::neutral},
        {"Problems", std::to_string(broken), broken ? cyui::Tone::error : cyui::Tone::success},
        {"Changed after signing", std::to_string(appended), appended ? cyui::Tone::warning : cyui::Tone::neutral},
        {"DSS entries", std::to_string(report.dss_evidence.size())},
    });
    if (!report.revision_history_complete) notice("The revision history is incomplete.");
    if (!report.signature_inventory_complete) notice("The signature inventory is incomplete.");
    auto current = static_cast<int>(state.view);
    if (views("##signature-view", {counted("Signatures", report.signatures.size()),
                                   counted("DSS evidence", report.dss_evidence.size()),
                                   counted("Diagnostics", report.warnings.size())}, current)) {
        state.view = static_cast<SignaturePanelState::View>(current);
    }
    switch (state.view) {
    case SignaturePanelState::View::signatures: signature_entries(report, state); break;
    case SignaturePanelState::View::dss: dss_entries(report, state); break;
    case SignaturePanelState::View::diagnostics: diagnostic_list(report.warnings); break;
    }
}

void draw_signatures(const char* id, const PdfSignatureReport& report) {
    const cyui::ScopedID scope(id);
    auto* storage = ImGui::GetStateStorage();
    const auto view_key = ImGui::GetID("##view-state");
    const auto signature_key = ImGui::GetID("##signature-state");
    const auto evidence_key = ImGui::GetID("##evidence-state");
    SignaturePanelState state;
    state.view = static_cast<SignaturePanelState::View>(std::clamp(storage->GetInt(view_key, 0), 0, 2));
    if (const auto value = storage->GetInt(signature_key, -1); value >= 0) state.selected_signature = static_cast<std::size_t>(value);
    if (const auto value = storage->GetInt(evidence_key, -1); value >= 0) state.selected_evidence = static_cast<std::size_t>(value);
    draw_signatures("##panel", report, state);
    storage->SetInt(view_key, static_cast<int>(state.view));
    storage->SetInt(signature_key, state.selected_signature ? static_cast<int>(*state.selected_signature) : -1);
    storage->SetInt(evidence_key, state.selected_evidence ? static_cast<int>(*state.selected_evidence) : -1);
}

#ifdef CYDOCLAB_EIDAS_ENABLED
void draw_trusted_lists(const char* id, const EidasTrustStore& store) {
    const cyui::ScopedID scope(id);
    header("eIDAS trust lists", tr("Validated at") + " " + utc(store.lists_as_of()));
    stats({{"National lists", std::to_string(store.lists().size())}});
    trusted_list_section("EU LOTL", store.lotl(), true);
    const auto lists = store.lists();
    for (std::size_t i = 0; i < lists.size(); ++i) {
        const cyui::ScopedID list_id(static_cast<int>(i));
        const auto title = lists[i].territory + "###national-list";
        if (!cyui::beginSection(title.c_str(), false)) continue;
        trusted_list(lists[i]);
        cyui::endSection();
    }
}
#endif

#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
void draw_archive(const char* id, const EidasArchiveReport& report) {
    const cyui::ScopedID scope(id);
    header("ASiC-E archive", report.original_entry);
    stats({
        {"Provenance", tr(archive_status(report.status)), archive_tone(report.status)},
        {"Revocation", tr(archive_status(report.revocation_status)), archive_tone(report.revocation_status)},
        {"Timestamps", std::to_string(report.timestamps.size())},
        {"Historical trust available", tr(report.historical_trust ? "Yes" : "No")},
    });
    if (cyui::beginProperties("##archive-summary", 150)) {
        hash_field("SHA-256", report.archive_sha256);
        field("Original XML entry", report.original_entry);
        cyui::endProperties();
    }
    auto* storage = ImGui::GetStateStorage();
    const auto key = ImGui::GetID("##archive-selection");
    auto selected = storage->GetInt(key, 0);
    const auto count = 3 + static_cast<int>(report.timestamps.size());
    selected = std::clamp(selected, 0, count - 1);
    split("##archive", 0.34f, [&] {
        const char* lists[]{"National TSL", "Preceding LOTL", "Following LOTL"};
        for (int i = 0; i < 3; ++i) {
            const cyui::ScopedID id_scope(i);
            if (row(tr(lists[i]), "", cyui::palette().info, selected == i)) selected = i;
        }
        for (std::size_t i = 0; i < report.timestamps.size(); ++i) {
            const cyui::ScopedID id_scope(static_cast<int>(i) + 3);
            const auto& stamp = report.timestamps[i];
            if (row(indexed("Timestamp", i), stamp.generalized_time, tone_colour(archive_tone(stamp.integrity)),
                    selected == static_cast<int>(i) + 3)) {
                selected = static_cast<int>(i) + 3;
            }
        }
    }, [&] {
        if (selected < 3) {
            const EidasListEvidence* lists[]{&report.original_tsl, &report.preceding_lotl, &report.following_lotl};
            const char* names[]{"National TSL", "Preceding LOTL", "Following LOTL"};
            cyui::heading(tr(names[selected]).c_str(), 3);
            trusted_list(*lists[selected]);
            return;
        }
        const auto index = static_cast<std::size_t>(selected - 3);
        cyui::heading(indexed("Timestamp", index).c_str(), 3);
        archive_timestamp(report.timestamps[index]);
    });
    storage->SetInt(key, selected);
}
#endif

} // namespace cydoclab::ui

#include "workspace.hpp"

#include <algorithm>
#include <map>

namespace app {
namespace {

using namespace cydoclab;

struct Collector {
    std::vector<Finding>& out;
    int mode;

    void add(Severity severity, std::string title, std::string detail, int kind = 0, std::size_t index = 0) {
        out.push_back({severity, mode, std::move(title), std::move(detail), {mode, kind, index}});
    }
};

std::string count(std::size_t value) { return std::to_string(value); }

void pdf_findings(const PdfReport& report, Collector add) {
    struct Group {
        std::size_t count = 0;
        std::size_t first = 0;
    };
    std::map<PdfIndicatorKind, Group> groups;
    for (std::size_t i = 0; i < report.indicators.size(); ++i) {
        auto& group = groups[report.indicators[i].kind];
        if (group.count++ == 0) group.first = i;
    }
    constexpr const char* names[]{"JavaScript", "Launch action", "URI", "External file", "Open action", "Additional actions", "Embedded file"};
    constexpr const char* details[]{
        "Code that a PDF reader can run. Found {} time(s).",
        "An action that starts an application or opens a file. Found {} time(s).",
        "Links to external addresses. Found {} time(s).",
        "References to files outside the document. Found {} time(s).",
        "An action that runs when the document opens. Found {} time(s).",
        "Actions triggered by reader events. Found {} time(s).",
        "Files attached inside the PDF. Found {} time(s).",
    };
    for (const auto& [kind, group] : groups) {
        const auto index = static_cast<std::size_t>(kind);
        const auto severity = kind == PdfIndicatorKind::javascript || kind == PdfIndicatorKind::launch ? Severity::high :
            kind == PdfIndicatorKind::uri ? Severity::low : Severity::medium;
        add.add(severity, tr(names[index]), format(tr(details[index]), {count(group.count)}), 0, group.first);
    }
    if (report.revisions.size() > 1) {
        add.add(Severity::medium, tr("Incremental updates after creation"),
            format(tr("{} revisions: the file was edited, completed or signed after it was first saved."), {count(report.revisions.size())}),
            1, report.revisions.size() - 1);
    }
    if (!report.revision_history_complete) {
        add.add(Severity::low, tr("Incomplete revision history"), tr("Older revisions could not all be reconstructed."), 1);
    }
    if (!report.indicator_search_complete) {
        add.add(Severity::low, tr("Incomplete indicator search"), tr("The search stopped at its limit before examining every object."));
    }
    if (report.encrypted) add.add(Severity::info, tr("Encrypted PDF"), tr("The document is encrypted."));
    if (!report.warnings.empty()) {
        add.add(Severity::info, tr("Parser diagnostics"), format(tr("{} message(s) from the PDF parser."), {count(report.warnings.size())}), 2);
    }
    if (report.indicators.empty() && report.indicator_search_complete) {
        add.add(Severity::ok, tr("No active content"), tr("No JavaScript, action, link or attachment was found."));
    }
    if (report.revisions.size() == 1 && report.revision_history_complete) {
        add.add(Severity::ok, tr("Single revision"), tr("The file has no incremental update."), 1);
    }
}

#ifdef CYDOCLAB_UI_OFFICE
void office_findings(const OfficeReport& report, Collector add) {
    if (!report.macros.empty()) {
        add.add(Severity::high, tr("Macros"), format(tr("{} VBA project(s) or Excel 4.0 macro(s)."), {count(report.macros.size())}), 0);
    } else if (report.macro_coverage == OfficeCoverage::examined) {
        add.add(Severity::ok, tr("No macros"), tr("No VBA project or Excel 4.0 macro was found."), 0);
    }
    std::size_t active_x = 0, active_first = 0;
    for (std::size_t i = 0; i < report.embedded_objects.size(); ++i) {
        if (report.embedded_objects[i].kind == OfficeEmbeddedKind::active_x && active_x++ == 0) active_first = i;
    }
    if (active_x) {
        add.add(Severity::high, tr("ActiveX controls"), format(tr("{} control(s) that can run code."), {count(active_x)}), 1, active_first);
    }
    if (report.embedded_objects.size() > active_x) {
        add.add(Severity::medium, tr("Embedded objects"),
            format(tr("{} embedded file(s) or OLE object(s)."), {count(report.embedded_objects.size() - active_x)}), 1);
    }
    std::size_t flagged = 0, flagged_first = 0;
    bool severe = false;
    for (std::size_t i = 0; i < report.external_references.size(); ++i) {
        const auto& item = report.external_references[i];
        if (item.signals.empty()) continue;
        if (flagged++ == 0) flagged_first = i;
        for (const auto signal : item.signals) {
            severe |= signal == OfficeLinkSignal::remote_template || signal == OfficeLinkSignal::launchable_extension ||
                signal == OfficeLinkSignal::userinfo_before_host;
        }
    }
    if (flagged) {
        add.add(severe ? Severity::high : Severity::medium, tr("External references with indicators"),
            format(tr("{} reference(s) with a suspicious target or behaviour."), {count(flagged)}), 2, flagged_first);
    }
    if (report.external_references.size() > flagged) {
        add.add(Severity::info, tr("External references"),
            format(tr("{} other external reference(s)."), {count(report.external_references.size() - flagged)}), 2);
    }
    const auto partial = [](OfficeCoverage value) { return value != OfficeCoverage::examined; };
    if (partial(report.macro_coverage) || partial(report.embedded_coverage) || partial(report.external_coverage)) {
        add.add(Severity::low, tr("Incomplete coverage"), tr("Some parts of the document could not be examined."), 3);
    }
    if (report.encrypted) add.add(Severity::info, tr("Encrypted document"), tr("The content is protected by a password."));
}
#endif

#ifdef CYDOCLAB_UI_OCR
void ocr_findings(const PdfScanComparison& report, Collector add) {
    struct Group {
        std::size_t count = 0;
        std::size_t first = 0;
    };
    std::map<PdfScanFinding, Group> groups;
    for (std::size_t i = 0; i < report.blocks.size(); ++i) {
        auto& group = groups[report.blocks[i].finding];
        if (group.count++ == 0) group.first = i;
    }
    const auto page = std::to_string(report.page);
    const auto emit = [&](PdfScanFinding kind, Severity severity, const char* title, const char* detail) {
        if (const auto it = groups.find(kind); it != groups.end()) {
            add.add(severity, format(tr(title), {page}), format(tr(detail), {count(it->second.count)}), 0, it->second.first);
        }
    };
    emit(PdfScanFinding::visible_addition, Severity::high, "Text added over the scan (page {})",
         "{} visible text block(s) have no counterpart on the scanned image.");
    emit(PdfScanFinding::visible_replacement, Severity::high, "Text replaced on the scan (page {})",
         "{} visible text block(s) differ from the scanned image underneath.");
    emit(PdfScanFinding::hidden_text_mismatch, Severity::high, "Hidden text differs from the scan (page {})",
         "{} invisible text block(s) do not match what the scan shows.");
    emit(PdfScanFinding::inconclusive, Severity::low, "Inconclusive text blocks (page {})",
         "{} block(s) could not be compared reliably.");
    if (report.status == PdfScanStatus::insufficient_scan_coverage) {
        add.add(Severity::info, format(tr("Insufficient scan coverage (page {})"), {page}),
            tr("The page is not mostly covered by a scanned image."));
    } else if (!groups.contains(PdfScanFinding::visible_addition) && !groups.contains(PdfScanFinding::visible_replacement) &&
               !groups.contains(PdfScanFinding::hidden_text_mismatch)) {
        add.add(Severity::ok, format(tr("Text consistent with the scan (page {})"), {page}),
            tr("No compared text block differs from the scanned image."));
    }
}
#endif

#ifdef CYDOCLAB_UI_VISUAL
void visual_findings(const VisualScanReport& report, Collector add) {
    const auto where = report.page ? format(tr(" (page {})"), {std::to_string(*report.page)}) : std::string{};
    if (!report.duplicates.regions.empty()) {
        add.add(Severity::medium, tr("Repeated regions") + where,
            format(tr("{} pair(s) of areas with the same ink shape, such as a pasted signature or stamp."),
                   {count(report.duplicates.regions.size())}), 0);
    }
    if (!report.pixel_findings.empty()) {
        add.add(Severity::medium, tr("Pixel discontinuities") + where,
            format(tr("{} area(s) with noise or compression traces unlike their surroundings."), {count(report.pixel_findings.size())}), 1);
    }
    if (!report.duplicates.complete || !report.pixel_findings_complete) {
        add.add(Severity::low, tr("Incomplete visual inspection") + where, tr("The findings list reached its limit."));
    }
    if (report.duplicates.regions.empty() && report.pixel_findings.empty()) {
        add.add(Severity::ok, tr("No visual anomaly") + where, tr("No repeated region or pixel discontinuity was found."));
    }
}
#endif

#ifdef CYDOCLAB_UI_SIGNATURES
void signature_findings(const PdfSignatureReport& report, Collector add) {
    if (report.signatures.empty()) {
        add.add(Severity::info, tr("No signatures"), tr("The document has no signature to validate."));
    }
    bool trust_unchecked = false;
    for (std::size_t i = 0; i < report.signatures.size(); ++i) {
        const auto& sig = report.signatures[i];
        const auto number = std::to_string(i + 1);
        const auto title = [&](const char* english) { return format(tr(english), {number}); };
        if (sig.integrity == PdfSignatureIntegrity::invalid) {
            add.add(Severity::high, title("Signature {} is invalid"), tr("The signed bytes no longer match the signature."), 0, i);
            continue;
        }
        if (sig.coverage == PdfSignatureCoverage::invalid_byte_range) {
            add.add(Severity::high, title("Signature {} has an invalid byte range"), tr("The signed area of the file is malformed."), 0, i);
            continue;
        }
        if (sig.integrity != PdfSignatureIntegrity::verified) {
            add.add(Severity::medium, title("Signature {} could not be verified"), tr("Its algorithm or data is unsupported or unavailable."), 0, i);
            continue;
        }
        if (sig.doc_mdp_status == PdfDocMdpStatus::forbidden || sig.field_mdp_status == PdfFieldMdpStatus::forbidden) {
            add.add(Severity::high, title("Forbidden changes after signature {}"),
                tr("Later revisions change content that the signature permissions protect."), 0, i);
        } else if (sig.bytes_after_signature > 0) {
            const auto unsure = sig.doc_mdp_status == PdfDocMdpStatus::indeterminate ||
                sig.field_mdp_status == PdfFieldMdpStatus::indeterminate;
            add.add(unsure ? Severity::medium : Severity::low, title("Changes after signature {}"),
                format(tr("{} bytes were appended after signing."), {std::to_string(sig.bytes_after_signature)}), 0, i);
        }
        for (const auto& signer : sig.signers) {
            if (signer.revocation == PdfCertificateRevocation::revoked) {
                add.add(Severity::high, title("Revoked certificate for signature {}"), signer.subject, 0, i);
            }
            if (signer.trust == PdfCertificateTrust::untrusted) {
                add.add(Severity::medium, title("Untrusted certificate for signature {}"), signer.subject, 0, i);
            }
            if (signer.validity == PdfCertificateValidity::expired || signer.validity == PdfCertificateValidity::not_yet_valid) {
                add.add(Severity::low, title("Certificate outside its validity for signature {}"), signer.subject, 0, i);
            }
            if (signer.legacy_digest) add.add(Severity::low, title("Legacy digest in signature {}"), signer.digest_algorithm, 0, i);
            trust_unchecked |= signer.trust == PdfCertificateTrust::not_checked;
        }
        if (sig.coverage == PdfSignatureCoverage::whole_file) {
            add.add(Severity::ok, title("Signature {} is intact"), tr("It covers the whole file."), 0, i);
        }
    }
    if (trust_unchecked) {
        add.add(Severity::info, tr("Certificate trust not checked"), tr("Add PEM trust anchors to validate the signers' chains."));
    }
    if (!report.signature_inventory_complete) {
        add.add(Severity::low, tr("Incomplete signature inventory"), tr("Some signature dictionaries were not examined."));
    }
}
#endif

#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
void archive_findings(const EidasArchiveReport& report, Collector add) {
    const auto emit = [&](EidasArchiveStatus status, const char* subject) {
        switch (status) {
        case EidasArchiveStatus::invalid: add.add(Severity::high, format(tr("{}: invalid"), {tr(subject)}), tr("The evidence contradicts the archive.")); break;
        case EidasArchiveStatus::indeterminate:
            add.add(Severity::medium, format(tr("{}: indeterminate"), {tr(subject)}), tr("The available evidence is not sufficient."));
            break;
        case EidasArchiveStatus::verified: add.add(Severity::ok, format(tr("{}: verified"), {tr(subject)}), {}); break;
        default: break;
        }
    };
    emit(report.status, "Archive provenance");
    emit(report.revocation_status, "Revocation coverage");
}
#endif

} // namespace

std::vector<Finding> collect_findings(const std::array<Slot, mode_count>& slots) {
    std::vector<Finding> out;
    for (int analysis = 0; analysis < mode_count; ++analysis) {
        const auto& slot = slots[static_cast<std::size_t>(analysis)];
        if (!slot.report) continue;
        const Collector add{out, analysis};
        std::visit([&]<typename T>(const T& value) {
            if constexpr (std::is_same_v<T, PdfReport>) pdf_findings(value, add);
#ifdef CYDOCLAB_UI_OFFICE
            else if constexpr (std::is_same_v<T, OfficeReport>) office_findings(value, add);
#endif
#ifdef CYDOCLAB_UI_OCR
            else if constexpr (std::is_same_v<T, PdfScanComparison>) ocr_findings(value, add);
#endif
#ifdef CYDOCLAB_UI_VISUAL
            else if constexpr (std::is_same_v<T, VisualScanReport>) visual_findings(value, add);
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
            else if constexpr (std::is_same_v<T, PdfSignatureReport>) signature_findings(value, add);
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
            else if constexpr (std::is_same_v<T, EidasArchiveReport>) archive_findings(value, add);
#endif
        }, slot.report->payload);
    }
    std::stable_sort(out.begin(), out.end(), [](const Finding& a, const Finding& b) { return a.severity < b.severity; });
    return out;
}

} // namespace app

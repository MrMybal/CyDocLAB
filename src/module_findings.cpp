// Findings for the optional modules. Each module compiles this file with its own feature macro,
// so a module only defines the function for the report it produces.

#include <map>

#if defined(CYDOCLAB_FINDINGS_OFFICE)
#include <cydoclab/office.hpp>
#elif defined(CYDOCLAB_FINDINGS_OCR)
#include <cydoclab/ocr.hpp>
#elif defined(CYDOCLAB_FINDINGS_VISUAL)
#include <cydoclab/visual.hpp>
#elif defined(CYDOCLAB_FINDINGS_SIGNATURES)
#include <cydoclab/pdf_signatures.hpp>
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
#include <cydoclab/eidas_archive.hpp>
#endif
#endif

namespace cydoclab {
namespace {

[[maybe_unused]] Finding make(FindingSeverity severity, std::string code, std::string title, std::string detail,
                              std::vector<std::string> title_values = {}, std::vector<std::string> detail_values = {},
                              int view = 0, std::size_t item = 0) {
    return {severity, std::move(code), std::move(title), std::move(detail), std::move(title_values),
            std::move(detail_values), view, item};
}

} // namespace

#if defined(CYDOCLAB_FINDINGS_OFFICE)
std::vector<Finding> office_findings(const OfficeReport& report) {
    std::vector<Finding> out;
    if (!report.macros.empty()) {
        out.push_back(make(FindingSeverity::high, "office.macros", "Macros", "{} VBA project(s) or Excel 4.0 macro(s).", {},
            {std::to_string(report.macros.size())}, 0));
    } else if (report.macro_coverage == OfficeCoverage::examined) {
        out.push_back(make(FindingSeverity::confirmed, "office.no_macros", "No macros", "No VBA project or Excel 4.0 macro was found.", {}, {}, 0));
    }
    std::size_t active_x = 0, active_first = 0;
    for (std::size_t i = 0; i < report.embedded_objects.size(); ++i) {
        if (report.embedded_objects[i].kind == OfficeEmbeddedKind::active_x && active_x++ == 0) active_first = i;
    }
    if (active_x) {
        out.push_back(make(FindingSeverity::high, "office.activex", "ActiveX controls", "{} control(s) that can run code.", {},
            {std::to_string(active_x)}, 1, active_first));
    }
    if (report.embedded_objects.size() > active_x) {
        out.push_back(make(FindingSeverity::medium, "office.embedded", "Embedded objects", "{} embedded file(s) or OLE object(s).", {},
            {std::to_string(report.embedded_objects.size() - active_x)}, 1));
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
        out.push_back(make(severe ? FindingSeverity::high : FindingSeverity::medium, "office.flagged_references",
            "External references with indicators", "{} reference(s) with a suspicious target or behaviour.", {},
            {std::to_string(flagged)}, 2, flagged_first));
    }
    if (report.external_references.size() > flagged) {
        out.push_back(make(FindingSeverity::info, "office.references", "External references", "{} other external reference(s).", {},
            {std::to_string(report.external_references.size() - flagged)}, 2));
    }
    const auto partial = [](OfficeCoverage value) { return value != OfficeCoverage::examined; };
    if (partial(report.macro_coverage) || partial(report.embedded_coverage) || partial(report.external_coverage)) {
        out.push_back(make(FindingSeverity::low, "office.coverage", "Incomplete coverage", "Some parts of the document could not be examined.",
            {}, {}, 3));
    }
    if (report.encrypted) {
        out.push_back(make(FindingSeverity::info, "office.encrypted", "Encrypted document", "The content is protected by a password."));
    }
    return out;
}
#endif

#if defined(CYDOCLAB_FINDINGS_OCR)
std::vector<Finding> ocr_findings(const PdfScanComparison& report) {
    std::vector<Finding> out;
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
    const auto emit = [&](PdfScanFinding kind, FindingSeverity severity, const char* code, const char* title, const char* detail) {
        if (const auto it = groups.find(kind); it != groups.end()) {
            out.push_back(make(severity, code, title, detail, {page}, {std::to_string(it->second.count)}, 0, it->second.first));
        }
    };
    emit(PdfScanFinding::visible_addition, FindingSeverity::high, "ocr.visible_addition", "Text added over the scan (page {})",
         "{} visible text block(s) have no counterpart on the scanned image.");
    emit(PdfScanFinding::visible_replacement, FindingSeverity::high, "ocr.visible_replacement", "Text replaced on the scan (page {})",
         "{} visible text block(s) differ from the scanned image underneath.");
    emit(PdfScanFinding::hidden_text_mismatch, FindingSeverity::high, "ocr.hidden_text_mismatch", "Hidden text differs from the scan (page {})",
         "{} invisible text block(s) do not match what the scan shows.");
    emit(PdfScanFinding::inconclusive, FindingSeverity::low, "ocr.inconclusive", "Inconclusive text blocks (page {})",
         "{} block(s) could not be compared reliably.");
    if (report.status == PdfScanStatus::insufficient_scan_coverage) {
        out.push_back(make(FindingSeverity::info, "ocr.insufficient_coverage", "Insufficient scan coverage (page {})",
            "The page is not mostly covered by a scanned image.", {page}));
    } else if (!groups.contains(PdfScanFinding::visible_addition) && !groups.contains(PdfScanFinding::visible_replacement) &&
               !groups.contains(PdfScanFinding::hidden_text_mismatch)) {
        out.push_back(make(FindingSeverity::confirmed, "ocr.consistent", "Text consistent with the scan (page {})",
            "No compared text block differs from the scanned image.", {page}));
    }
    return out;
}
#endif

#if defined(CYDOCLAB_FINDINGS_VISUAL)
std::vector<Finding> visual_findings(const VisualScanReport& report) {
    std::vector<Finding> out;
    const auto page = report.page ? std::to_string(*report.page) : std::string("1");
    if (!report.duplicates.regions.empty()) {
        out.push_back(make(FindingSeverity::medium, "visual.repeated_regions", "Repeated regions (page {})",
            "{} pair(s) of areas with the same ink shape, such as a pasted signature or stamp.", {page},
            {std::to_string(report.duplicates.regions.size())}, 0));
    }
    if (!report.pixel_findings.empty()) {
        out.push_back(make(FindingSeverity::medium, "visual.pixel_discontinuities", "Pixel discontinuities (page {})",
            "{} area(s) with noise or compression traces unlike their surroundings.", {page},
            {std::to_string(report.pixel_findings.size())}, 1));
    }
    if (!report.duplicates.complete || !report.pixel_findings_complete) {
        out.push_back(make(FindingSeverity::low, "visual.incomplete", "Incomplete visual inspection (page {})",
            "The findings list reached its limit.", {page}));
    }
    if (report.duplicates.regions.empty() && report.pixel_findings.empty()) {
        out.push_back(make(FindingSeverity::confirmed, "visual.none", "No visual anomaly (page {})",
            "No repeated region or pixel discontinuity was found.", {page}));
    }
    return out;
}
#endif

#if defined(CYDOCLAB_FINDINGS_SIGNATURES)
std::vector<Finding> signature_findings(const PdfSignatureReport& report) {
    std::vector<Finding> out;
    if (report.signatures.empty()) {
        out.push_back(make(FindingSeverity::info, "signatures.none", "No signatures", "The document has no signature to validate."));
    }
    bool trust_unchecked = false;
    for (std::size_t i = 0; i < report.signatures.size(); ++i) {
        const auto& sig = report.signatures[i];
        const std::vector<std::string> number{std::to_string(i + 1)};
        const auto add = [&](FindingSeverity severity, const char* code, const char* title, std::string detail,
                             std::vector<std::string> values = {}) {
            out.push_back(make(severity, code, title, std::move(detail), number, std::move(values), 0, i));
        };
        if (sig.integrity == PdfSignatureIntegrity::invalid) {
            add(FindingSeverity::high, "signatures.invalid", "Signature {} is invalid", "The signed bytes no longer match the signature.");
            continue;
        }
        if (sig.coverage == PdfSignatureCoverage::invalid_byte_range) {
            add(FindingSeverity::high, "signatures.invalid_byte_range", "Signature {} has an invalid byte range",
                "The signed area of the file is malformed.");
            continue;
        }
        if (sig.integrity != PdfSignatureIntegrity::verified) {
            add(FindingSeverity::medium, "signatures.unverified", "Signature {} could not be verified",
                "Its algorithm or data is unsupported or unavailable.");
            continue;
        }
        if (sig.doc_mdp_status == PdfDocMdpStatus::forbidden || sig.field_mdp_status == PdfFieldMdpStatus::forbidden) {
            add(FindingSeverity::high, "signatures.forbidden_changes", "Forbidden changes after signature {}",
                "Later revisions change content that the signature permissions protect.");
        } else if (sig.bytes_after_signature > 0) {
            const auto unsure = sig.doc_mdp_status == PdfDocMdpStatus::indeterminate ||
                sig.field_mdp_status == PdfFieldMdpStatus::indeterminate;
            add(unsure ? FindingSeverity::medium : FindingSeverity::low, "signatures.changes_after_signing",
                "Changes after signature {}", "{} bytes were appended after signing.", {std::to_string(sig.bytes_after_signature)});
        }
        for (const auto& signer : sig.signers) {
            if (signer.revocation == PdfCertificateRevocation::revoked) {
                add(FindingSeverity::high, "signatures.revoked", "Revoked certificate for signature {}", "{}", {signer.subject});
            }
            if (signer.trust == PdfCertificateTrust::untrusted) {
                add(FindingSeverity::medium, "signatures.untrusted", "Untrusted certificate for signature {}", "{}", {signer.subject});
            }
            if (signer.validity == PdfCertificateValidity::expired || signer.validity == PdfCertificateValidity::not_yet_valid) {
                add(FindingSeverity::low, "signatures.validity", "Certificate outside its validity for signature {}", "{}", {signer.subject});
            }
            if (signer.legacy_digest) {
                add(FindingSeverity::low, "signatures.legacy_digest", "Legacy digest in signature {}", "{}", {signer.digest_algorithm});
            }
            trust_unchecked |= signer.trust == PdfCertificateTrust::not_checked;
        }
        if (sig.coverage == PdfSignatureCoverage::whole_file) {
            add(FindingSeverity::confirmed, "signatures.intact", "Signature {} is intact", "It covers the whole file.");
        }
    }
    if (trust_unchecked) {
        out.push_back(make(FindingSeverity::info, "signatures.trust_not_checked", "Certificate trust not checked",
            "Add PEM trust anchors to validate the signers' chains."));
    }
    if (!report.signature_inventory_complete) {
        out.push_back(make(FindingSeverity::low, "signatures.inventory_incomplete", "Incomplete signature inventory",
            "Some signature dictionaries were not examined."));
    }
    return out;
}

#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
std::vector<Finding> archive_findings(const EidasArchiveReport& report) {
    std::vector<Finding> out;
    const auto emit = [&](EidasArchiveStatus status, const char* code, const char* subject) {
        const std::vector<std::string> values{subject};
        switch (status) {
        case EidasArchiveStatus::invalid:
            out.push_back(make(FindingSeverity::high, std::string(code) + ".invalid", "{}: invalid", "The evidence contradicts the archive.", values));
            break;
        case EidasArchiveStatus::indeterminate:
            out.push_back(make(FindingSeverity::medium, std::string(code) + ".indeterminate", "{}: indeterminate",
                "The available evidence is not sufficient.", values));
            break;
        case EidasArchiveStatus::verified:
            out.push_back(make(FindingSeverity::confirmed, std::string(code) + ".verified", "{}: verified", "", values));
            break;
        default: break;
        }
    };
    emit(report.status, "archive.provenance", "Archive provenance");
    emit(report.revocation_status, "archive.revocation", "Revocation coverage");
    return out;
}
#endif
#endif

} // namespace cydoclab

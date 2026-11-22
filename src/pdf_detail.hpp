#pragma once

#include <map>
#include <string_view>

#include <qpdf/QPDF.hh>

#include <cydoclab/pdf.hpp>

namespace cydoclab::detail {

using PdfObjectIndex = std::map<PdfObjectRef, PdfObjectLocation>;

struct PdfHistory {
    std::vector<PdfRevision> revisions;
    std::vector<std::string> warnings;
    bool complete = false;
};

inline void parse_pdf(QPDF& pdf, std::string_view bytes, const PdfOptions& options) {
    if (options.password.find('\0') != std::string::npos) {
        throw Error(ErrorCode::invalid_argument, "PDF password contains a null byte");
    }
    pdf.setSuppressWarnings(true);
    pdf.setAttemptRecovery(false);
    pdf.processMemoryFile("PDF input", bytes.data(), bytes.size(), options.password.c_str());
}
[[nodiscard]] PdfObjectIndex object_index(QPDF& pdf, const PdfOptions& options);
[[nodiscard]] PdfHistory read_history(QPDF& pdf, std::string_view bytes, const PdfOptions& options,
                                      const PdfObjectIndex& latest_objects);

} // namespace cydoclab::detail

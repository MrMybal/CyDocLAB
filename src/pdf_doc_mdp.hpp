#pragma once

#include <cydoclab/pdf_signatures.hpp>

namespace cydoclab::detail {

void assess_pdf_doc_mdp(std::string_view input, const PdfSignatureOptions& options, PdfSignatureReport& report);

} // namespace cydoclab::detail

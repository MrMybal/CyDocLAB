#pragma once

#include <cydoclab/pdf_signatures.hpp>

#include "pdf_detail.hpp"

namespace cydoclab::detail {

void read_field_mdp_policy(QPDF& pdf, PdfSignatureValidation& signature);
// `parser_warnings` reports QPDF warnings already collected while the two snapshots were read.
void assess_field_mdp(QPDF& before, QPDF& after, const PdfRevision& changes, std::size_t revision,
                      const PdfSignatureOptions& options, PdfSignatureReport& report, bool parser_warnings);

} // namespace cydoclab::detail

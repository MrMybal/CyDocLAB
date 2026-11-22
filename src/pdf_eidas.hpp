#pragma once

#include "pdf_pades.hpp"

namespace cydoclab::detail {

void assess_pdf_eidas(PdfSignatureReport& report, const EidasTrustStore& trust,
                      std::span<const PadesSignatureMaterial> materials, STACK_OF(X509)* supplemental);

} // namespace cydoclab::detail

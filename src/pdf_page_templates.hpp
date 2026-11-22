#pragma once

#include <cydoclab/pdf_signatures.hpp>

#include "pdf_mdp_objects.hpp"

namespace cydoclab::detail {

struct PageTemplateMatch {
    PdfDocMdpTemplateInstance instance;
    std::set<PdfObjectRef> objects;
    std::set<PdfObjectRef> fields;
    std::set<PdfObjectRef> terminal_fields;
};

// A missing result is a definite mismatch. Unsupported copies and exhausted bounds raise Error.
std::optional<PageTemplateMatch> compare_page_template(
    QPDF& signed_pdf, QPDFObjectHandle page, std::size_t page_index, std::size_t& nodes, std::size_t& stream_bytes);

} // namespace cydoclab::detail

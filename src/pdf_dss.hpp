#pragma once

#include <map>
#include <tuple>

#include <cydoclab/pdf_signatures.hpp>

class QPDF;

namespace cydoclab::detail {

class PdfDssInventory {
public:
    PdfDssInventory(const PdfSignatureOptions& options, PdfSignatureReport& report);
    void read(QPDF& pdf, std::optional<std::size_t> revision, bool latest);
    std::span<const std::vector<std::uint8_t>> material() const { return material_; }

private:
    const PdfSignatureOptions& options_;
    PdfSignatureReport& report_;
    std::size_t remaining_;
    std::size_t visits_;
    std::vector<std::vector<std::uint8_t>> material_;
    std::map<std::tuple<PdfDssEvidenceKind, PdfObjectRef, std::string>, std::size_t> records_;
};

} // namespace cydoclab::detail

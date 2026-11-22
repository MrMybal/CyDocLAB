#pragma once

#include <cyui/Core.h>
#include <cydoclab/pdf.hpp>

#ifdef CYDOCLAB_UI_OFFICE
#include <cydoclab/office.hpp>
#endif
#ifdef CYDOCLAB_UI_OCR
#include <cydoclab/ocr.hpp>
#endif
#ifdef CYDOCLAB_UI_VISUAL
#include <cydoclab/visual.hpp>
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
#include <cydoclab/pdf_signatures.hpp>
#endif
#if defined(CYDOCLAB_UI_SIGNATURES) && defined(CYDOCLAB_EIDAS_ARCHIVE_ENABLED)
#include <cydoclab/eidas_archive.hpp>
#endif

namespace cydoclab::ui {

// Call once at host startup, outside concurrent rendering. The host chooses the CyUI locale.
void register_translations();

// Draw inside an existing ImGui frame and window. Use a stable ID per panel instance.
void draw_document(const char* id, const Document& document);

struct PdfObjectRequest {
    PdfObjectRef object;
    std::optional<std::size_t> revision; // Index in PdfReport::revisions. Empty means the current PDF.
};

struct PdfPanelState {
    cyui::TextFilter objects;
};

// Returns a request when a user selects an object. The host can pass it to read_pdf_object.
[[nodiscard]] std::optional<PdfObjectRequest> draw_pdf(const char* id, const PdfReport& report, PdfPanelState& state);
void draw_pdf_object(const char* id, const PdfObjectRequest& request, const PdfObjectDetails& details);

#ifdef CYDOCLAB_UI_OFFICE
struct OfficePanelState {
    cyui::TextFilter references;
    bool signals_only = false;
};

void draw_office(const char* id, const OfficeReport& report, OfficePanelState& state);
#endif

#if defined(CYDOCLAB_UI_OCR) || defined(CYDOCLAB_UI_VISUAL)
// Optional host-provided texture. Its UVs must refer to the report raster in top-left order.
struct ScanPreview {
    ImTextureRef texture;
    ImVec2 uv_min{0, 0};
    ImVec2 uv_max{1, 1};
};
#endif

#ifdef CYDOCLAB_UI_OCR
struct OcrPanelState {
    cyui::TextFilter blocks;
    bool findings_only = true;
    std::optional<std::size_t> selected_block;
};

void draw_ocr(const char* id, const PdfScanComparison& report, OcrPanelState& state, const ScanPreview* preview = nullptr);
#endif

#ifdef CYDOCLAB_UI_VISUAL
struct VisualPanelState {
    enum class Finding { duplicate, pixel };
    Finding selection_kind = Finding::duplicate;
    std::optional<std::size_t> selected_finding;
};

void draw_visual(const char* id, const VisualScanReport& report, VisualPanelState& state, const ScanPreview* preview = nullptr);
#endif

#ifdef CYDOCLAB_UI_SIGNATURES
void draw_signatures(const char* id, const PdfSignatureReport& report);
#endif

#if defined(CYDOCLAB_UI_SIGNATURES) && defined(CYDOCLAB_EIDAS_ENABLED)
void draw_trusted_lists(const char* id, const EidasTrustStore& store);
#endif

#if defined(CYDOCLAB_UI_SIGNATURES) && defined(CYDOCLAB_EIDAS_ARCHIVE_ENABLED)
void draw_archive(const char* id, const EidasArchiveReport& report);
#endif

} // namespace cydoclab::ui

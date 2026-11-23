#pragma once

#include <cyui/Core.h>

#include <span>
#include <cydoclab/metadata.hpp>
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
// Report panels fill the remaining height of the window with a list and a detail pane.
void draw_document(const char* id, const Document& document);

struct PdfObjectRequest {
    PdfObjectRef object;
    std::optional<std::size_t> revision; // Index in PdfReport::revisions. Empty means the current PDF.
};

struct PdfPanelState {
    enum class View { indicators, revisions, objects, fonts, diagnostics };
    cyui::TextFilter objects;
    std::optional<View> view; // Empty: indicators when present, otherwise revisions.
    std::optional<std::size_t> selected_indicator;
    std::optional<std::size_t> selected_revision;
    std::optional<PdfObjectRequest> selected_object; // Highlighted row; set from the returned request.
};

// Returns a request when a user selects an object. The host can pass it to read_pdf_object and
// give the result back as `details` on later frames to show the syntax in the detail pane.
[[nodiscard]] std::optional<PdfObjectRequest> draw_pdf(const char* id, const PdfReport& report, PdfPanelState& state,
                                                      const PdfObjectDetails* details = nullptr);
void draw_pdf_object(const char* id, const PdfObjectRequest& request, const PdfObjectDetails& details);

struct MetadataPanelState {
    enum class View { signals, properties, history, diagnostics };
    std::optional<View> view; // Empty: signals when present, otherwise properties.
    cyui::TextFilter properties;
    std::optional<std::size_t> selected_signal;
};

void draw_metadata(const char* id, const MetadataReport& report, MetadataPanelState& state);

#ifdef CYDOCLAB_UI_OFFICE
struct OfficePanelState {
    enum class View { macros, embedded, external, diagnostics };
    cyui::TextFilter references;
    bool signals_only = false;
    std::optional<View> view; // Empty: the first non-empty inventory.
    std::optional<std::size_t> selected;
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

// Zoom and position of a raster view. Default values fit the raster in the view.
struct ScanViewState {
    float zoom = 0; // Screen pixels per raster pixel. Zero fits the raster.
    ImVec2 center{-1, -1}; // Raster coordinate at the centre of the view.
    bool all_findings = true; // Outline every listed finding, not only the selection.
    std::optional<RasterRectangle> focus; // Centred once, then cleared.
};

struct RasterOverlay {
    RasterRectangle bounds;
    ImU32 colour = 0;
    bool selected = false;
};

// A zoomable raster with outlined areas. Returns the index of a clicked overlay.
// Views that share one ScanViewState stay aligned.
std::optional<std::size_t> draw_raster(const char* id, const ScanPreview* preview, std::size_t width, std::size_t height,
                                       ScanViewState& view, std::span<const RasterOverlay> overlays = {});
#endif

#ifdef CYDOCLAB_UI_OCR
struct OcrPanelState {
    cyui::TextFilter blocks;
    bool findings_only = true;
    std::optional<std::size_t> selected_block;
    ScanViewState view;
};

void draw_ocr(const char* id, const PdfScanComparison& report, OcrPanelState& state, const ScanPreview* preview = nullptr);
#endif

#ifdef CYDOCLAB_UI_VISUAL
struct VisualPanelState {
    enum class Finding { duplicate, pixel };
    Finding selection_kind = Finding::duplicate;
    std::optional<std::size_t> selected_finding;
    ScanViewState view;
};

void draw_visual(const char* id, const VisualScanReport& report, VisualPanelState& state, const ScanPreview* preview = nullptr);
#endif

#ifdef CYDOCLAB_UI_SIGNATURES
struct SignaturePanelState {
    enum class View { signatures, dss, diagnostics };
    View view = View::signatures;
    std::optional<std::size_t> selected_signature; // Empty: the first signature.
    std::optional<std::size_t> selected_evidence;
};

void draw_signatures(const char* id, const PdfSignatureReport& report, SignaturePanelState& state);
// Keeps its selection in ImGui window storage.
void draw_signatures(const char* id, const PdfSignatureReport& report);
#endif

#if defined(CYDOCLAB_UI_SIGNATURES) && defined(CYDOCLAB_EIDAS_ENABLED)
void draw_trusted_lists(const char* id, const EidasTrustStore& store);
#endif

#if defined(CYDOCLAB_UI_SIGNATURES) && defined(CYDOCLAB_EIDAS_ARCHIVE_ENABLED)
void draw_archive(const char* id, const EidasArchiveReport& report);
#endif

} // namespace cydoclab::ui

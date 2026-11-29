#pragma once

#include <cstdint>
#include <string>
#include <variant>

#include <cydoclab/findings.hpp>
#include <cydoclab/metadata.hpp>
#include <cydoclab/ui.hpp>

#ifdef CYDOCLAB_APP_PDFIUM
#include <cydoclab/pdf_view.hpp>
#endif

#ifdef _WIN32
#define CDL_EXPORT extern "C" __declspec(dllexport)
#else
#define CDL_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace app {

enum Mode {
    pdf, office, ocr, visual, signatures, archive, metadata, mode_count
};

struct Request {
    const char* path;
    const char* name;
    const char* tessdata;
    const char* languages;
    const char* certificate;
    const char* archive_pin;
    const char* model_hub_id;
    int mode;
    int page;
    int use_model_hub;
};

using Payload = std::variant<cydoclab::PdfReport, cydoclab::MetadataReport
#ifdef CYDOCLAB_UI_OFFICE
    , cydoclab::OfficeReport
#endif
#ifdef CYDOCLAB_UI_OCR
    , cydoclab::PdfScanComparison
#endif
#ifdef CYDOCLAB_UI_VISUAL
    , cydoclab::VisualScanReport
#endif
#ifdef CYDOCLAB_UI_SIGNATURES
    , cydoclab::PdfSignatureReport
#endif
#ifdef CYDOCLAB_EIDAS_ARCHIVE_ENABLED
    , cydoclab::EidasArchiveReport
#endif
>;

struct Report {
    cydoclab::Document document;
    Payload payload;
    std::string summary;
#ifdef CYDOCLAB_APP_PDFIUM
    std::optional<cydoclab::PdfBitmap> preview;
#endif
};

struct JobUpdate {
    Report* report;
    const char* message;
    const char* output;
    float progress;
    int state; // 0 active, 1 completed, 2 failed, 3 cancelled.
};

using Submit = const char* (*)(const Request*);
using Poll = void (*)(JobUpdate*);
using Cancel = void (*)();
using Ready = void (*)();
enum class UpdateState { portable, idle, checking, available, failed, repair, window_open };
using Update = int (*)(int requested, const char* locale);

std::filesystem::path path(const char* utf8);
void set_error(const char* error);
// The findings of a report, computed by the module that produced it.
std::vector<cydoclab::Finding> report_findings(const Report& report);

} // namespace app

CDL_EXPORT int cdl_features();
CDL_EXPORT const char* cdl_error();
CDL_EXPORT app::Report* cdl_analyze(const app::Request* request);
CDL_EXPORT const char* cdl_summary(const app::Report* report);
CDL_EXPORT void cdl_release(app::Report* report);
CDL_EXPORT int cdl_desktop(const char* settings, const char* root, const char* initial_path,
    const char* capture, const char* updated_from, app::Submit submit, app::Poll poll,
    app::Cancel cancel, app::Ready ready, app::Update update);

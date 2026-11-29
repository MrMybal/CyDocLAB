#include "model_hub.hpp"

#include <cymodelhub/client.hpp>

namespace app {
namespace {

constexpr auto traineddata_format = "traineddata";

[[noreturn]] void hub_error(const cymodelhub::Error& error) {
    if (error.code == "ServiceUnavailable") {
        throw cydoclab::Error(cydoclab::ErrorCode::io,
            std::string("CyModelHub is unavailable. Install or start CyModelHub, or set CYMODELHUB_SERVICE to the service executable. ")
                + model_hub_setup);
    }
    throw cydoclab::Error(cydoclab::ErrorCode::io, "CyModelHub request failed (" + error.code + ").");
}

[[noreturn]] void resolution_error(const std::string& file, const cymodelhub::Resolution& resolution) {
    using cymodelhub::Availability;
    const char* action = "Check the model in CyModelHub.";
    switch (resolution.status) {
    case Availability::absent: action = "Register or install the requested language in CyModelHub."; break;
    case Availability::unverified: action = "Verify the model in CyModelHub before using it."; break;
    case Availability::ambiguous: action = "Select a specific model in the CyModelHub catalog."; break;
    case Availability::installing: action = "Wait for the installation in CyModelHub."; break;
    default: break;
    }
    throw cydoclab::Error(cydoclab::ErrorCode::io,
        "CyModelHub OCR model " + file + " is " + resolution.status_name + ". " + action);
}

} // namespace

std::vector<OcrCatalogModel> list_ocr_models() {
    try {
        cymodelhub::Client hub;
        cymodelhub::Query query;
        query.format = traineddata_format;
        std::vector<OcrCatalogModel> catalog;
        std::size_t total = 0;
        do {
            const auto page = hub.list(query, &total);
            if (page.empty()) break;
            for (const auto& model : page) {
                if (!model.missing && !model.unsafe) catalog.push_back({model.id, model.name});
            }
            query.offset += page.size();
        } while (query.offset < total);
        return catalog;
    } catch (const cymodelhub::Error& error) {
        hub_error(error);
    }
}

cydoclab::OcrModelFiles resolve_ocr_models(std::string_view languages, const std::string& model_id) {
    try {
        cymodelhub::Client hub;
        cydoclab::OcrModelFiles models;
        for (;;) {
            const auto plus = languages.find('+');
            const auto language = languages.substr(0, plus);
            if (language.empty() || language.find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string_view::npos) {
                throw cydoclab::Error(cydoclab::ErrorCode::invalid_argument,
                    "OCR languages must be Tesseract language names separated by '+'.");
            }
            if (!models.contains(language)) {
                const auto file = std::string(language) + ".traineddata";
                cymodelhub::Requirement need;
                need.id = model_id;
                if (need.id.empty()) need.file = file;
                need.format = traineddata_format;
                need.files.push_back({file, {}, {}, "weights"});
                const auto found = hub.check(need);
                if (!found.ready()) resolution_error(file, found);

                const auto filename = std::filesystem::path(file);
                // A package can hold several languages. The exact root-relative file
                // was already checked by the Hub even when its entry names another one.
                const auto shared = found.entry.filename() == filename ? found.entry : found.root / filename;
                std::error_code error;
                if (!shared.is_absolute() || !std::filesystem::is_regular_file(shared, error)) {
                    throw cydoclab::Error(cydoclab::ErrorCode::io,
                        "CyModelHub did not return a usable shared file for " + file + ".");
                }
                models.emplace(language, shared);
            }
            if (plus == std::string_view::npos) return models;
            languages.remove_prefix(plus + 1);
        }
    } catch (const cymodelhub::Error& error) {
        hub_error(error);
    }
}

} // namespace app

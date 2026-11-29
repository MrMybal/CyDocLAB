#pragma once

#include <cydoclab/ocr.hpp>
#include <string_view>

namespace app {

inline constexpr auto model_hub_setup = "https://github.com/MrMybal/CyModelHub/releases/latest";

struct OcrCatalogModel {
    std::string id;
    std::string name;
};

std::vector<OcrCatalogModel> list_ocr_models();
cydoclab::OcrModelFiles resolve_ocr_models(std::string_view languages, const std::string& model_id);

} // namespace app

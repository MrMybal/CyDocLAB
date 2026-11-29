#pragma once

#include <memory>

#include <tesseract/capi.h>

#include <cydoclab/ocr.hpp>

namespace cydoclab::detail {

class OcrEngine {
public:
    explicit OcrEngine(const OcrOptions& options, const OcrModelFiles& models = {});
    [[nodiscard]] OcrResult recognize(const OcrImageView& image);

private:
    std::unique_ptr<TessBaseAPI, decltype(&TessBaseAPIDelete)> engine_{nullptr, TessBaseAPIDelete};
    const OcrOptions& options_;
};

} // namespace cydoclab::detail

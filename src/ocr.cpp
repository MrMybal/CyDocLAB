#include <cydoclab/ocr.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <string_view>
#include <utility>

#include "ocr_detail.hpp"

namespace cydoclab {
namespace {

TessPageSegMode segmentation_mode(OcrLayout layout) {
    switch (layout) {
    case OcrLayout::automatic: return tesseract::PSM_AUTO;
    case OcrLayout::sparse: return tesseract::PSM_SPARSE_TEXT;
    case OcrLayout::single_block: return tesseract::PSM_SINGLE_BLOCK;
    }
    throw Error(ErrorCode::invalid_argument, "Unknown OCR layout mode");
}

std::size_t channels(OcrPixelFormat format) {
    switch (format) {
    case OcrPixelFormat::gray8: return 1;
    case OcrPixelFormat::rgb24: return 3;
    case OcrPixelFormat::bgra32: return 4;
    }
    throw Error(ErrorCode::invalid_argument, "Unknown OCR pixel format");
}

void check_models(const OcrOptions& options, const OcrModelFiles& models) {
    if (models.empty() && options.model_directory.empty()) {
        throw Error(ErrorCode::invalid_argument, "OCR requires a directory containing traineddata files");
    }
    constexpr std::string_view valid = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
    std::string_view languages = options.languages;
    for (;;) {
        const auto separator = languages.find('+');
        const auto language = languages.substr(0, separator);
        if (language.empty() || language.find_first_not_of(valid) != std::string_view::npos) {
            throw Error(ErrorCode::invalid_argument, "OCR languages must be model names separated by '+'");
        }
        const auto shared = models.find(language);
        const auto file = models.empty() ? options.model_directory / (std::string(language) + ".traineddata") :
            shared != models.end() && shared->second.is_absolute() ? shared->second : std::filesystem::path{};
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error)) {
            throw Error(ErrorCode::io, "Unable to find OCR model " + std::string(language) + ".traineddata");
        }
        if (separator == std::string_view::npos) {
            return;
        }
        languages.remove_prefix(separator + 1);
    }
}

void check_image(const OcrImageView& image, const OcrOptions& options, std::size_t channel_count) {
    if (image.width == 0 || image.height == 0 || image.dpi < 0 || image.dpi > 2400) {
        throw Error(ErrorCode::invalid_argument, "Invalid OCR image dimensions or resolution");
    }
    constexpr auto dimension_limit = static_cast<std::size_t>(std::numeric_limits<std::int16_t>::max());
    if (image.width > dimension_limit || image.height > dimension_limit ||
        image.width > options.max_pixels / image.height) {
        throw Error(ErrorCode::limit, "OCR image exceeds the configured size limit");
    }
    const auto row = image.width * channel_count;
    // Check the buffer length without multiplying the caller-provided stride by the height.
    if (image.stride < row || image.pixels.size() < row ||
        (image.height - 1) > (image.pixels.size() - row) / image.stride) {
        throw Error(ErrorCode::invalid_argument, "OCR image buffer is smaller than its dimensions");
    }
}

std::vector<std::uint8_t> grayscale(const OcrImageView& image, std::size_t channel_count) {
    std::vector<std::uint8_t> output(image.width * image.height);
    for (std::size_t y = 0; y < image.height; ++y) {
        const auto* row = image.pixels.data() + y * image.stride;
        if (image.format == OcrPixelFormat::gray8) {
            std::copy_n(row, image.width, output.data() + y * image.width);
            continue;
        }
        for (std::size_t x = 0; x < image.width; ++x) {
            const auto* pixel = row + x * channel_count;
            unsigned gray;
            if (image.format == OcrPixelFormat::rgb24) {
                gray = (77u * pixel[0] + 150u * pixel[1] + 29u * pixel[2] + 128) / 256;
            } else {
                gray = (29u * pixel[0] + 150u * pixel[1] + 77u * pixel[2] + 128) / 256;
                gray = (gray * pixel[3] + 255 * (255 - pixel[3]) + 127) / 255;
            }
            output[y * image.width + x] = static_cast<std::uint8_t>(gray);
        }
    }
    return output;
}

bool read_model_path(const std::filesystem::path& path, std::vector<char>* output) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto end = file.tellg();
    if (end <= 0 || static_cast<std::uintmax_t>(end) > output->max_size() ||
        static_cast<std::uintmax_t>(end) > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        return false;
    }
    output->resize(static_cast<std::size_t>(end));
    file.seekg(0);
    return static_cast<bool>(file.read(output->data(), static_cast<std::streamsize>(output->size())));
}

bool read_model_file(const char* filename, std::vector<char>* output) {
    const std::string_view utf8(filename);
    return read_model_path(std::u8string(utf8.begin(), utf8.end()), output);
}

// Tesseract calls a plain function pointer synchronously while loading languages in Init.
// Keep each worker's explicit model paths scoped to that call.
thread_local const OcrModelFiles* active_models = nullptr;

struct ModelReaderScope {
    const OcrModelFiles* previous;
    explicit ModelReaderScope(const OcrModelFiles& files)
        : previous(std::exchange(active_models, &files)) {}
    ~ModelReaderScope() { active_models = previous; }
};

bool read_shared_model_file(const char* filename, std::vector<char>* output) {
    const std::string_view path(filename);
    const auto basename = path.substr(path.find_last_of("/\\") + 1);
    if (!active_models || !basename.ends_with(".traineddata")) return false;
    const auto entry = active_models->find(basename.substr(0, basename.size() - std::string_view(".traineddata").size()));
    return entry != active_models->end() && read_model_path(entry->second, output);
}

} // namespace

detail::OcrEngine::OcrEngine(const OcrOptions& options, const OcrModelFiles& models) : options_(options) {
    check_models(options, models);
    const auto mode = segmentation_mode(options.layout);
    engine_.reset(TessBaseAPICreate());
    const auto directory = models.empty() ? options.model_directory.generic_u8string() : std::u8string(u8".");
    const std::string path(directory.begin(), directory.end());
    const ModelReaderScope reader(models);
    if (!engine_ || engine_->Init(path.c_str(), 0, options.languages.c_str(), tesseract::OEM_LSTM_ONLY,
                                  nullptr, 0, nullptr, nullptr, false,
                                  models.empty() ? read_model_file : read_shared_model_file) != 0) {
        throw Error(ErrorCode::malformed, "Tesseract could not load the requested OCR models");
    }
    if (!models.empty()) {
        std::vector<std::string> loaded;
        engine_->GetLoadedLanguagesAsVector(&loaded);
        for (const auto& [language, file] : models) {
            if (std::find(loaded.begin(), loaded.end(), language) == loaded.end()) {
                throw Error(ErrorCode::malformed, "Tesseract could not load the shared OCR language " + language);
            }
        }
    }
    TessBaseAPISetPageSegMode(engine_.get(), mode);
}

OcrResult detail::OcrEngine::recognize(const OcrImageView& image) {
    const auto channel_count = channels(image.format);
    check_image(image, options_, channel_count);
    std::vector<std::uint8_t> gray;
    auto* pixels = image.pixels.data();
    auto stride = image.stride;
    if (channel_count != 1 || stride != image.width) {
        gray = grayscale(image, channel_count);
        pixels = gray.data();
        stride = image.width;
    }
    TessBaseAPISetImage(engine_.get(), pixels, static_cast<int>(image.width), static_cast<int>(image.height),
                       1, static_cast<int>(stride));
    if (image.dpi > 0) {
        TessBaseAPISetSourceResolution(engine_.get(), image.dpi);
    }
    if (TessBaseAPIRecognize(engine_.get(), nullptr) != 0) {
        throw Error(ErrorCode::malformed, "Tesseract could not recognize the supplied image");
    }

    OcrResult result{TessVersion(), options_.languages, {}};
    const std::unique_ptr<TessResultIterator, decltype(&TessResultIteratorDelete)>
        words(TessBaseAPIGetIterator(engine_.get()), TessResultIteratorDelete);
    if (!words) {
        return result;
    }
    const auto* positions = TessResultIteratorGetPageIteratorConst(words.get());
    constexpr auto word = tesseract::RIL_WORD;
    do {
        const std::unique_ptr<char, decltype(&TessDeleteText)>
            text(TessResultIteratorGetUTF8Text(words.get(), word), TessDeleteText);
        RasterRectangle box;
        if (text && *text && TessPageIteratorBoundingBox(positions, word, &box.left, &box.top, &box.right, &box.bottom) &&
            box.left < box.right && box.top < box.bottom) {
            if (result.words.size() >= options_.max_words) {
                throw Error(ErrorCode::limit, "OCR result exceeds the configured word limit");
            }
            const auto confidence = TessResultIteratorConfidence(words.get(), word);
            result.words.push_back({text.get(), box, std::isfinite(confidence) ? confidence : 0.0f});
        }
    } while (TessResultIteratorNext(words.get(), word));
    return result;
}

OcrResult recognize_text(const OcrImageView& image, const OcrOptions& options) {
    detail::OcrEngine engine(options);
    return engine.recognize(image);
}

} // namespace cydoclab

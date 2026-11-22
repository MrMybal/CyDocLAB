#include <cydoclab/pdf_view.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>

#include <fpdf_edit.h>
#include <fpdf_text.h>
#include <fpdfview.h>

namespace cydoclab {
namespace {

template <auto close, typename Handle>
auto own(Handle handle) {
    return std::unique_ptr<std::remove_pointer_t<Handle>, decltype(close)>(handle, close);
}

struct PdfiumRuntime {
    std::mutex mutex;
    PdfiumRuntime() { FPDF_InitLibrary(); }
    ~PdfiumRuntime() { FPDF_DestroyLibrary(); }
};

std::unique_lock<std::mutex> lock_pdfium() {
    static PdfiumRuntime runtime;
    return std::unique_lock(runtime.mutex);
}

auto load_document(const Document& document, const std::string& password) {
    if (document.format() != DocumentFormat::pdf) {
        throw Error(ErrorCode::unsupported, "Document is not a PDF");
    }
    if (password.find('\0') != std::string::npos) {
        throw Error(ErrorCode::invalid_argument, "PDF password contains a null byte");
    }
    const auto bytes = document.bytes();
    auto pdf = own<FPDF_CloseDocument>(FPDF_LoadMemDocument64(bytes.data(), bytes.size(), password.c_str()));
    if (!pdf) {
        const auto code = FPDF_GetLastError();
        if (code == FPDF_ERR_PASSWORD) {
            throw Error(ErrorCode::password, "PDFium could not open the PDF with the supplied password");
        }
        throw Error(code == FPDF_ERR_SECURITY ? ErrorCode::unsupported : ErrorCode::malformed,
                    "PDFium could not load the PDF (error " + std::to_string(code) + ')');
    }
    return pdf;
}

auto load_page(FPDF_DOCUMENT pdf, std::size_t number) {
    const auto count = FPDF_GetPageCount(pdf);
    if (number == 0 || count <= 0 || number > static_cast<std::size_t>(count)) {
        throw Error(ErrorCode::invalid_argument, "PDF page number is out of range");
    }
    auto page = own<FPDF_ClosePage>(FPDF_LoadPage(pdf, static_cast<int>(number - 1)));
    if (!page) {
        throw Error(ErrorCode::malformed, "PDFium could not load the requested page");
    }
    return page;
}

PdfCharacter read_character(FPDF_TEXTPAGE page, int index) {
    PdfCharacter character;
    character.code_point = static_cast<char32_t>(FPDFText_GetUnicode(page, index));
    character.generated = FPDFText_IsGenerated(page, index) == 1;
    character.font_size = FPDFText_GetFontSize(page, index);
    PdfRectangle bounds;
    if (FPDFText_GetCharBox(page, index, &bounds.left, &bounds.right, &bounds.bottom, &bounds.top)) {
        character.bounds = bounds;
    }
    const auto font_length = FPDFText_GetFontInfo(page, index, nullptr, 0, nullptr);
    if (font_length > 0 && font_length <= 4096) {
        std::string name(font_length, '\0');
        if (FPDFText_GetFontInfo(page, index, name.data(), font_length, nullptr) == font_length) {
            name.pop_back(); // PDFium includes the terminating null in the returned length.
            character.font = std::move(name);
        }
    }
    if (const auto object = FPDFText_GetTextObject(page, index)) {
        character.render_mode = static_cast<PdfTextRenderMode>(FPDFTextObj_GetTextRenderMode(object));
    }
    return character;
}

auto load_text(FPDF_PAGE page) {
    auto text = own<FPDFText_ClosePage>(FPDFText_LoadPage(page));
    if (!text) {
        throw Error(ErrorCode::malformed, "PDFium could not load the page text");
    }
    return text;
}

int character_count(FPDF_TEXTPAGE text, std::size_t limit) {
    const auto count = FPDFText_CountChars(text);
    if (count < 0) {
        throw Error(ErrorCode::malformed, "PDFium could not count the characters");
    }
    if (static_cast<std::size_t>(count) > limit) {
        throw Error(ErrorCode::limit, "PDF page exceeds the configured character limit");
    }
    return count;
}

PdfBitmap page_bitmap(FPDF_PAGE page, const PdfRenderOptions& options) {
    if (!std::isfinite(options.dpi) || options.dpi <= 0) {
        throw Error(ErrorCode::invalid_argument, "PDF render resolution must be finite and positive");
    }
    const auto scale = options.dpi / 72.0;
    const auto width = std::ceil(FPDF_GetPageWidthF(page) * scale);
    const auto height = std::ceil(FPDF_GetPageHeightF(page) * scale);
    if (!(width > 0 && height > 0)) {
        throw Error(ErrorCode::malformed, "PDF page has invalid render dimensions");
    }
    if (width > std::numeric_limits<int>::max() / 4 || height > std::numeric_limits<int>::max()) {
        throw Error(ErrorCode::limit, "PDF render dimensions exceed the bitmap limit");
    }

    PdfBitmap output;
    output.width = static_cast<std::size_t>(width);
    output.height = static_cast<std::size_t>(height);
    const auto max_pixels = std::min(options.max_pixels, output.bgra.max_size() / 4);
    if (output.width > max_pixels / output.height) {
        throw Error(ErrorCode::limit, "PDF render exceeds the configured pixel limit");
    }
    output.stride = output.width * 4;
    output.bgra.resize(output.stride * output.height);
    return output;
}

void paint_page(FPDF_PAGE page, PdfBitmap& output, unsigned long background, int flags) {
    const auto w = static_cast<int>(output.width);
    const auto h = static_cast<int>(output.height);
    const auto bitmap = own<FPDFBitmap_Destroy>(
        FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRA, output.bgra.data(), static_cast<int>(output.stride)));
    if (!bitmap || !FPDFBitmap_FillRect(bitmap.get(), 0, 0, w, h, background)) {
        throw Error(ErrorCode::limit, "PDFium could not allocate or initialize the output bitmap");
    }
    FPDF_RenderPageBitmap(bitmap.get(), page, 0, 0, w, h, 0, flags);
}

std::optional<RasterRectangle> device_bounds(FPDF_PAGE page, const PdfBitmap& bitmap, const PdfRectangle& bounds) {
    const auto width = static_cast<int>(bitmap.width);
    const auto height = static_cast<int>(bitmap.height);
    RasterRectangle result{width, height, 0, 0};
    for (const auto x : {bounds.left, bounds.right}) {
        for (const auto y : {bounds.bottom, bounds.top}) {
            int px = 0;
            int py = 0;
            if (!std::isfinite(x) || !std::isfinite(y) ||
                !FPDF_PageToDevice(page, 0, 0, width, height, 0, x, y, &px, &py)) {
                return std::nullopt;
            }
            result.left = std::min(result.left, std::clamp(px, 0, width));
            result.right = std::max(result.right, std::clamp(px, 0, width));
            result.top = std::min(result.top, std::clamp(py, 0, height));
            result.bottom = std::max(result.bottom, std::clamp(py, 0, height));
        }
    }
    return result.left < result.right && result.top < result.bottom ? std::optional(result) : std::nullopt;
}

void keep_image_objects(FPDF_PAGEOBJECT object, unsigned depth, std::size_t& remaining, std::size_t& images) {
    if (remaining == 0 || depth > 32) {
        throw Error(ErrorCode::limit, "PDF scan layer exceeds the page object limit");
    }
    --remaining;
    const auto type = FPDFPageObj_GetType(object);
    if (type == FPDF_PAGEOBJ_IMAGE) {
        ++images;
    } else if (type == FPDF_PAGEOBJ_FORM) {
        const auto children = FPDFFormObj_CountObjects(object);
        if (children < 0) {
            throw Error(ErrorCode::malformed, "PDFium could not enumerate objects inside a PDF form");
        }
        for (int index = 0; index < children; ++index) {
            keep_image_objects(FPDFFormObj_GetObject(object, static_cast<unsigned long>(index)), depth + 1,
                               remaining, images);
        }
    } else if (!FPDFPageObj_SetIsActive(object, false)) {
        throw Error(ErrorCode::malformed, "PDFium could not isolate the image objects on the page");
    }
}

FPDF_PAGEOBJECT single_page_image(FPDF_PAGE page) {
    FPDF_PAGEOBJECT image = nullptr;
    const auto count = FPDFPage_CountObjects(page);
    for (int index = 0; index < count; ++index) {
        auto object = FPDFPage_GetObject(page, index);
        const auto type = FPDFPageObj_GetType(object);
        if (type == FPDF_PAGEOBJ_TEXT) {
            const auto mode = FPDFTextObj_GetTextRenderMode(object);
            if (mode == FPDF_TEXTRENDERMODE_INVISIBLE) {
                continue;
            }
        }
        if (type != FPDF_PAGEOBJ_IMAGE || image || FPDFPageObj_HasTransparency(object)) {
            return nullptr;
        }
        image = object;
    }
    if (!image) {
        return nullptr;
    }

    FS_RECTF page_box{};
    FS_MATRIX placement{};
    float left = 0;
    float bottom = 0;
    float right = 0;
    float top = 0;
    if (!FPDF_GetPageBoundingBox(page, &page_box) || !FPDFPageObj_GetMatrix(image, &placement) ||
        !FPDFPageObj_GetBounds(image, &left, &bottom, &right, &top) ||
        placement.a <= 0 || placement.d <= 0 || placement.b != 0 || placement.c != 0) {
        return nullptr;
    }
    const auto page_width = page_box.right - page_box.left;
    const auto page_height = page_box.top - page_box.bottom;
    const auto x_tolerance = page_width * 0.002f;
    const auto y_tolerance = page_height * 0.002f;
    if (!(right - left >= page_width * 0.94f && top - bottom >= page_height * 0.94f &&
          left >= page_box.left - x_tolerance && right <= page_box.right + x_tolerance &&
          bottom >= page_box.bottom - y_tolerance && top <= page_box.top + y_tolerance)) {
        return nullptr;
    }
    return image;
}

} // namespace

PdfPageText extract_pdf_page_text(const Document& document, std::size_t number, const PdfTextOptions& options) {
    const auto lock = lock_pdfium();
    const auto pdf = load_document(document, options.password);
    const auto page = load_page(pdf.get(), number);
    const auto text = load_text(page.get());
    const auto count = character_count(text.get(), options.max_characters);
    PdfPageText report;
    report.characters.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        report.characters.push_back(read_character(text.get(), index));
    }
    return report;
}

PdfBitmap render_pdf_page(const Document& document, std::size_t number, const PdfRenderOptions& options) {
    const auto lock = lock_pdfium();
    const auto pdf = load_document(document, options.password);
    const auto page = load_page(pdf.get(), number);
    auto output = page_bitmap(page.get(), options);
    paint_page(page.get(), output, 0xffffffff, FPDF_ANNOT);
    return output;
}

std::optional<PdfBitmap> read_pdf_scan_image(const Document& document, std::size_t number,
                                             const PdfRenderOptions& options) {
    const auto lock = lock_pdfium();
    const auto pdf = load_document(document, options.password);
    const auto page = load_page(pdf.get(), number);
    const auto image = single_page_image(page.get());
    if (!image) {
        return std::nullopt;
    }
    unsigned int width = 0;
    unsigned int height = 0;
    if (!FPDFImageObj_GetImagePixelSize(image, &width, &height) || width == 0 || height == 0) {
        return std::nullopt;
    }
    PdfBitmap output;
    if (width > static_cast<unsigned>(std::numeric_limits<int>::max() / 4) ||
        height > static_cast<unsigned>(std::numeric_limits<int>::max()) ||
        width > std::min(options.max_pixels, output.bgra.max_size() / 4) / height) {
        return std::nullopt; // A caller can choose a bounded page render instead.
    }
    const auto bitmap = own<FPDFBitmap_Destroy>(FPDFImageObj_GetBitmap(image));
    if (!bitmap || FPDFBitmap_GetWidth(bitmap.get()) != static_cast<int>(width) ||
        FPDFBitmap_GetHeight(bitmap.get()) != static_cast<int>(height)) {
        return std::nullopt;
    }
    const auto format = FPDFBitmap_GetFormat(bitmap.get());
    if (format != FPDFBitmap_Gray && format != FPDFBitmap_BGR && format != FPDFBitmap_BGRx &&
        format != FPDFBitmap_BGRA) {
        return std::nullopt;
    }
    const std::size_t channels = format == FPDFBitmap_Gray ? 1 : format == FPDFBitmap_BGR ? 3 : 4;
    const auto* pixels = static_cast<const std::uint8_t*>(FPDFBitmap_GetBuffer(bitmap.get()));
    const auto stride = FPDFBitmap_GetStride(bitmap.get());
    if (!pixels || stride <= 0 || static_cast<std::size_t>(stride) < width * channels) {
        return std::nullopt;
    }

    output.width = width;
    output.height = height;
    output.stride = output.width * 4;
    output.bgra.resize(output.stride * output.height);
    for (std::size_t y = 0; y < output.height; ++y) {
        for (std::size_t x = 0; x < output.width; ++x) {
            const auto* source = pixels + y * static_cast<std::size_t>(stride) + x * channels;
            auto* target = output.bgra.data() + y * output.stride + x * 4;
            if (format == FPDFBitmap_BGRA && source[3] != 255) {
                return std::nullopt;
            }
            target[0] = source[0];
            target[1] = channels == 1 ? source[0] : source[1];
            target[2] = channels == 1 ? source[0] : source[2];
            target[3] = 255;
        }
    }
    return output;
}

PdfScanLayers read_pdf_scan_layers(const Document& document, std::size_t number, const PdfScanLayerOptions& options) {
    const auto lock = lock_pdfium();
    const auto pdf = load_document(document, options.render.password);
    const auto page = load_page(pdf.get(), number);
    PdfScanLayers layers;
    layers.rendered = page_bitmap(page.get(), options.render);
    paint_page(page.get(), layers.rendered, 0xffffffff, FPDF_ANNOT);
    {
        const auto text = load_text(page.get());
        const auto count = character_count(text.get(), options.max_characters);
        layers.characters.reserve(static_cast<std::size_t>(count));
        for (int index = 0; index < count; ++index) {
            PdfScanCharacter character;
            character.code_point = static_cast<char32_t>(FPDFText_GetUnicode(text.get(), index));
            PdfRectangle bounds;
            if (FPDFText_GetCharBox(text.get(), index, &bounds.left, &bounds.right, &bounds.bottom, &bounds.top)) {
                character.bounds = device_bounds(page.get(), layers.rendered, bounds);
            }
            if (const auto object = FPDFText_GetTextObject(text.get(), index)) {
                character.render_mode = static_cast<PdfTextRenderMode>(FPDFTextObj_GetTextRenderMode(object));
            }
            layers.characters.push_back(character);
        }
    }

    const auto objects = FPDFPage_CountObjects(page.get());
    if (objects < 0) {
        throw Error(ErrorCode::malformed, "PDFium could not enumerate the page objects");
    }
    auto remaining = options.max_page_objects;
    for (int index = 0; index < objects; ++index) {
        keep_image_objects(FPDFPage_GetObject(page.get(), index), 0, remaining, layers.image_objects);
    }
    if (layers.image_objects == 0) {
        return layers;
    }

    layers.scan = page_bitmap(page.get(), options.render);
    paint_page(page.get(), layers.scan, 0, 0);
    auto& pixels = layers.scan.bgra;
    layers.image_opacity.resize(pixels.size() / 4);
    for (std::size_t pixel = 0; pixel < layers.image_opacity.size(); ++pixel) {
        const auto offset = pixel * 4;
        const unsigned alpha = pixels[offset + 3];
        layers.image_opacity[pixel] = static_cast<std::uint8_t>(alpha);
        for (std::size_t channel = 0; channel < 3; ++channel) {
            pixels[offset + channel] = static_cast<std::uint8_t>(
                (pixels[offset + channel] * alpha + 255 * (255 - alpha) + 127) / 255);
        }
        pixels[offset + 3] = 255;
    }
    return layers;
}

} // namespace cydoclab

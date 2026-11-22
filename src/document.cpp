#include <cydoclab/document.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <string_view>
#include <utility>

#include <qpdf/QPDFCryptoImpl.hh>
#include <qpdf/QPDFCryptoProvider.hh>

#include "detail.hpp"

namespace cydoclab {
namespace {

std::string finish_digest(QPDFCryptoImpl& crypto) {
    crypto.SHA2_finalize();
    const auto digest = crypto.SHA2_digest();
    constexpr std::string_view hex = "0123456789abcdef";
    std::string output;
    output.reserve(digest.size() * 2);
    for (const auto character : digest) {
        const auto value = static_cast<unsigned char>(character);
        output.push_back(hex[value >> 4]);
        output.push_back(hex[value & 0x0f]);
    }
    return output;
}

struct SizedFile {
    std::ifstream stream;
    std::size_t size;
};

SizedFile open_sized_file(const std::filesystem::path& path, InputLimits limits) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto end = file.tellg();
    if (end < 0) {
        throw Error(ErrorCode::io, "Unable to open or determine the size of the file");
    }
    const auto size = static_cast<std::uintmax_t>(end);
    if (size > limits.max_bytes) {
        throw Error(ErrorCode::limit, "File exceeds the configured byte limit");
    }
    file.seekg(0);
    if (!file) {
        throw Error(ErrorCode::io, "Unable to seek to the start of the file");
    }
    return {std::move(file), static_cast<std::size_t>(size)};
}

void check_end(std::ifstream& file) {
    if (!file || file.peek() != std::char_traits<char>::eof() || file.bad()) {
        throw Error(ErrorCode::io, "Unable to read the file at its original size");
    }
}

} // namespace

Error::Error(ErrorCode code, std::string message)
    : std::runtime_error(std::move(message)), code_(code) {}

DocumentFormat identify(std::span<const std::uint8_t> bytes) noexcept {
    const auto starts_with = [bytes](std::initializer_list<std::uint8_t> prefix) {
        return bytes.size() >= prefix.size() && std::ranges::equal(bytes.first(prefix.size()), prefix);
    };
    if (bytes.empty()) {
        return DocumentFormat::unknown;
    }
    const std::string_view header(reinterpret_cast<const char*>(bytes.data()),
                                  std::min<std::size_t>(bytes.size(), 1024));
    if (header.starts_with("%PDF-")) {
        return DocumentFormat::pdf;
    }
    if (starts_with({0x50, 0x4b, 0x03, 0x04}) || starts_with({0x50, 0x4b, 0x05, 0x06})) {
        return DocumentFormat::zip;
    }
    if (starts_with({0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1})) {
        return DocumentFormat::ole_compound;
    }
    if (starts_with({0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a})) {
        return DocumentFormat::png;
    }
    if (starts_with({0xff, 0xd8, 0xff})) {
        return DocumentFormat::jpeg;
    }
    if (starts_with({0x49, 0x49, 0x2a, 0x00}) || starts_with({0x4d, 0x4d, 0x00, 0x2a})) {
        return DocumentFormat::tiff;
    }
    return header.find("%PDF-") != std::string_view::npos ? DocumentFormat::pdf : DocumentFormat::unknown;
}

std::string sha256(std::span<const std::uint8_t> bytes) {
    auto crypto = QPDFCryptoProvider::getImpl();
    crypto->SHA2_init(256);
    if (!bytes.empty()) {
        crypto->SHA2_update(bytes.data(), bytes.size());
    }
    return finish_digest(*crypto);
}

std::vector<std::uint8_t> detail::read_bytes(const std::filesystem::path& path, InputLimits limits) {
    auto [file, size] = open_sized_file(path, limits);
    std::vector<std::uint8_t> bytes;
    if (size > bytes.max_size() || size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        throw Error(ErrorCode::limit, "File exceeds the configured byte limit");
    }
    bytes.resize(size);
    if (!bytes.empty()) {
        file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    check_end(file);
    return bytes;
}

std::string detail::file_sha256(const std::filesystem::path& path, InputLimits limits) {
    auto [file, remaining] = open_sized_file(path, limits);
    auto crypto = QPDFCryptoProvider::getImpl();
    crypto->SHA2_init(256);
    std::array<unsigned char, 64 * 1024> buffer{};
    while (remaining > 0) {
        const auto size = std::min(remaining, buffer.size());
        if (!file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(size))) {
            throw Error(ErrorCode::io, "Unable to read the file at its original size");
        }
        crypto->SHA2_update(buffer.data(), size);
        remaining -= size;
    }
    check_end(file);
    return finish_digest(*crypto);
}

Document::Document(std::vector<std::uint8_t> bytes, std::string name, InputLimits limits)
    : bytes_(std::move(bytes)), name_(std::move(name)) {
    if (bytes_.size() > limits.max_bytes) {
        throw Error(ErrorCode::limit, "Document exceeds the configured byte limit");
    }
    format_ = identify(bytes_);
    digest_ = sha256(bytes_);
}

Document Document::open(const std::filesystem::path& path, InputLimits limits) {
    const auto name = path.filename().u8string();
    return Document(detail::read_bytes(path, limits), std::string(name.begin(), name.end()), limits);
}

} // namespace cydoclab

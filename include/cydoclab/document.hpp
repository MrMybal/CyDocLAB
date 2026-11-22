#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <cydoclab/export.hpp>

namespace cydoclab {

enum class ErrorCode { invalid_argument, io, unsupported, malformed, limit, integrity, password };

class CYDOCLAB_EXPORT Error : public std::runtime_error {
public:
    Error(ErrorCode code, std::string message);
    [[nodiscard]] ErrorCode code() const noexcept { return code_; }

private:
    ErrorCode code_;
};

enum class DocumentFormat { unknown, pdf, zip, ole_compound, png, jpeg, tiff };

struct InputLimits {
    std::size_t max_bytes = 128 * 1024 * 1024;
};

[[nodiscard]] CYDOCLAB_EXPORT DocumentFormat identify(std::span<const std::uint8_t> bytes) noexcept;
[[nodiscard]] CYDOCLAB_EXPORT std::string sha256(std::span<const std::uint8_t> bytes);

class CYDOCLAB_EXPORT Document {
public:
    explicit Document(std::vector<std::uint8_t> bytes, std::string name = {}, InputLimits limits = {});

    [[nodiscard]] static Document open(const std::filesystem::path& path, InputLimits limits = {});
    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return bytes_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const std::string& digest() const noexcept { return digest_; }
    [[nodiscard]] DocumentFormat format() const noexcept { return format_; }

private:
    std::vector<std::uint8_t> bytes_;
    std::string name_;
    std::string digest_;
    DocumentFormat format_;
};

} // namespace cydoclab

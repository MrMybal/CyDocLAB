#pragma once

#include <cydoclab/document.hpp>

namespace cydoclab::detail {

[[nodiscard]] std::vector<std::uint8_t> read_bytes(const std::filesystem::path& path, InputLimits limits);
[[nodiscard]] std::string file_sha256(const std::filesystem::path& path, InputLimits limits);

} // namespace cydoclab::detail

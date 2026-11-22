#include <cydoclab/model.hpp>

#include <algorithm>
#include <string_view>

#include "detail.hpp"

namespace cydoclab {
namespace {

std::string expected_digest(const ModelAsset& asset) {
    constexpr std::string_view hex = "0123456789abcdefABCDEF";
    if (asset.sha256.size() != 64 || asset.sha256.find_first_not_of(hex) != std::string::npos) {
        throw Error(ErrorCode::invalid_argument, "Model digest must contain 64 hexadecimal characters");
    }
    auto expected = asset.sha256;
    std::ranges::transform(expected, expected.begin(), [](char value) {
        return value >= 'A' && value <= 'F' ? static_cast<char>(value - 'A' + 'a') : value;
    });
    return expected;
}

void check_digest(std::string_view actual, std::string_view expected) {
    if (actual != expected) {
        throw Error(ErrorCode::integrity, "Model does not match its expected SHA-256 digest");
    }
}

} // namespace

void verify_model_file(const ModelAsset& asset, const std::filesystem::path& path, InputLimits limits) {
    const auto expected = expected_digest(asset);
    check_digest(detail::file_sha256(path, limits), expected);
}

std::vector<std::uint8_t> read_verified_model(
    const ModelAsset& asset, const std::filesystem::path& path, InputLimits limits) {
    const auto expected = expected_digest(asset);
    auto bytes = detail::read_bytes(path, limits);
    check_digest(sha256(bytes), expected);
    return bytes;
}

} // namespace cydoclab

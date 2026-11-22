#pragma once

#include <cydoclab/document.hpp>

namespace cydoclab {

struct ModelAsset {
    std::string id;
    std::string version;
    std::string download_url;
    std::string sha256;
    std::string license;
};

// Validates a file in bounded-size chunks for runtimes that load models from disk.
CYDOCLAB_EXPORT void verify_model_file(const ModelAsset& asset, const std::filesystem::path& path, InputLimits limits);

// The caller supplies the downloaded file and a digest from its trusted model catalog.
[[nodiscard]] CYDOCLAB_EXPORT std::vector<std::uint8_t> read_verified_model(
    const ModelAsset& asset, const std::filesystem::path& path, InputLimits limits);

} // namespace cydoclab

#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>

namespace cydoclab::detail::eidas {

class LockedCacheDirectory {
public:
    LockedCacheDirectory(const std::filesystem::path& directory, std::string_view lock_name);
    ~LockedCacheDirectory();

    const std::filesystem::path& path() const { return directory_; }
    void replace(std::string_view name, std::string_view pending, std::span<const std::uint8_t> bytes) const;

private:
    struct Lock;
    std::filesystem::path directory_;
    std::unique_ptr<Lock> lock_;
};

} // namespace cydoclab::detail::eidas

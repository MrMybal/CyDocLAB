#include "eidas_cache_file.hpp"

#include <algorithm>
#include <cerrno>

#include <cydoclab/document.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace cydoclab::detail::eidas {
namespace {

[[noreturn]] void cache_io() { throw Error(ErrorCode::io, "Unable to lock, read or commit the local eIDAS cache"); }

#ifdef _WIN32
class NativeFile {
public:
    explicit NativeFile(HANDLE value) : handle(value) { if (handle == INVALID_HANDLE_VALUE) cache_io(); }
    ~NativeFile() { CloseHandle(handle); }
    NativeFile(const NativeFile&) = delete;
    NativeFile& operator=(const NativeFile&) = delete;
    const HANDLE handle;
};

void replace_cache(const std::filesystem::path&, const std::filesystem::path& destination,
                   const std::filesystem::path& pending, std::span<const std::uint8_t> bytes) {
    {
        const NativeFile file(CreateFileW(pending.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        while (!bytes.empty()) {
            auto block = bytes.first(std::min<std::size_t>(bytes.size(), 1 << 20));
            DWORD written = 0;
            if (!WriteFile(file.handle, block.data(), static_cast<DWORD>(block.size()), &written, nullptr) ||
                written != block.size()) cache_io();
            bytes = bytes.subspan(written);
        }
        if (!FlushFileBuffers(file.handle)) cache_io();
    }
    if (!MoveFileExW(pending.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) cache_io();
}
#else
class NativeFile {
public:
    explicit NativeFile(int value) : fd(value) { if (fd < 0) cache_io(); }
    ~NativeFile() { close(fd); }
    NativeFile(const NativeFile&) = delete;
    NativeFile& operator=(const NativeFile&) = delete;
    const int fd;
};

void replace_cache(const std::filesystem::path& directory, const std::filesystem::path& destination,
                   const std::filesystem::path& pending, std::span<const std::uint8_t> bytes) {
    const NativeFile parent(open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    {
        const NativeFile file(open(pending.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600));
        while (!bytes.empty()) {
            const auto block = bytes.first(std::min<std::size_t>(bytes.size(), 1 << 20));
            const auto written = write(file.fd, block.data(), block.size());
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) cache_io();
            bytes = bytes.subspan(static_cast<std::size_t>(written));
        }
        if (fsync(file.fd) != 0) cache_io();
    }
    if (rename(pending.c_str(), destination.c_str()) != 0 || fsync(parent.fd) != 0) cache_io();
}
#endif

} // namespace

struct LockedCacheDirectory::Lock {
    explicit Lock(const std::filesystem::path& path)
#ifdef _WIN32
        : file(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr)) {
        OVERLAPPED region{};
        if (!LockFileEx(file.handle, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &region)) cache_io();
#else
        : file(open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600)) {
        while (flock(file.fd, LOCK_EX) != 0) {
            if (errno != EINTR) cache_io();
        }
#endif
    }
    NativeFile file; // Closing the handle also releases the lock.
};

LockedCacheDirectory::LockedCacheDirectory(const std::filesystem::path& directory, std::string_view lock_name) : directory_(directory) {
    std::error_code error;
    std::filesystem::create_directories(directory_, error);
    if (error) cache_io();
    lock_ = std::make_unique<Lock>(directory_ / lock_name);
}

LockedCacheDirectory::~LockedCacheDirectory() = default;

void LockedCacheDirectory::replace(std::string_view name, std::string_view pending, std::span<const std::uint8_t> bytes) const {
    replace_cache(directory_, directory_ / name, directory_ / pending, bytes);
}

} // namespace cydoclab::detail::eidas
